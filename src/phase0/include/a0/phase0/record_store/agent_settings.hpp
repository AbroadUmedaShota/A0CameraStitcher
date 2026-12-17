#pragma once

// The part of the store that the camera agent may use to place a calibration in the settings folder.
//
// The settings folder is <local application data>\A0CameraStitcher\phase0. The agent writes four kinds of file there and nothing else:
//   - a new revision of the fixed composite condition, r<6 digits>.json in wpd-fixed-composite-revisions,
//   - the copy of the profile that revision uses, wpd-fixed-composite-profile-<16 digits>.json,
//   - the mark of the calibration, <16 digits>.json in wpd-recalibration-marks,
//   - a record of the placement of the two cameras, l<6 digits>.json in wpd-rig-layouts.
// The names are made here, from a revision number and the hash of the bytes. A function takes a root, a checked number or hash and the
// bytes; it takes no path and no name. Nothing is removed and nothing is replaced: a name that is taken by other bytes is refused, and
// the same bytes under the name count as done.
//
// Like agent_records.hpp this header holds declarations only: a translation unit that includes it carries no write call.

#include "a0/phase0/record_store/agent_records.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace a0::phase0::record_store {

// The most bytes that each of the functions below that write takes. The readers of these files take no more than this, and the sinks of the
// camera agent (wpd_agent_recalibration_sinks.hpp) hold the readers' own limits against these with a static_assert: a file that can be
// written here is a file that can be read.
inline constexpr std::size_t kMaximumRevisionBytes = 16U * 1024U;
inline constexpr std::size_t kMaximumProfileCopyBytes = 256U * 1024U;
inline constexpr std::size_t kMaximumMarkBytes = 1024U;
inline constexpr std::size_t kMaximumRigLayoutBytes = 1024U;

// <local application data>\A0CameraStitcher\phase0. There is one maker, ForSameKnownFolder: it takes the capture records root (which
// was made from the known folder of the user) and works the place out from the folder above it, so the two roots come from the same
// known folder and from nowhere else. It checks the place as the capture records root is checked (a drive-qualified local path on a
// fixed drive, no device or stream syntax, a length that leaves room for the longest path written here, no reparse point from the
// volume down), refuses a root that is inside the other or the other way round (or that cannot be normalized), and makes nothing:
// when phase0 is not there it refuses. No constructor takes a path.
class TrustedSettingsRoot final {
public:
    [[nodiscard]] static TrustedSettingsRoot ForSameKnownFolder(const TrustedRecordRoot& records);
    // For the readers of the condition and of the marks. No function that writes takes a path.
    [[nodiscard]] const std::filesystem::path& Path() const noexcept;

private:
    explicit TrustedSettingsRoot(std::filesystem::path path);
    std::filesystem::path path_;
};

static_assert(!std::is_constructible_v<TrustedSettingsRoot, std::filesystem::path>);
static_assert(!std::is_convertible_v<std::filesystem::path, TrustedSettingsRoot>);
static_assert(!std::is_default_constructible_v<TrustedSettingsRoot>);
static_assert(!std::is_convertible_v<TrustedSettingsRoot, TrustedRecordRoot>);
static_assert(!std::is_convertible_v<TrustedRecordRoot, TrustedSettingsRoot>);

// A revision number, 1 to 999999. Made by Check only.
class RevisionNumber final {
public:
    [[nodiscard]] static std::optional<RevisionNumber> Check(std::uint32_t value);
    [[nodiscard]] std::uint32_t Value() const noexcept;

private:
    explicit RevisionNumber(std::uint32_t value);
    std::uint32_t value_;
};

// The number of a placement record, 1 to 999999. Made by Check only.
class RigLayoutNumber final {
public:
    [[nodiscard]] static std::optional<RigLayoutNumber> Check(std::uint32_t value);
    [[nodiscard]] std::uint32_t Value() const noexcept;

private:
    explicit RigLayoutNumber(std::uint32_t value);
    std::uint32_t value_;
};

// The SHA-256 of a profile as 64 lower-case hex digits. Made by Check only.
class ProfileSha256 final {
public:
    [[nodiscard]] static std::optional<ProfileSha256> Check(std::string_view value);
    [[nodiscard]] const std::string& Str() const noexcept;

private:
    explicit ProfileSha256(std::string value);
    std::string value_;
};

// placed: the file was not there and is now. same_bytes: the file was there with these bytes, and nothing was written.
enum class SettingsPublished { placed, same_bytes };

// Each function below writes a new file under a name that it makes, as an exclusive <name>.<random tag>.partial that is read back and
// then moved to the name without replacing (the chain of folders is checked just before). Other bytes under the name make it throw
// RecordStoreError and write nothing. A partial file that a failure leaves is left as it is; the readers skip it. Nothing is removed.
// Every failure, of the place, the length, the name or the system, comes out as a RecordStoreError with a fixed text.

// r<6 digits>.json in wpd-fixed-composite-revisions (the folder must be there). The first revision is not made here: number 1 is refused,
// and a revision from the second on needs the one before it, so a number is never skipped. 1 byte to 16 KiB.
SettingsPublished PublishRevisionExclusive(const TrustedSettingsRoot& root, const RevisionNumber& number, const std::vector<unsigned char>& bytes);

// wpd-fixed-composite-profile-<first 16 digits of the SHA-256 of bytes>.json under the settings folder. Returns that name. 1 byte to
// 256 KiB.
std::string PublishProfileCopyExclusive(const TrustedSettingsRoot& root, const std::vector<unsigned char>& bytes);

// <first 16 digits of the profile's SHA-256>.json in wpd-recalibration-marks. That one folder is made here when it is missing, and only
// here. 1 byte to 1 KiB.
SettingsPublished PublishRecalibrationMarkExclusive(const TrustedSettingsRoot& root, const ProfileSha256& profile,
    const std::vector<unsigned char>& bytes);

// l<6 digits>.json in wpd-rig-layouts. Number 1 is placed when nothing else is there; from the second on the file of the number before
// it must be there (a plain file), so a number is never skipped. The folder is made here when it is missing, once, for number 1 only.
// 1 byte to 1 KiB. The caller has parsed the bytes again and found the number in them equal to `number` before it calls this.
SettingsPublished PublishRigLayoutExclusive(const TrustedSettingsRoot& root, const RigLayoutNumber& number,
    const std::vector<unsigned char>& bytes);

// What the reader of the placement records found in wpd-rig-layouts. It looks at the folder and at the highest record only; it does not
// read the records below it and it does not look into the bytes (the caller parses them and compares the sequence in them with
// newest_number).
//   none:       the folder is not there, or is there and empty. Nothing was read.
//   read:       the names are l000001.json to l<newest_number>.json with no gap, nothing else is in the folder (a partial file of a number
//               up to the newest is a leftover of a failed write and is skipped), the highest record is a plain file of 1 byte to 1 KiB,
//               and `bytes` are its bytes.
//   unreadable: any other state of the folder (a name that is not a record or a partial of one, a number missing below the highest, a
//               partial file above the highest, a link, a folder in place of a record, more than 1 KiB, a failure of the system).
//               newest_number is the highest record number that was seen (0 when none), `bytes` are empty.
enum class RigLayoutFolderState { none, read, unreadable };
struct RigLayoutFolder {
    RigLayoutFolderState state{RigLayoutFolderState::none};
    std::vector<unsigned char> bytes;
    std::uint32_t newest_number{};
};
[[nodiscard]] RigLayoutFolder ReadRigLayout(const TrustedSettingsRoot& root);

} // namespace a0::phase0::record_store
