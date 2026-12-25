#pragma once

// The part of the capture record store that the camera agent may use.
//
// Everything the agent writes into the capture record folder goes through this header. It takes no path and no unchecked string:
//   - the record root is made from the known folder of the current user only (TrustedRecordRoot::ForKnownFolder),
//   - a run folder is made exclusively under that root (RecordRun::CreateExclusive),
//   - names are checked once (SafeName::Check, RunId::Check) and only the checked types are accepted afterwards,
//   - places inside a run are named by RunPart, never by a path.
// Nothing that was written is taken away again, with one exception (#469): the copy of a photograph that its transfer wrote
// (transport\<alias>.jpg.partial) goes once the original of that photograph was read again and verified
// (RetireTransportAfterVerifiedOriginal).
// Declarations only: there is no function body in this header, so a translation unit that includes it carries no write call.
// The functions that take a path live in a separate header for the operator window and the command line tool.

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace a0::phase0::record_store {

// Raised when a place cannot be written safely or a write fails (root, length, reparse point, name shape, the operating system
// refusing). Every function of this header that writes or makes a folder reports such a failure as this type, with a fixed text
// that holds no path; when the operating system gave an error code, the code is in the text as a number. An exception of another
// kind (running out of memory) passes through as it is. So does anything that the state callback of PersistOriginalExactlyOne
// throws: it is the caller's own failure and is thrown again as it was. The JPEG functions throw TransportError.
// The stream that OpenExclusiveStream gives reports its failures the same way.
class RecordStoreError final : public std::runtime_error {
public:
    explicit RecordStoreError(const std::string& message);
};

// ---------------------------------------------------------------------------------------------------------------------------
// JPEG checks on bytes.

inline constexpr std::size_t kMaximumJpegBytes = 256U * 1024U * 1024U;

struct DecodedJpegInfo {
    std::uint32_t width{};
    std::uint32_t height{};
};

// Marker check only: starts with FF D8, ends with FF D9.
[[nodiscard]] bool IsValidJpeg(const std::vector<unsigned char>& bytes);

// Uses Windows Imaging Component and reads every decoded pixel. Marker-only JPEG validation is intentionally insufficient for
// PC-direct originals.
[[nodiscard]] DecodedJpegInfo FullyDecodeJpeg(
    const std::vector<unsigned char>& bytes,
    std::uint32_t expected_width,
    std::uint32_t expected_height);

// ---------------------------------------------------------------------------------------------------------------------------
// Checked names.

// run-<milliseconds>-<sequence>
[[nodiscard]] std::string NewRunId();

// 1 to 64 characters of [A-Za-z0-9_-]. Made by Check only.
class SafeName final {
public:
    [[nodiscard]] static std::optional<SafeName> Check(std::string_view value);
    [[nodiscard]] const std::string& Str() const noexcept;

private:
    explicit SafeName(std::string value);
    std::string value_;
};

// A run ID: run-<1 to 13 digits>-<1 to 10 digits>, and a SafeName. The shape that NewRunId makes. Made by Check only.
class RunId final {
public:
    [[nodiscard]] static std::optional<RunId> Check(std::string_view value);
    [[nodiscard]] const std::string& Str() const noexcept;

private:
    explicit RunId(std::string value);
    std::string value_;
};

// ---------------------------------------------------------------------------------------------------------------------------
// Root and run.

// The one folder the agent writes under: <local application data>\A0CameraStitcher\operator-wpd.
// There is one maker, ForKnownFolder. It works the place out from the known folder of the user, checks it (drive-qualified local
// path on a fixed drive, no device or stream syntax, a length that leaves room for the longest path the store makes, no reparse
// point from the volume down) and does not create anything. No constructor takes a path.
class TrustedRecordRoot final {
public:
    [[nodiscard]] static TrustedRecordRoot ForKnownFolder();
    [[nodiscard]] const std::filesystem::path& Path() const noexcept;

private:
    explicit TrustedRecordRoot(std::filesystem::path path);
    std::filesystem::path path_;
};

static_assert(!std::is_constructible_v<TrustedRecordRoot, std::filesystem::path>);
static_assert(!std::is_convertible_v<std::filesystem::path, TrustedRecordRoot>);
static_assert(!std::is_default_constructible_v<TrustedRecordRoot>);

struct RootFoldersState {
    bool root_created{false};
    bool pairs_present{false};
    bool approved_settings_present{false};
};

// Makes the root, pairs\ and approved-settings\ only when the root does not exist. When the root exists nothing is made and the
// state says which of the two folders are there (a folder that is missing is not made again).
[[nodiscard]] RootFoldersState EnsureRootFolders(const TrustedRecordRoot& root);

// Each approval publishes a new immutable version. Read returns the latest version, or nullopt
// when there are no versions. An unsafe, unreadable or partially published latest version throws.
void WriteApprovedSettingsExclusive(const TrustedRecordRoot& root, const std::vector<unsigned char>& bytes,
    std::chrono::steady_clock::time_point deadline);
[[nodiscard]] std::optional<std::vector<unsigned char>> ReadApprovedSettings(const TrustedRecordRoot& root);

class HoldsLocation final {
public:
    [[nodiscard]] static HoldsLocation From(const TrustedRecordRoot& root);
    [[nodiscard]] const TrustedRecordRoot& Root() const noexcept;

private:
    explicit HoldsLocation(TrustedRecordRoot root);
    TrustedRecordRoot root_;
};

enum class HoldFileKind { power_cycle, card_check, registration };
enum class HoldDestination { cleared, released };
enum class HoldArchiveName { record, unknown_record };

struct HoldListing;

// A name observed by ListHolds. A caller cannot supply a path or construct an entry from a string.
class HoldEntry final {
public:
    // A reparse point or unreadable layout is an error.
    [[nodiscard]] static HoldListing ListHolds(const HoldsLocation& holds);
    [[nodiscard]] std::vector<unsigned char> ReadHoldFile(const HoldsLocation& holds) const;
    void MoveHold(const HoldsLocation& holds, HoldDestination destination, HoldArchiveName naming, const SafeName& suffix) const;
    [[nodiscard]] std::wstring_view Name() const noexcept;
    [[nodiscard]] bool IsDirectory() const noexcept;
    [[nodiscard]] bool operator==(const HoldEntry&) const;

private:
    HoldEntry(std::wstring name, bool directory, std::array<std::uint64_t, 3> stamp);
    [[nodiscard]] std::filesystem::path CheckedPath(const HoldsLocation& holds) const;
    std::wstring name_;
    bool directory_;
    std::array<std::uint64_t, 3> stamp_;
};

struct HoldListing {
    bool records_missing{};
    std::vector<HoldEntry> entries;
};

inline constexpr std::size_t kMaximumHoldFileBytes = 1024;

void CreateHoldExclusive(const HoldsLocation& holds, HoldFileKind kind, const std::optional<SafeName>& alias,
    const std::vector<unsigned char>& bytes);
// Repairs a missing layout after confirmation; preserves existing records.
void CreateHoldsFolders(const HoldsLocation& holds);

// A run folder: pairs\<run ID>\, made exclusively. There is no other maker.
class RecordRun final {
public:
    // Fails when pairs\ is missing or the run folder already exists. Does not make pairs\.
    [[nodiscard]] static RecordRun CreateExclusive(const TrustedRecordRoot& root, const RunId& id);
    [[nodiscard]] const std::filesystem::path& Path() const noexcept;
    [[nodiscard]] const std::filesystem::path& RootPath() const noexcept;

private:
    RecordRun(std::filesystem::path root_path, std::filesystem::path run_path);
    std::filesystem::path root_path_;
    std::filesystem::path run_path_;
};

// Places inside a run folder.
//   transport           the folder transport under the run (the copies that the transfers write; RetireTransportAfterVerifiedOriginal says
//                       which of them goes, and every other one stays as evidence)
//   capture             the folder capture/<alias> under the run
//   quarantine_capture  the folder quarantine/capture/<alias> under the run
//   state               the folder state under the run
//   review              the folder review under the run
//   review_fallback     the folder review-fallback under the run
//   recalibration       the folder recalibration under the run (the record of one calibration job)
//   recalibration_review  the folder review under recalibration (the sample composite of that job)
// capture and quarantine_capture need an alias; the others take none.
enum class RunPart {
    transport,
    capture,
    quarantine_capture,
    state,
    review,
    review_fallback,
    recalibration,
    recalibration_review,
};

enum class FileSuffix {
    json,        // .json
    bin,         // .bin
    jpg_partial, // .jpg.partial
    png,         // .png (only in the recalibration part; any other part refuses it)
};

// Makes the folder of a part (and its parents). Checks the chain from the volume down again before and after.
void CreateRunPart(
    const RecordRun& run,
    RunPart part,
    const std::optional<SafeName>& alias = std::nullopt);

// Makes the folder of a part that takes no alias, and only that folder: its parent must be there already (the folder of the run for
// recalibration, recalibration for recalibration_review). Returns false, and makes nothing, when the folder is there already (a
// folder that appeared since the caller looked is not the caller's). Checks the chain from the volume down before and after, as
// CreateRunPart does.
[[nodiscard]] bool CreateRunPartExclusive(const RecordRun& run, RunPart part);

// The number of a remade composite of one run (#445): 2 to 999. Made by Check only. Version 1 is the capture's own review/.
// (Not the RevisionNumber of agent_settings.hpp, which numbers the approved settings.)
class ReviewRevisionNumber final {
public:
    static constexpr std::uint32_t kMinimum = 2;
    static constexpr std::uint32_t kMaximum = 999;
    [[nodiscard]] static std::optional<ReviewRevisionNumber> Check(std::uint32_t value) noexcept;
    [[nodiscard]] std::uint32_t Value() const noexcept;
private:
    explicit ReviewRevisionNumber(std::uint32_t value) noexcept;
    std::uint32_t value_;
};
// <run>/review-r0002 ... <run>/review-r0999: four digits, next to review/ and review-fallback/.
[[nodiscard]] std::filesystem::path RevisionReviewPath(const RecordRun& run, ReviewRevisionNumber revision);
// Makes exactly <run>/review-rNNNN, empty. False, and nothing made, when it is there already. The only maker of that folder.
[[nodiscard]] bool CreateRevisionReviewExclusive(const RecordRun& run, ReviewRevisionNumber revision);

// Writes one new file in a part, exclusively: fails when anything exists under the name, and never follows a link.
void WriteRunFileExclusive(
    const RecordRun& run,
    RunPart part,
    const std::optional<SafeName>& alias,
    const SafeName& name,
    FileSuffix suffix,
    const std::vector<unsigned char>& bytes);

// A new file in a part that is written in pieces (the bytes of a transfer in progress). Exclusive like WriteRunFileExclusive.
class ExclusiveStream {
public:
    virtual ~ExclusiveStream();
    virtual void Write(std::span<const unsigned char> bytes) = 0;
    // Flushes to disk and closes. Throws when either fails. A stream that is destroyed without Finish is closed and left as is.
    virtual void Finish() = 0;
};

[[nodiscard]] std::unique_ptr<ExclusiveStream> OpenExclusiveStream(
    const RecordRun& run,
    RunPart part,
    const std::optional<SafeName>& alias,
    const SafeName& name,
    FileSuffix suffix);

// ---------------------------------------------------------------------------------------------------------------------------
// The original image.

// One image found after a capture. The bytes are not copied: they must outlive the call. A temporary byte string is refused at
// compile time, so a candidate cannot be left pointing at bytes that are already gone.
class Candidate {
public:
    Candidate(std::string_view source_name, const std::vector<unsigned char>& bytes, bool attributable = true) noexcept;
    Candidate(std::string_view source_name, const std::vector<unsigned char>&& bytes, bool attributable = true) = delete;

    [[nodiscard]] std::string_view SourceName() const noexcept;
    [[nodiscard]] const std::vector<unsigned char>& Bytes() const noexcept;
    [[nodiscard]] bool Attributable() const noexcept;

private:
    std::string_view source_name_;
    const std::vector<unsigned char>* bytes_;
    bool attributable_;
};

// The capture entrance names its own diagnostic files. Only the legacy
// caller-owned entrance accepts candidate names supplied by callers.
class CaptureCandidate final {
public:
    explicit CaptureCandidate(const std::vector<unsigned char>& bytes, bool attributable = true) noexcept;
    CaptureCandidate(const std::vector<unsigned char>&& bytes, bool attributable = true) = delete;

    [[nodiscard]] const std::vector<unsigned char>& Bytes() const noexcept;
    [[nodiscard]] bool Attributable() const noexcept;

private:
    const std::vector<unsigned char>* bytes_;
    bool attributable_;
};

struct PersistOutcome {
    bool success{false};
    std::filesystem::path path;
    std::uintmax_t bytes{0};
    std::string sha256;
    std::string error_category;
    std::string error_detail;
};

// Called with a state name and a note (empty when there is none) at the points where the run records a state.
using StateCallback = std::function<void(std::string_view state, std::string_view note)>;

// Keeps exactly one attributable JPEG as capture\<alias>\original.jpg: writes original.jpg.partial, renames it without replacing,
// reads it back and checks size, JPEG markers and SHA-256. Anything else (none, several, late, not a JPEG) is kept in
// quarantine\capture\<alias>\. The deadline is checked before the write, after the partial file, before the rename, after the
// rename and after the read-back; the rename is never done after the deadline.
[[nodiscard]] PersistOutcome PersistOriginalExactlyOne(
    const RecordRun& run,
    const SafeName& alias,
    const std::vector<CaptureCandidate>& candidates,
    std::chrono::steady_clock::time_point deadline,
    const StateCallback& on_state);

// What came of the copy that a transfer wrote (RetireTransportAfterVerifiedOriginal). Only Removed took the file away; every other
// value left the run as it was.
enum class TransportRetire {
    Removed,
    KeptOriginalMissing,   // the run holds no original of this camera
    KeptOriginalDiffers,   // the original could not be read, or it is not the photograph that was recorded
    KeptNoTransferFile,    // there is no copy (nothing to do)
    KeptTransferDiffers,   // the copy could not be read, is not a plain file, or does not hold the bytes of the recorded photograph
    KeptRemoveFailed,      // the copy is in use, or the operating system did not take it away
};

// Takes away the copy of a photograph that its transfer wrote, transport\<alias>.jpg.partial of this run, once the same photograph stands as
// capture\<alias>\original.jpg (#469: a kept photograph is on the disk once, not twice). `bytes` and `sha256` are what
// PersistOriginalExactlyOne answered with success. The original is read again here, and the copy is compared with the same size and SHA-256;
// when either is not that photograph, the copy stays. The name is made here, so no other file of the run, no other camera's copy and no
// file of another run can go. The caller asks once for a camera, after its camera transaction and only while time is left.
//
// Not covered, and kept as evidence on purpose:
//   - the copy that a process left when it ended before this call (nothing looks for it later);
//   - the empty file of a capture that was refused after its transfer was opened and before anything was received;
//   - the copies of the development preview, which has an entrance and a name of its own (<alias>-transport.jpg.partial).
// Never throws, and the answer changes nothing of the capture: it is for the diagnostic line.
[[nodiscard]] TransportRetire RetireTransportAfterVerifiedOriginal(
    const RecordRun& run, const SafeName& alias, std::uint64_t bytes, std::string_view sha256) noexcept;

// How many bytes the current user may still write on the volume that holds the root (#469). nullopt when it cannot be told: the root is not
// made yet, or the operating system does not answer. Reads only and never throws.
[[nodiscard]] std::optional<std::uint64_t> RecordVolumeFreeBytes(const TrustedRecordRoot& root) noexcept;

// ---------------------------------------------------------------------------------------------------------------------------
// Diagnostic lines.
//
// The lines that the camera agent writes to its standard error are kept by the operator application in memory only (200 lines, the
// rest is dropped, and all of it is gone when the application closes). This is the file for the same lines, so that a failed capture
// can be followed after the application or the agent has ended.
//   - Place: <capture records root>\diagnostics\diag-<milliseconds>-<sequence>.log. The folder is made under a root that is there
//     already (the root itself is never made here, so the first-run check of the holds is not touched) and only when no reparse point
//     is in the chain from the volume down. Nothing else is ever written in it, and nothing in it is ever removed, replaced, moved or
//     overwritten: a file is made new and is only appended to by the process that made it. Another process may open a file for reading
//     only while it is written (a line is in the file as soon as it is accepted, with no buffer of the store's own); it cannot open it
//     for writing or appending, delete it or move it.
//   - Content: one line per record, "<UTC time> <line>". A line is kept only when IsKeptDiagnosticLine says it has the shape of a fixed
//     line of the agent and a head that the list of kept heads names (see there). Anything else is refused at this entrance and only
//     counted.
//   - Size: at most kDiagnosticFileMaxBytes in a file, then the next file is started. At most kDiagnosticFilesMax files of the exact name
//     shape stand directly in the folder (a plain file of that name counts; another name, a folder, a link and a file anywhere else do
//     not). When that many stand there, no new file is made and nothing is removed to make room: the lines are dropped and counted
//     (unwritten), and the next try, after the wait, counts the files again.
//   - Failure: nothing here throws. When no file can be made or written, the lines are held in memory (the most recent
//     kDiagnosticPendingMaxLines of them), written when a file can be made again, and counted when they are lost (a full folder drops
//     them at once, as above). The camera work never waits for the disk: DiagnosticLogSink writes from a thread of its own.
// Declarations only, like the rest of this header.

inline constexpr std::size_t kDiagnosticLineMaxChars = 200;
inline constexpr std::size_t kDiagnosticFileMaxBytes = 256U * 1024U;
inline constexpr std::size_t kDiagnosticFilesMax = 256;
inline constexpr std::size_t kDiagnosticPendingMaxLines = 64;
inline constexpr std::size_t kDiagnosticQueueMaxLines = 256;

// The shape of a line that may be written: 1 to kDiagnosticLineMaxChars characters of printable ASCII, words separated by one space,
// at most 16 words. A word is one of
//   - lower case letters, '_' and '-' (no digit, not a run of eight or more letters of a to f), at most 40 characters;
//   - a camera alias, CAM-A to CAM-D;
//   - <key>=<value>. The key is a letter and then letters, digits and '_' (2 to 40 characters) and does not hold a word of a measurement,
//     an identifier, a path or a secret (serial, digest, sha, hash, label, path, folder, secret, token, password, user, value, map,
//     tilt, seam, delta, shift, offset, scale, angle, degree, pitch, roll, position, residual). The value is a word as above, a
//     camera alias, a decimal number of 1 to 6 digits with no sign or point, or "0x" and lower case hexadecimal digits when the key is
//     a result code: 1 to 8 digits for hr, mtp and start_ready, 1 to 4 digits for notice_code. The key "reasons" alone may also hold 1 to
//     8 words of the first kind joined by ',' with no space (the reasons an estimate was refused for, #467).
// A backslash, a slash, a colon, a point, a quote, a non-ASCII character, a control character, a long number and a mix of letters and
// digits in a value are therefore all refused.
[[nodiscard]] bool IsDiagnosticLine(std::string_view line) noexcept;

// A line that may be written: IsDiagnosticLine and a head on the list of kept heads. The head is the first word of the line cut at '='
// ("lease=acquired" has the head "lease"); when the first word is a camera alias, the head is the word after it ("CAM-A failure code=101"
// has the head "failure"). The list holds the heads of the lines that follow a person's press, a step of a capture, the start and the end
// of a Live View session, a failure, and the start and the end of the process, so that what a person does, and not the number of frames
// or turns of a loop, decides how many lines the file takes. A line whose head is not on the list is refused like a line of the wrong
// shape.
[[nodiscard]] bool IsKeptDiagnosticLine(std::string_view line) noexcept;

struct DiagnosticCounts {
    std::uint64_t written{};       // lines that reached a file
    std::uint64_t refused{};       // lines whose shape or head the entrance refused
    std::uint64_t unwritten{};     // lines of the right shape that were lost (no place, a failed write, a full queue, a full folder)
    std::uint32_t files_opened{};
};

// The limits of a file. The camera agent uses the defaults. A caller (a test) can only make them tighter: a larger size or a larger
// number of files is brought back to the constants above, a size below 256 bytes to 256 and a number of files below 1 to 1.
struct DiagnosticLimits {
    std::size_t file_max_bytes{kDiagnosticFileMaxBytes};
    std::size_t files_max{kDiagnosticFilesMax};
    // How long after a failure to make or write a file the next try waits (at most one minute).
    std::chrono::milliseconds retry_after{2000};
};

// The file itself. One thread at a time may call Append and NoteCounts. The root is held, not made: the constructor touches nothing.
class DiagnosticFile final {
public:
    explicit DiagnosticFile(const TrustedRecordRoot& root, const DiagnosticLimits& limits = DiagnosticLimits{});
    ~DiagnosticFile();
    DiagnosticFile(const DiagnosticFile&) = delete;
    DiagnosticFile& operator=(const DiagnosticFile&) = delete;

    // Writes "<UTC time of at> <line>" and returns true when the record reached the file. Never throws.
    [[nodiscard]] bool Append(std::string_view line, std::chrono::system_clock::time_point at) noexcept;
    // Writes one line "diagnostic_log refused=<n> unwritten=<n>" when either count changed since the last one. Never throws.
    void NoteCounts() noexcept;
    // For a caller that refused or lost a line before it reached Append. Both are safe from any thread.
    void CountRefused() noexcept;
    void CountUnwritten() noexcept;
    [[nodiscard]] DiagnosticCounts Counts() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

// The file with a thread of its own: Submit never waits for the disk. At most kDiagnosticQueueMaxLines lines wait; a line that finds
// the queue full is dropped and counted. The destructor writes what is queued and ends the thread.
class DiagnosticLogSink final {
public:
    explicit DiagnosticLogSink(const TrustedRecordRoot& root, const DiagnosticLimits& limits = DiagnosticLimits{});
    ~DiagnosticLogSink();
    DiagnosticLogSink(const DiagnosticLogSink&) = delete;
    DiagnosticLogSink& operator=(const DiagnosticLogSink&) = delete;

    // The sink on the capture records root of the current user (TrustedRecordRoot::ForKnownFolder). nullptr when the root cannot be made or
    // the thread cannot be started: the caller then goes on without a file.
    [[nodiscard]] static std::unique_ptr<DiagnosticLogSink> ForKnownFolder() noexcept;

    // Checks the shape and the head (a line that fails is counted and dropped), queues the line with the time now and returns. Never throws.
    void Submit(std::string_view line) noexcept;
    // Waits until everything queued before the call has been given to the file, or the limit passes. True when it was.
    [[nodiscard]] bool Flush(std::chrono::milliseconds limit) noexcept;
    [[nodiscard]] DiagnosticCounts Counts() const noexcept;

private:
    struct State;
    std::unique_ptr<State> state_;
};

static_assert(!std::is_copy_constructible_v<DiagnosticFile>);
static_assert(!std::is_copy_constructible_v<DiagnosticLogSink>);
static_assert(!std::is_constructible_v<DiagnosticFile, std::filesystem::path>);
static_assert(!std::is_constructible_v<DiagnosticLogSink, std::filesystem::path>);

} // namespace a0::phase0::record_store
