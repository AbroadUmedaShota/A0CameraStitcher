#include "detail/path_ops.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <stdexcept>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {

RecordStoreError::RecordStoreError(const std::string& message) : std::runtime_error(message) {}

std::string NewRunId() {
    static std::atomic<unsigned long long> sequence{0};
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    return "run-" + std::to_string(millis) + '-' + std::to_string(++sequence);
}

SafeName::SafeName(std::string value) : value_(std::move(value)) {}

std::optional<SafeName> SafeName::Check(std::string_view value) {
    if (!detail::IsSafeName(value)) return std::nullopt;
    return SafeName(std::string(value));
}

const std::string& SafeName::Str() const noexcept { return value_; }

RunId::RunId(std::string value) : value_(std::move(value)) {}

std::optional<RunId> RunId::Check(std::string_view value) {
    if (!detail::IsRunIdShape(value)) return std::nullopt;
    return RunId(std::string(value));
}

const std::string& RunId::Str() const noexcept { return value_; }

namespace detail {
namespace {

bool IsMissingAttributesError(DWORD error) noexcept {
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool IsAsciiDigits(std::string_view text, std::size_t minimum, std::size_t maximum) noexcept {
    if (text.size() < minimum || text.size() > maximum) return false;
    return std::all_of(text.begin(), text.end(), [](unsigned char character) {
        return character >= '0' && character <= '9';
    });
}

} // namespace

std::string SanitizeFileName(std::string_view value) {
    std::string result;
    for (const char ch : value) {
        result.push_back(std::isalnum(static_cast<unsigned char>(ch)) || ch == '-' || ch == '_' ? ch : '_');
    }
    return result.empty() ? "candidate" : result;
}

bool IsSafeName(std::string_view value) noexcept {
    if (value.empty() || value.size() > 64) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) || character == '_' || character == '-';
    });
}

bool IsRunIdShape(std::string_view value) noexcept {
    constexpr std::string_view prefix = "run-";
    if (!IsSafeName(value) || !value.starts_with(prefix)) return false;
    const std::string_view rest = value.substr(prefix.size());
    const std::size_t separator = rest.find('-');
    if (separator == std::string_view::npos) return false;
    return IsAsciiDigits(rest.substr(0, separator), 1, 13) &&
        IsAsciiDigits(rest.substr(separator + 1), 1, 10);
}

bool IsReparsePoint(const fs::path& path) {
    SetLastError(ERROR_SUCCESS);
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        return (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    }
    // GitHub Issue #144: GetFileAttributesW はリンクを辿らず reparse point 自身の
    // 属性を返すため、生きた/切れたジャンクションや symlink はこの関数の分岐に
    // 入る前に「INVALID_FILE_ATTRIBUTES ではない」側で正しく検出できる
    // (P/Invoke での実測。err=0 で
    // FILE_ATTRIBUTE_REPARSE_POINT が立つ。共有違反中のファイルも err=0 で
    // 通常属性が返るだけで、この分岐には来ない)。
    // この分岐が塞ぐのは属性取得そのものが失敗するケース: 実測で
    // ERROR_ACCESS_DENIED(5) / ERROR_INVALID_NAME(123) / ERROR_BAD_NETPATH(53)
    // を確認しており、これらは検査できなかっただけなので reparse とみなして
    // fail-closed にする(fail-open で安全と誤判定しない)。
    // 既知の残存ギャップ: ERROR_PATH_NOT_FOUND(3) は「親ディレクトリが未作成」の
    // 正常系(fail-closed が誤検知しないために false が必要)と「MAX_PATH 超過」を
    // 区別できず、後者は今も fail-open のまま(実測確認済み・未解決)。
    // dual_hardware_camera_agent_store.cpp の AttributesOrMissing と同じ方針。
    return !IsMissingAttributesError(GetLastError());
}

