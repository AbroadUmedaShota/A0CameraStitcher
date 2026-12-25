// The one place of the capture record store that takes a file away (RetireTransportAfterVerifiedOriginal of agent_records.hpp, #469).
//
// What may go is the copy that a transfer wrote while the photograph came from the camera, transport\<alias>.jpg.partial of the run that is
// given, and nothing else: the name is made here from the checked alias, so no caller can name another file. It goes only when the original
// of the same run and the same camera was read again just now and is the photograph that was recorded (size and SHA-256), and only when the
// copy itself holds the same bytes. Anything that does not match, cannot be read or cannot be told leaves the copy where it is.
//
// The copy is read and taken away through one handle that nothing else can share, so the file that goes is the file that was compared; the
// handle is opened on the name itself and never through a link. No path is given to a removing call.

#include "detail/path_ops.hpp"

#include "a0/phase0/sha256_hex.hpp"

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {

namespace {

// Nothing stands under the name. A name that cannot be inspected is not "missing".
bool IsMissing(const fs::path& path) noexcept {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    const DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool IsRecordedPhotograph(const std::vector<unsigned char>& content, std::uint64_t bytes, std::string_view sha256) {
    return content.size() == bytes && Sha256Hex(content) == sha256;
}

// Empty: the original of this camera is on the disk and is the photograph that was recorded.
std::optional<TransportRetire> OriginalKeepsTransport(const RecordRun& run, const SafeName& alias, std::uint64_t bytes, std::string_view sha256) {
    const fs::path folder = run.Path() / "capture" / alias.Str();
    const fs::path original = folder / "original.jpg";
    detail::CheckPathLength(original);
    if (IsMissing(original)) return TransportRetire::KeptOriginalMissing;
    detail::RequireReparseFreeDirectory(run.RootPath(), run.Path());
    detail::RequireReparseFreeDirectory(run.Path(), folder);
    const auto content = detail::ReadBytesNoFollow(original, kMaximumJpegBytes);
    if (!content || !IsRecordedPhotograph(*content, bytes, sha256)) return TransportRetire::KeptOriginalDiffers;
    return std::nullopt;
}

// The content of the open file when it is a plain file of the recorded size. The size is looked at before anything is read.
std::optional<std::vector<unsigned char>> ReadPlainFile(HANDLE file, std::uint64_t bytes) {
    BY_HANDLE_FILE_INFORMATION information{};
    if (GetFileType(file) != FILE_TYPE_DISK || !GetFileInformationByHandle(file, &information) ||
        (information.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0 ||
        information.nFileSizeHigh != 0 || information.nFileSizeLow == 0 || information.nFileSizeLow > kMaximumJpegBytes ||
        information.nFileSizeLow != bytes) {
        return std::nullopt;
    }
    std::vector<unsigned char> content(information.nFileSizeLow);
    DWORD read = 0;
    if (!ReadFile(file, content.data(), information.nFileSizeLow, &read, nullptr) || read != information.nFileSizeLow) return std::nullopt;
    return content;
}

// Compares the open copy and, when it is the recorded photograph, marks it to go when the handle closes.
TransportRetire RetireOpenCopy(HANDLE file, std::uint64_t bytes, std::string_view sha256) noexcept {
    try {
        const auto content = ReadPlainFile(file, bytes);
        if (!content || !IsRecordedPhotograph(*content, bytes, sha256)) return TransportRetire::KeptTransferDiffers;
    } catch (...) {
        return TransportRetire::KeptTransferDiffers;
    }
    // The one member of the structure says that the file goes.
    FILE_DISPOSITION_INFO disposition{TRUE};
    return SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof(disposition)) ? TransportRetire::Removed
                                                                                                   : TransportRetire::KeptRemoveFailed;
}

TransportRetire RetireCopy(const RecordRun& run, const SafeName& alias, std::uint64_t bytes, std::string_view sha256) {
    const fs::path folder = run.Path() / "transport";
    const fs::path copy = folder / (alias.Str() + ".jpg.partial");
    detail::CheckPathLength(copy);
    if (IsMissing(copy)) return TransportRetire::KeptNoTransferFile;
    detail::RequireReparseFreeDirectory(run.Path(), folder);
    const HANDLE file = CreateFileW(copy.c_str(), GENERIC_READ | DELETE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        // A folder under the name cannot be opened this way (access is denied): it is not the copy.
        const DWORD attributes = GetFileAttributesW(copy.c_str());
        const bool folder_there = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        return folder_there ? TransportRetire::KeptTransferDiffers : TransportRetire::KeptRemoveFailed;
    }
    const auto outcome = RetireOpenCopy(file, bytes, sha256);
    const bool closed = CloseHandle(file) != 0;
    return outcome == TransportRetire::Removed && !closed ? TransportRetire::KeptRemoveFailed : outcome;
}

} // namespace

TransportRetire RetireTransportAfterVerifiedOriginal(
    const RecordRun& run, const SafeName& alias, std::uint64_t bytes, std::string_view sha256) noexcept {
    try {
        if (const auto kept = OriginalKeepsTransport(run, alias, bytes, sha256)) return *kept;
    } catch (...) {
        return TransportRetire::KeptOriginalDiffers;
    }
    try {
        return RetireCopy(run, alias, bytes, sha256);
    } catch (...) {
        return TransportRetire::KeptTransferDiffers;
    }
}

} // namespace a0::phase0::record_store
