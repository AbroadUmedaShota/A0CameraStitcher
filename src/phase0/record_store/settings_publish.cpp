// The three functions of agent_settings.hpp that write into the settings folder. Each one makes its own name from a checked number or
// a hash, checks the length of the path and the chain from the volume down, writes an exclusive partial file, reads it back and moves
// it to the name without replacing. This file calls no file function of the system: it uses the guards of the store (WriteBytesExclusive,
// PublishWithoutReplace, CreateDirectoryExclusive, RequireReparseFreeDirectory, CheckPathLength and ReadBytesNoFollow). It removes nothing.

#include "detail/path_ops.hpp"

#include "a0/phase0/record_store/agent_settings.hpp"
#include "a0/phase0/sha256_hex.hpp"

#include <Windows.h>

#include <cstdio>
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
constexpr std::string_view kProfilePrefix = "wpd-fixed-composite-profile-";
constexpr std::string_view kJsonSuffix = ".json";
constexpr std::string_view kPartialSuffix = ".partial";

// What the readers of these files take; a larger file is not one of ours.
constexpr std::size_t kMaximumRevisionBytes = 16U * 1024U;
constexpr std::size_t kMaximumProfileBytes = 256U * 1024U;
constexpr std::size_t kMaximumMarkBytes = 1024U;

static_assert(detail::kSettingsDigestChars == 16 && detail::kSettingsTagChars == 16);

std::string RevisionName(std::uint32_t number) {
    char text[16]{};
    std::snprintf(text, sizeof text, "r%06u.json", static_cast<unsigned>(number));
    return text;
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

} // namespace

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
        if (bytes.empty() || bytes.size() > kMaximumProfileBytes) throw RecordStoreError("settings record has an invalid length");
        const std::string name = std::string(kProfilePrefix) + DigestOf(a0::phase0::Sha256Hex(bytes)) + std::string(kJsonSuffix);
        (void)PlaceNew(root.Path(), root.Path(), name, bytes, kMaximumProfileBytes);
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

} // namespace a0::phase0::record_store
