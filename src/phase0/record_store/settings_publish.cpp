// The four functions of agent_settings.hpp that write into the settings folder, and the reader of the placement records. Each one makes its own name from a checked number or
// a hash, checks the length of the path and the chain from the volume down, writes an exclusive partial file, reads it back and moves
// it to the name without replacing. This file calls no file function of the system: it uses the guards of the store (WriteBytesExclusive,
// PublishWithoutReplace, CreateDirectoryExclusive, RequireReparseFreeDirectory, CheckPathLength and ReadBytesNoFollow). It removes nothing.

#include "detail/path_ops.hpp"

#include "a0/phase0/record_store/agent_settings.hpp"
#include "a0/phase0/sha256_hex.hpp"

#include <Windows.h>

#include <cstdio>
#include <exception>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {
namespace {

constexpr std::string_view kRevisionFolder = "wpd-fixed-composite-revisions";
constexpr std::string_view kMarkFolder = "wpd-recalibration-marks";
constexpr std::string_view kRigLayoutFolder = "wpd-rig-layouts";
constexpr std::string_view kProfilePrefix = "wpd-fixed-composite-profile-";
constexpr std::string_view kJsonSuffix = ".json";
constexpr std::string_view kPartialSuffix = ".partial";

static_assert(detail::kSettingsDigestChars == 16 && detail::kSettingsTagChars == 16);

std::string RevisionName(std::uint32_t number) {
    char text[16]{};
    std::snprintf(text, sizeof text, "r%06u.json", static_cast<unsigned>(number));
    return text;
}

std::string RigLayoutName(std::uint32_t number) {
    char text[16]{};
    std::snprintf(text, sizeof text, "l%06u.json", static_cast<unsigned>(number));
    return text;
}

// The number of a record name, exactly l<6 digits>.json with a number of 1 or more; 0 for anything else.
std::uint32_t RigLayoutNumberOfName(std::string_view name) noexcept {
    if (name.size() != 12 || name[0] != 'l' || name.substr(7) != kJsonSuffix) return 0;
    std::uint32_t number = 0;
    for (std::size_t index = 1; index < 7; ++index) {
        if (name[index] < '0' || name[index] > '9') return 0;
        number = number * 10 + static_cast<std::uint32_t>(name[index] - '0');
    }
    return number;
}

// The number of a partial file of a record, <record name>.<16 lower-case hex digits>.partial; 0 for anything else.
std::uint32_t RigLayoutNumberOfPartial(std::string_view name) noexcept {
    const std::size_t record_chars = 12;
    if (name.size() != record_chars + 1 + detail::kSettingsTagChars + kPartialSuffix.size()) return 0;
    if (name[record_chars] != '.' || name.substr(name.size() - kPartialSuffix.size()) != kPartialSuffix) return 0;
    for (const char digit : name.substr(record_chars + 1, detail::kSettingsTagChars)) {
        if (!((digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f'))) return 0;
    }
    return RigLayoutNumberOfName(name.substr(0, record_chars));
}

std::string DigestOf(std::string_view sha256_hex) {
    return std::string(sha256_hex.substr(0, detail::kSettingsDigestChars));
}

// A random tag for a partial file, so that a partial that an earlier failure left does not stand in the way of the next try.
std::string Tag() {
    std::random_device device;
    const unsigned first = device();
    const unsigned second = device();
    char text[17]{};
    std::snprintf(text, sizeof text, "%08x%08x", first, second);
    return text;
}

// Places `bytes` as `folder`/`name`. `folder` is under `root` and must be there. A plain file that is there with the same bytes is done;
// anything else under the name is refused. Nothing is written over, nothing is removed.
SettingsPublished PlaceNew(const fs::path& root, const fs::path& folder, const std::string& name,
    const std::vector<unsigned char>& bytes, std::size_t maximum_bytes) {
    if (bytes.empty() || bytes.size() > maximum_bytes) throw RecordStoreError("settings record has an invalid length");
    const fs::path file = folder / name;
    const fs::path partial = folder / (name + "." + Tag() + std::string(kPartialSuffix));
    detail::CheckPathLength(file);
    detail::CheckPathLength(partial);
    detail::RequireReparseFreeDirectory(root, folder);

    std::error_code status_error;
    const auto status = fs::symlink_status(file, status_error);
    if (status.type() != fs::file_type::not_found) {
        if (status.type() == fs::file_type::regular && !detail::IsReparsePoint(file)) {
            const auto there = detail::ReadBytesNoFollow(file, maximum_bytes);
            if (there && *there == bytes) return SettingsPublished::same_bytes;
        }
        throw RecordStoreError("settings record is already there with other content");
    }

    detail::WriteBytesExclusive(partial, bytes);
    detail::RequireReparseFreeChain(partial);
    const auto written = detail::ReadBytesNoFollow(partial, maximum_bytes);
    if (!written || *written != bytes) throw RecordStoreError("settings record changed before it was placed");
    detail::PublishWithoutReplace(partial, file);
    return SettingsPublished::placed;
}

RigLayoutFolder ReadRigLayoutFolder(const TrustedSettingsRoot& root) {
    RigLayoutFolder found;
    const fs::path folder = root.Path() / std::string(kRigLayoutFolder);
    std::error_code status_error;
    const auto status = fs::symlink_status(folder, status_error);
    if (status_error && status.type() != fs::file_type::not_found) {
        found.state = RigLayoutFolderState::unreadable;
        return found;
    }
    if (status.type() == fs::file_type::not_found) return found;
    found.state = RigLayoutFolderState::unreadable;
    if (status.type() != fs::file_type::directory) return found;
    detail::RequireReparseFreeDirectory(root.Path(), folder);

    std::vector<std::uint32_t> numbers;
    for (const auto& entry : fs::directory_iterator(folder)) {
        const std::string name = entry.path().filename().string();
        detail::CheckPathLength(entry.path());
        if (const std::uint32_t number = RigLayoutNumberOfName(name); number != 0) {
            std::error_code entry_error;
            const auto entry_status = entry.symlink_status(entry_error);
            if (entry_error || entry_status.type() != fs::file_type::regular || detail::IsReparsePoint(entry.path())) return found;
            numbers.push_back(number);
        } else if (RigLayoutNumberOfPartial(name) != 0) {
            // A partial file of any number is skipped and not counted. A record appears only when PlaceNew moves its partial
            // to the record's name, so a partial that is still there is the remainder of a write that did not finish, and the
            // highest record is still the layout in force. The next write of the same number uses a new random tag, so the
            // remainder does not stand in its way.
            continue;
        } else {
            return found;
        }
    }
    std::uint32_t newest = 0;
    for (const std::uint32_t number : numbers) {
        if (number > newest) newest = number;
    }
    found.newest_number = newest;
    // No number is missing below the highest (the names are distinct, so a count equal to the highest means 1..highest).
    if (numbers.size() != newest) return found;
    if (newest == 0) {
        found.state = RigLayoutFolderState::none;
        return found;
    }
    const fs::path file = folder / RigLayoutName(newest);
    detail::CheckPathLength(file);
    auto bytes = detail::ReadBytesNoFollow(file, kMaximumRigLayoutBytes);
    if (!bytes) return found;
    found.bytes = std::move(*bytes);
    found.state = RigLayoutFolderState::read;
    return found;
}

} // namespace

std::optional<RigLayoutNumber> RigLayoutNumber::Check(std::uint32_t value) {
    if (value < 1 || value > 999999U) return std::nullopt;
    return RigLayoutNumber(value);
}

std::uint32_t RigLayoutNumber::Value() const noexcept { return value_; }

RigLayoutNumber::RigLayoutNumber(std::uint32_t value) : value_(value) {}

SettingsPublished PublishRevisionExclusive(const TrustedSettingsRoot& root, const RevisionNumber& number,
    const std::vector<unsigned char>& bytes) {
    return detail::Guarded([&] {
        // The first revision is not made here: it is there before the agent writes anything.
        if (number.Value() < 2) throw RecordStoreError("the first revision is not made here");
        const fs::path folder = root.Path() / std::string(kRevisionFolder);
        // A revision is written after the one before it, so a number is never skipped.
        const fs::path before = folder / RevisionName(number.Value() - 1);
        detail::CheckPathLength(before);
        std::error_code status_error;
        const auto status = fs::symlink_status(before, status_error);
        if (status.type() != fs::file_type::regular) throw RecordStoreError("the revision before this one is not there");
        return PlaceNew(root.Path(), folder, RevisionName(number.Value()), bytes, kMaximumRevisionBytes);
    });
}

std::string PublishProfileCopyExclusive(const TrustedSettingsRoot& root, const std::vector<unsigned char>& bytes) {
    return detail::Guarded([&] {
        if (bytes.empty() || bytes.size() > kMaximumProfileCopyBytes) throw RecordStoreError("settings record has an invalid length");
        const std::string name = std::string(kProfilePrefix) + DigestOf(a0::phase0::Sha256Hex(bytes)) + std::string(kJsonSuffix);
        (void)PlaceNew(root.Path(), root.Path(), name, bytes, kMaximumProfileCopyBytes);
        return name;
    });
}

SettingsPublished PublishRecalibrationMarkExclusive(const TrustedSettingsRoot& root, const ProfileSha256& profile,
    const std::vector<unsigned char>& bytes) {
    return detail::Guarded([&] {
        if (bytes.empty() || bytes.size() > kMaximumMarkBytes) throw RecordStoreError("settings record has an invalid length");
        const fs::path folder = root.Path() / std::string(kMarkFolder);
        std::error_code status_error;
        const auto status = fs::symlink_status(folder, status_error);
        if (status.type() == fs::file_type::not_found) {
            // The one folder that is made here, once, under the settings folder.
            try {
                detail::CreateDirectoryExclusive(root.Path(), folder);
            } catch (const std::system_error& error) {
                // Made by someone else since we looked: it is then checked like a folder that was there.
                if (error.code().value() != static_cast<int>(ERROR_ALREADY_EXISTS)) throw;
            }
        }
        return PlaceNew(root.Path(), folder, DigestOf(profile.Str()) + std::string(kJsonSuffix), bytes, kMaximumMarkBytes);
    });
}

SettingsPublished PublishRigLayoutExclusive(const TrustedSettingsRoot& root, const RigLayoutNumber& number,
    const std::vector<unsigned char>& bytes) {
    return detail::Guarded([&] {
        if (bytes.empty() || bytes.size() > kMaximumRigLayoutBytes) throw RecordStoreError("settings record has an invalid length");
        const fs::path folder = root.Path() / std::string(kRigLayoutFolder);
        std::error_code status_error;
        if (number.Value() == 1) {
            const auto status = fs::symlink_status(folder, status_error);
            if (status.type() == fs::file_type::not_found) {
                // The one folder that is made here, once, under the settings folder, for the first record.
                try {
                    detail::CreateDirectoryExclusive(root.Path(), folder);
                } catch (const std::system_error& error) {
                    // Made by someone else since we looked: it is then checked like a folder that was there.
                    if (error.code().value() != static_cast<int>(ERROR_ALREADY_EXISTS)) throw;
                }
            }
        } else {
            // A record is written after the one before it, so a number is never skipped.
            const fs::path before = folder / RigLayoutName(number.Value() - 1);
            detail::CheckPathLength(before);
            const auto status = fs::symlink_status(before, status_error);
            if (status.type() != fs::file_type::regular) throw RecordStoreError("the placement record before this one is not there");
        }
        return PlaceNew(root.Path(), folder, RigLayoutName(number.Value()), bytes, kMaximumRigLayoutBytes);
    });
}

RigLayoutFolder ReadRigLayout(const TrustedSettingsRoot& root) {
    // Every failure of the place or of the system is a folder that cannot be read; the text of the failure is not kept.
    try {
        return ReadRigLayoutFolder(root);
    } catch (const std::exception&) {
        RigLayoutFolder unreadable;
        unreadable.state = RigLayoutFolderState::unreadable;
        return unreadable;
    }
}

} // namespace a0::phase0::record_store