void PrepareReparseFreeDirectory(
    const fs::path& trusted_root,
    const fs::path& directory) {
    const fs::path absolute_root = fs::absolute(trusted_root).lexically_normal();
    const fs::path absolute_directory = fs::absolute(directory).lexically_normal();
    const fs::path relative = absolute_directory.lexically_relative(absolute_root);
    if ((!relative.empty() && std::any_of(
            relative.begin(), relative.end(), [](const fs::path& component) {
                return component == "..";
            })) || absolute_root.root_path() != absolute_directory.root_path()) {
        throw std::runtime_error("evidence directory escaped its trusted run root");
    }
    const auto validate_chain = [&](const fs::path& target) {
        fs::path current = target.root_path();
        const fs::path from_volume = target.lexically_relative(current);
        for (const auto& component : from_volume) {
            current /= component;
            if (IsReparsePoint(current)) {
                throw std::runtime_error(
                    "evidence directory path contains a reparse point");
            }
        }
    };
    validate_chain(absolute_root);
    validate_chain(absolute_directory);
    fs::create_directories(absolute_directory);
    validate_chain(absolute_directory);
    std::error_code type_error;
    if (!fs::is_directory(absolute_directory, type_error) || type_error) {
        throw std::runtime_error("evidence directory is not a local directory");
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
// New

void CheckPathLength(const fs::path& path) {
    if (fs::absolute(path).native().size() > kMaxPathChars) {
        throw RecordStoreError("capture record path is too long to be written safely");
    }
}

void RequireReparseFreeChain(const fs::path& target) {
    const fs::path absolute = fs::absolute(target).lexically_normal();
    fs::path current = absolute.root_path();
    for (const auto& component : absolute.lexically_relative(current)) {
        current /= component;
        if (IsReparsePoint(current)) {
            throw RecordStoreError("capture record path contains a reparse point");
        }
    }
}

namespace {

// The directory under the root, as an absolute normalized path. Refuses an escape from the root (`..`, another volume).
fs::path ConfinedDirectory(const fs::path& trusted_root, const fs::path& directory) {
    const fs::path absolute_root = fs::absolute(trusted_root).lexically_normal();
    const fs::path absolute_directory = fs::absolute(directory).lexically_normal();
    const fs::path relative = absolute_directory.lexically_relative(absolute_root);
    if (relative.empty() || std::any_of(
            relative.begin(), relative.end(), [](const fs::path& component) {
                return component == "..";
            }) || absolute_root.root_path() != absolute_directory.root_path()) {
        throw RecordStoreError("capture record path escaped the record root");
    }
    return absolute_directory;
}

bool IsExistingDirectory(const fs::path& path) {
    std::error_code type_error;
    return fs::is_directory(path, type_error) && !type_error;
}

} // namespace

void RequireReparseFreeDirectory(const fs::path& trusted_root, const fs::path& directory) {
    const fs::path absolute_directory = ConfinedDirectory(trusted_root, directory);
    RequireReparseFreeChain(trusted_root);
    RequireReparseFreeChain(absolute_directory);
    if (!IsExistingDirectory(absolute_directory)) {
        throw RecordStoreError("capture record folder is not prepared");
    }
}

void CreateDirectoryExclusive(const fs::path& trusted_root, const fs::path& directory) {
    const fs::path absolute_directory = ConfinedDirectory(trusted_root, directory);
    const fs::path parent = absolute_directory.parent_path();
    RequireReparseFreeChain(trusted_root);
    RequireReparseFreeChain(parent);
    if (!IsExistingDirectory(parent)) {
        throw RecordStoreError("capture record parent folder is not prepared");
    }
    if (!CreateDirectoryW(absolute_directory.c_str(), nullptr)) {
        throw std::system_error(
            static_cast<int>(GetLastError()),
            std::system_category(),
            "cannot exclusively create capture record folder");
    }
    RequireReparseFreeChain(absolute_directory);
    if (!IsExistingDirectory(absolute_directory)) {
        throw RecordStoreError("capture record folder is not a local directory");
    }
}

} // namespace detail
} // namespace a0::phase0::record_store
