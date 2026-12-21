#pragma once

// Private to the capture record store. The functions here take paths; they are reached from the store's own sources only. The
// camera agent includes agent_records.hpp, never this header.

#include "a0/phase0/record_store/agent_records.hpp"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

namespace a0::phase0::record_store::detail {

// ---------------------------------------------------------------------------------------------------------------------------
// Lengths. A path of 260 characters or more does not fit in MAX_PATH, and the reparse-point check cannot tell a path that is too
// long from a parent that is not made yet (see IsReparsePoint). The root is therefore kept short enough that the longest path the
// store makes stays below the limit, and every path is checked again before it is made, opened or moved.
inline constexpr std::size_t kMaxPathChars = 259;
// run-<13 digits>-<10 digits>
inline constexpr std::size_t kMaxRunIdChars = 4 + 13 + 1 + 10;
// CAM-A, CAM-B, CAM-C, CAM-D
inline constexpr std::size_t kMaxAliasChars = 5;
// camera-original_jpg: the name the camera agent gives the image it receives, after SanitizeFileName
inline constexpr std::size_t kMaxSourceNameChars = 19;

// \pairs\<run>\quarantine\capture\<alias>\watchdog_<source name>.bin, the longest path of the places that hold a capture.
inline constexpr std::size_t kLongestCaptureRelativeChars =
    (1 + sizeof("pairs") - 1) +
    (1 + kMaxRunIdChars) +
    (1 + sizeof("quarantine") - 1) +
    (1 + sizeof("capture") - 1) +
    (1 + kMaxAliasChars) +
    (1 + sizeof("watchdog_") - 1 + kMaxSourceNameChars + sizeof(".bin") - 1);

// The longest name in the folder recalibration of a run (recalibration-report.json; the others are shorter) and in its folder review
// (the sample composite's report written as a partial file: uncalibrated-review.json.partial).
inline constexpr std::size_t kMaxRecalibrationRecordNameChars = sizeof("recalibration-report.json") - 1;
inline constexpr std::size_t kMaxRecalibrationReviewNameChars = sizeof("uncalibrated-review.json.partial") - 1;

// \pairs\<run>\recalibration\<name> and \pairs\<run>\recalibration\review\<name>.
inline constexpr std::size_t kLongestRecalibrationRecordRelativeChars =
    (1 + sizeof("pairs") - 1) +
    (1 + kMaxRunIdChars) +
    (1 + sizeof("recalibration") - 1) +
    (1 + kMaxRecalibrationRecordNameChars);
inline constexpr std::size_t kLongestRecalibrationReviewRelativeChars =
    (1 + sizeof("pairs") - 1) +
    (1 + kMaxRunIdChars) +
    (1 + sizeof("recalibration") - 1) +
    (1 + sizeof("review") - 1) +
    (1 + kMaxRecalibrationReviewNameChars);

// The longest path under the root, of every place that the store makes.
inline constexpr std::size_t kLongestRelativeChars =
    (kLongestCaptureRelativeChars > kLongestRecalibrationRecordRelativeChars
        ? (kLongestCaptureRelativeChars > kLongestRecalibrationReviewRelativeChars
            ? kLongestCaptureRelativeChars : kLongestRecalibrationReviewRelativeChars)
        : (kLongestRecalibrationRecordRelativeChars > kLongestRecalibrationReviewRelativeChars
            ? kLongestRecalibrationRecordRelativeChars : kLongestRecalibrationReviewRelativeChars));

inline constexpr std::size_t kMaxRootChars = kMaxPathChars - kLongestRelativeChars;
static_assert(kLongestCaptureRelativeChars == 93);
static_assert(kLongestRecalibrationRecordRelativeChars == 75);
static_assert(kLongestRecalibrationReviewRelativeChars == 89);
// The places of a calibration job are shorter than the longest place of a capture, so the root's limit stays as it was.
static_assert(kLongestRelativeChars == 93);
static_assert(kMaxRootChars == 166);

// The places of the settings folder (<local application data>\A0CameraStitcher\phase0) that the settings entrance writes into. A partial
// file is <name>.<tag>.partial with a tag of kSettingsTagChars random hex digits. The longest path of each place, relative to the
// settings root:
//   \wpd-fixed-composite-revisions\r<6 digits>.json.<tag>.partial
//   \wpd-fixed-composite-profile-<16 digits>.json.<tag>.partial
//   \wpd-recalibration-marks\<16 digits>.json.<tag>.partial
//   \wpd-rig-layouts\l<6 digits>.json.<tag>.partial
inline constexpr std::size_t kSettingsTagChars = 16;
inline constexpr std::size_t kSettingsDigestChars = 16;
inline constexpr std::size_t kLongestSettingsRevisionRelativeChars =
    (1 + sizeof("wpd-fixed-composite-revisions") - 1) +
    (1 + sizeof("r000000.json") - 1 + 1 + kSettingsTagChars + sizeof(".partial") - 1);
inline constexpr std::size_t kLongestSettingsProfileRelativeChars =
    1 + sizeof("wpd-fixed-composite-profile-") - 1 + kSettingsDigestChars + sizeof(".json") - 1 +
    1 + kSettingsTagChars + sizeof(".partial") - 1;
inline constexpr std::size_t kLongestSettingsMarkRelativeChars =
    (1 + sizeof("wpd-recalibration-marks") - 1) +
    (1 + kSettingsDigestChars + sizeof(".json") - 1 + 1 + kSettingsTagChars + sizeof(".partial") - 1);
inline constexpr std::size_t kLongestSettingsRigLayoutRelativeChars =
    (1 + sizeof("wpd-rig-layouts") - 1) +
    (1 + sizeof("l000000.json") - 1 + 1 + kSettingsTagChars + sizeof(".partial") - 1);
inline constexpr std::size_t kLongestSettingsRelativeChars =
    (kLongestSettingsRevisionRelativeChars > kLongestSettingsProfileRelativeChars
        ? (kLongestSettingsRevisionRelativeChars > kLongestSettingsMarkRelativeChars
            ? kLongestSettingsRevisionRelativeChars : kLongestSettingsMarkRelativeChars)
        : (kLongestSettingsProfileRelativeChars > kLongestSettingsMarkRelativeChars
            ? kLongestSettingsProfileRelativeChars : kLongestSettingsMarkRelativeChars));
inline constexpr std::size_t kMaxSettingsRootChars = kMaxPathChars - kLongestSettingsRelativeChars;
static_assert(kLongestSettingsRevisionRelativeChars == 68);
static_assert(kLongestSettingsProfileRelativeChars == 75);
static_assert(kLongestSettingsMarkRelativeChars == 71);
static_assert(kLongestSettingsRigLayoutRelativeChars == 54);
static_assert(kLongestSettingsRigLayoutRelativeChars <= kLongestSettingsRelativeChars);
static_assert(kLongestSettingsRelativeChars == 75);
static_assert(kMaxSettingsRootChars == 184);

// Runs `action` and reports a failure of it as a RecordStoreError with a fixed text. A runtime error of any kind (the guards of the
// store, the file system, the operating system) becomes one; the text never holds a path, because the text of a file system error
// does. The operating system's error code, when there is one, is kept as a number. Other kinds of exception pass through.
template <typename Action>
auto Guarded(Action&& action) -> decltype(action()) {
    try {
        return action();
    } catch (const RecordStoreError&) {
        throw;
    } catch (const std::system_error& error) {
        throw RecordStoreError("capture record operation failed, error code " + std::to_string(error.code().value()));
    } catch (const std::runtime_error&) {
        throw RecordStoreError("capture record place is not safe to write");
    }
}

// Throws RecordStoreError when the path (as an absolute path) has more than kMaxPathChars characters.
void CheckPathLength(const std::filesystem::path& path);

// ---------------------------------------------------------------------------------------------------------------------------
// Moved from the evidence writer without a change of behaviour.

[[nodiscard]] std::string SanitizeFileName(std::string_view value);
[[nodiscard]] bool IsSafeName(std::string_view value) noexcept;
[[nodiscard]] bool IsReparsePoint(const std::filesystem::path& path);
void PrepareReparseFreeDirectory(
    const std::filesystem::path& trusted_root,
    const std::filesystem::path& directory);
void WriteBytesExclusive(
    const std::filesystem::path& path,
    const std::vector<unsigned char>& bytes);

// ---------------------------------------------------------------------------------------------------------------------------
// New.

[[nodiscard]] bool IsRunIdShape(std::string_view value) noexcept;

// Throws RecordStoreError when `target` or any folder above it, from the volume down, is a reparse point.
void RequireReparseFreeChain(const std::filesystem::path& target);

// Like PrepareReparseFreeDirectory but makes nothing: `directory` must exist under `trusted_root`, be a directory, and have no
// reparse point in its chain (the root's chain included).
void RequireReparseFreeDirectory(
    const std::filesystem::path& trusted_root,
    const std::filesystem::path& directory);

// Makes exactly one folder. Its parent must exist and be a reparse-free directory under `trusted_root`; refuses when the folder
// already exists. The chain is checked again after the folder is made.
void CreateDirectoryExclusive(
    const std::filesystem::path& trusted_root,
    const std::filesystem::path& directory);

// Moves `from` to `to` without replacing. Checks both parent chains just before the move.
void PublishWithoutReplace(
    const std::filesystem::path& from,
    const std::filesystem::path& to);

// Who else may open a file that OpenExclusiveFile made, for as long as the stream is open.
//   none:      nobody (every record of a capture).
//   read_only: another process may open it for reading, and for nothing else: it cannot open it for writing or appending, delete it or
//              move it. Only the diagnostic file asks for this.
enum class StreamSharing { none, read_only };

// A new file written in pieces: fails when anything exists under the name and never follows a link. Every Write goes to the file at once
// (the handle is opened write-through and the stream holds no buffer of its own), so a reader that the sharing lets in sees all of it.
[[nodiscard]] std::unique_ptr<ExclusiveStream> OpenExclusiveFile(
    const std::filesystem::path& path,
    StreamSharing sharing = StreamSharing::none);

[[nodiscard]] PersistOutcome PersistOriginalExactlyOne(
    const std::filesystem::path& run_root,
    std::string_view transaction_id,
    std::string_view camera_alias,
    const std::vector<Candidate>& candidates,
    std::optional<std::chrono::steady_clock::time_point> transaction_deadline,
    const std::function<void()>& before_atomic_rename,
    const std::function<std::chrono::steady_clock::time_point()>& steady_now,
    const StateCallback& on_state);

// Longest path that PersistOriginalExactlyOne makes for these candidates; the caller checks it against kMaxPathChars.
[[nodiscard]] std::size_t LongestPersistPathChars(
    const std::filesystem::path& run_root,
    std::string_view transaction_id,
    std::string_view camera_alias,
    const std::vector<Candidate>& candidates);

// ---------------------------------------------------------------------------------------------------------------------------
// The checks of a root (record_root_known_folder.cpp), used for the root of the capture records and the root of the settings.

// Text only, no file system: an absolute drive-qualified local path in normalized form with no device or stream syntax, no folder name
// that ends in a dot or a space or is a device name, and at most `max_chars` characters. Throws RecordStoreError.
void CheckRootText(const std::filesystem::path& root, std::size_t max_chars);
// The same, with the start of the text of a refusal given (the refusal of the capture records root starts "capture record root cannot be
// used: "; the root of another kind of place gives its own).
void CheckRootText(const std::filesystem::path& root, std::size_t max_chars, const char* head);
// The place: a fixed drive, and no reparse point from the volume down. Makes nothing. Throws RecordStoreError.
void CheckRootPlace(const std::filesystem::path& root);
void CheckRootPlace(const std::filesystem::path& root, const char* head);

// Reads a file that is there, is a plain file (not a link, not a folder) on a disk, and holds between 1 and `max_bytes` bytes; the
// link itself is opened, never what it points to. nullopt for anything else (missing, empty, too large, a link, a folder, unreadable).
// The caller has checked the length of the path and the folder chain.
[[nodiscard]] std::optional<std::vector<unsigned char>> ReadBytesNoFollow(const std::filesystem::path& path, std::size_t max_bytes);

// ---------------------------------------------------------------------------------------------------------------------------
// Two questions that the root check asks of the system. They are only declared here. The definitions are in one of two small
// libraries: the real one (known folder, GetDriveTypeW) or the one that tests link to choose the answers.

// <local application data>\A0CameraStitcher
[[nodiscard]] std::filesystem::path KnownFolderBase();
// GetDriveTypeW of "X:\". The value is the Win32 drive type (DRIVE_FIXED is 3).
[[nodiscard]] unsigned DriveTypeOf(const std::wstring& drive_root);

} // namespace a0::phase0::record_store::detail
