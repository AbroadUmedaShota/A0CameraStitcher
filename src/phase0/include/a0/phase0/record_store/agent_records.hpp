#pragma once

// The part of the capture record store that the camera agent may use.
//
// Everything the agent writes into the capture record folder goes through this header. It takes no path and no unchecked string:
//   - the record root is made from the known folder of the current user only (TrustedRecordRoot::ForKnownFolder),
//   - a run folder is made exclusively under that root (RecordRun::CreateExclusive),
//   - names are checked once (SafeName::Check, RunId::Check) and only the checked types are accepted afterwards,
//   - places inside a run are named by RunPart, never by a path.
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
//   transport           the folder transport under the run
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

} // namespace a0::phase0::record_store
