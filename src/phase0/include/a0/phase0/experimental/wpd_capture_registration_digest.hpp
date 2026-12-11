#pragma once

#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/sha256_hex.hpp"
#include "a0/common/protocol_json.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

struct CaptureRegistrationSnapshot {
    std::string map_sha256;
    std::array<std::string, 2> identities;
};

namespace capture_registration_detail {
inline constexpr DWORD kMaximumMapBytes = 4096;
struct InvalidMap {
    [[noreturn]] static void Fail(std::string_view, std::string_view) { throw InvalidMap{}; }
};

// Parse exactly the bytes that are hashed. Neither result belongs in a log or display.
[[nodiscard]] inline std::optional<CaptureRegistrationSnapshot> Parse(const std::vector<unsigned char>& bytes) {
    namespace json = a0::common::protocol_json;
    try {
        if (bytes.empty() || bytes.size() > kMaximumMapBytes) return std::nullopt;
        const std::string_view raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        const auto document = json::BasicJsonParser<InvalidMap, kMaximumMapBytes>(raw).Parse();
        if (document.kind != json::JsonKind::object || document.object.size() != 2) return std::nullopt;
        CaptureRegistrationSnapshot registration;
        constexpr std::array aliases{"CAM-A", "CAM-B"};
        for (std::size_t i = 0; i < aliases.size(); ++i) {
            const auto item = document.object.find(aliases[i]);
            if (item == document.object.end() || item->second.kind != json::JsonKind::string) return std::nullopt;
            const auto& identity = item->second.string;
            if (identity.size() != 64 || !std::ranges::all_of(identity, [](char ch) {
                return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
            })) return std::nullopt;
            registration.identities[i] = identity;
        }
        if (registration.identities[0] == registration.identities[1]) return std::nullopt;
        registration.map_sha256 = Sha256Hex(bytes);
        return registration;
    } catch (...) {
        return std::nullopt;
    }
}
} // namespace capture_registration_detail

// Capture holds and approvals bind to the exact bytes of the same local map. Each directory and
// the file are opened without following reparse points, and held while the bytes are hashed.
[[nodiscard]] inline std::optional<CaptureRegistrationSnapshot> ReadCaptureRegistrationSnapshot() {
    try {
        using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
        const auto path = AgentIdentityMapPath();
        auto parent = path.root_path();
        if (!path.is_absolute() || GetDriveTypeW(parent.c_str()) != DRIVE_FIXED) return std::nullopt;

        std::vector<Handle> parents;
        const auto pin = [&](const std::filesystem::path& directory) {
            const HANDLE opened = CreateFileW(directory.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (opened == INVALID_HANDLE_VALUE) return false;
            Handle handle(opened, ::CloseHandle);
            BY_HANDLE_FILE_INFORMATION information{};
            if (!GetFileInformationByHandle(handle.get(), &information) ||
                !(information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                (information.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
            parents.push_back(std::move(handle));
            return true;
        };
        if (!pin(parent)) return std::nullopt;
        for (const auto& component : path.parent_path().relative_path()) {
            if (component == L"." || component == L"..") return std::nullopt;
            parent /= component;
            if (!pin(parent)) return std::nullopt;
        }
        const HANDLE opened = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (opened == INVALID_HANDLE_VALUE) return std::nullopt;
        const Handle file(opened, ::CloseHandle);
        BY_HANDLE_FILE_INFORMATION information{};
        if (GetFileType(file.get()) != FILE_TYPE_DISK || !GetFileInformationByHandle(file.get(), &information) ||
            (information.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            information.nFileSizeHigh != 0 || information.nFileSizeLow == 0 ||
            information.nFileSizeLow > capture_registration_detail::kMaximumMapBytes) {
            return std::nullopt;
        }
        std::vector<unsigned char> bytes(information.nFileSizeLow);
        DWORD read = 0;
        if (!ReadFile(file.get(), bytes.data(), information.nFileSizeLow, &read, nullptr) ||
            read != information.nFileSizeLow) return std::nullopt;
        return capture_registration_detail::Parse(bytes);
    } catch (...) {
        return std::nullopt;
    }
}

[[nodiscard]] inline std::optional<std::string> ReadCaptureRegistrationDigest() {
    if (auto registration = ReadCaptureRegistrationSnapshot()) return std::move(registration->map_sha256);
    return std::nullopt;
}

} // namespace a0::phase0::experimental
