// The only place that makes a TrustedRecordRoot. The place is <local application data>\A0CameraStitcher\operator-wpd, worked
// out from the known folder of the user; no path, environment variable or option can move it.

#include "detail/path_ops.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {
namespace {

constexpr wchar_t kRootFolderName[] = L"operator-wpd";

// The start of the text of a refusal. The capture records root is the default; the root of the settings folder gives its own.
constexpr char kCaptureRootHead[] = "capture record root cannot be used: ";

[[noreturn]] void Refuse(const char* head, const char* reason) {
    throw RecordStoreError(std::string(head) + reason);
}

bool IsDriveLetter(wchar_t value) noexcept {
    return (value >= L'A' && value <= L'Z') || (value >= L'a' && value <= L'z');
}

// CON, PRN, AUX, NUL, COM1-9, LPT1-9 (with or without an extension), compared without case.
bool IsDeviceName(std::wstring_view component) {
    std::wstring stem(component.substr(0, component.find(L'.')));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    std::transform(stem.begin(), stem.end(), stem.begin(), [](wchar_t value) {
        return value >= L'a' && value <= L'z' ? static_cast<wchar_t>(value - L'a' + L'A') : value;
    });
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" ||
        stem == L"CONIN$" || stem == L"CONOUT$") {
        return true;
    }
    return stem.size() == 4 && (stem.starts_with(L"COM") || stem.starts_with(L"LPT")) &&
        stem[3] >= L'1' && stem[3] <= L'9';
}

// The text checks. None of them touches the file system, so a network or device name is refused before it is looked at.
void CheckRootTextOf(const fs::path& root, std::size_t max_chars, const char* head) {
    const std::wstring native = root.native();
    if (native.empty() || !root.is_absolute()) Refuse(head, "it is not an absolute path");
    if (native.find(L'\0') != std::wstring::npos) Refuse(head, "it contains a NUL character");
    if (native.starts_with(L"\\\\") || native.starts_with(L"//")) {
        Refuse(head, "it is a network, device or extended-length path");
    }
    if (native.size() < 3 || !IsDriveLetter(native[0]) || native[1] != L':' || native[2] != L'\\') {
        Refuse(head, "it is not a drive-qualified local path");
    }
    if (native.find(L':', 2) != std::wstring::npos) Refuse(head, "it names an alternate data stream");
    if (native.find(L'/') != std::wstring::npos) Refuse(head, "it has a forward slash");

    // The path must be what the system would make of it: no `.`, `..`, doubled separator or trailing space or dot is left to be
    // resolved later.
    const DWORD required = GetFullPathNameW(native.c_str(), 0, nullptr, nullptr);
    if (required == 0) Refuse(head, "it cannot be normalized");
    std::wstring normalized(static_cast<std::size_t>(required), L'\0');
    const DWORD written = GetFullPathNameW(native.c_str(), required, normalized.data(), nullptr);
    if (written == 0 || written >= required) Refuse(head, "it cannot be normalized");
    normalized.resize(written);
    if (normalized != native) Refuse(head, "it is not in normalized form");

    for (const auto& component : root.relative_path()) {
        const std::wstring text = component.native();
        if (text.empty()) Refuse(head, "it has an empty folder name");
        if (text.back() == L'.' || text.back() == L' ') Refuse(head, "a folder name ends in a dot or a space");
        if (IsDeviceName(text)) Refuse(head, "a folder name is a device name");
    }
    if (native.size() > max_chars) Refuse(head, "it is too long");
}

void CheckRootPlaceOf(const fs::path& root, const char* head) {
    const std::wstring native = root.native();
    const std::wstring drive_root{native[0], L':', L'\\'};
    if (detail::DriveTypeOf(drive_root) != DRIVE_FIXED) Refuse(head, "it is not on a fixed local drive");
    detail::RequireReparseFreeChain(root);
}

} // namespace

TrustedRecordRoot TrustedRecordRoot::ForKnownFolder() {
    return detail::Guarded([] {
        const fs::path root = detail::KnownFolderBase() / kRootFolderName;
        CheckRootTextOf(root, detail::kMaxRootChars, kCaptureRootHead);
        CheckRootPlaceOf(root, kCaptureRootHead);
        return TrustedRecordRoot(root);
    });
}

namespace detail {

void CheckRootText(const fs::path& root, std::size_t max_chars) { CheckRootTextOf(root, max_chars, kCaptureRootHead); }

void CheckRootText(const fs::path& root, std::size_t max_chars, const char* head) { CheckRootTextOf(root, max_chars, head); }

void CheckRootPlace(const fs::path& root) { CheckRootPlaceOf(root, kCaptureRootHead); }

void CheckRootPlace(const fs::path& root, const char* head) { CheckRootPlaceOf(root, head); }

} // namespace detail

} // namespace a0::phase0::record_store
