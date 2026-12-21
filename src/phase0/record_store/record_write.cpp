#include "detail/path_ops.hpp"

#include <Windows.h>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {

ExclusiveStream::~ExclusiveStream() = default;

namespace detail {

void WriteBytesExclusive(const fs::path& path, const std::vector<unsigned char>& bytes) {
    std::error_code parent_error;
    if (!fs::is_directory(path.parent_path(), parent_error) || parent_error) {
        throw std::runtime_error("evidence parent directory was not prepared");
    }
    HANDLE handle = CreateFileW(
        path.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_NEW,
        // GitHub Issue #144: FILE_FLAG_OPEN_REPARSE_POINT が無いと CREATE_NEW は
        // リンクを辿るため、事前に切れた symlink を置かれると証跡(canonical
        // original を含む)が攻撃者の選んだパスへ書かれる。リンク自体を開く指定に
        // して、何かが既に存在するパスへは書かずに fail-closed にする。
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_OPEN_REPARSE_POINT,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        throw std::system_error(
            static_cast<int>(GetLastError()),
            std::system_category(),
            "cannot exclusively create evidence file");
    }
    try {
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(
                bytes.size() - offset,
                static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
            DWORD written = 0;
            if (!WriteFile(handle, bytes.data() + offset, chunk, &written, nullptr) ||
                written != chunk) {
                throw std::system_error(
                    static_cast<int>(GetLastError()),
                    std::system_category(),
                    "cannot write evidence file");
            }
            offset += written;
        }
        if (!FlushFileBuffers(handle)) {
            throw std::system_error(
                static_cast<int>(GetLastError()),
                std::system_category(),
                "cannot durably flush evidence file");
        }
        if (!CloseHandle(handle)) {
            handle = INVALID_HANDLE_VALUE;
            throw std::system_error(
                static_cast<int>(GetLastError()),
                std::system_category(),
                "cannot close evidence file");
        }
        handle = INVALID_HANDLE_VALUE;
    } catch (...) {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        throw;
    }
}

void PublishWithoutReplace(const fs::path& from, const fs::path& to) {
    // Both parents are checked from the volume down so a move between folders does not follow a newly placed link.
    RequireReparseFreeChain(from.parent_path());
    RequireReparseFreeChain(to.parent_path());
    SetLastError(ERROR_SUCCESS);
    if (GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES ||
        (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)) {
        throw std::system_error(
            static_cast<int>(ERROR_ALREADY_EXISTS),
            std::system_category(),
            "cannot publish over an existing file");
    }
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) {
        throw std::system_error(
            static_cast<int>(GetLastError()),
            std::system_category(),
            "cannot publish without replacing");
    }
}

namespace {

// A new file written in pieces. The file is created with the same flags as WriteBytesExclusive.
class HandleStream final : public ExclusiveStream {
public:
    explicit HandleStream(HANDLE handle) noexcept : handle_(handle) {}
    ~HandleStream() override {
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
    }
    HandleStream(const HandleStream&) = delete;
    HandleStream& operator=(const HandleStream&) = delete;

    // Both functions report every failure as a RecordStoreError (the promise of agent_records.hpp): a full disk, a failed flush.
    void Write(std::span<const unsigned char> bytes) override {
        Guarded([&] {
            if (handle_ == INVALID_HANDLE_VALUE) {
                throw RecordStoreError("capture record stream is already finished");
            }
            std::size_t offset = 0;
            while (offset < bytes.size()) {
                const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(
                    bytes.size() - offset,
                    static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
                DWORD written = 0;
                if (!WriteFile(handle_, bytes.data() + offset, chunk, &written, nullptr) ||
                    written != chunk) {
                    throw std::system_error(
                        static_cast<int>(GetLastError()),
                        std::system_category(),
                        "cannot write capture record stream");
                }
                offset += written;
            }
        });
    }

    void Finish() override {
        Guarded([&] {
            if (handle_ == INVALID_HANDLE_VALUE) {
                throw RecordStoreError("capture record stream is already finished");
            }
            if (!FlushFileBuffers(handle_)) {
                throw std::system_error(
                    static_cast<int>(GetLastError()),
                    std::system_category(),
                    "cannot durably flush capture record stream");
            }
            const HANDLE handle = handle_;
            handle_ = INVALID_HANDLE_VALUE;
            if (!CloseHandle(handle)) {
                throw std::system_error(
                    static_cast<int>(GetLastError()),
                    std::system_category(),
                    "cannot close capture record stream");
            }
        });
    }

private:
    HANDLE handle_;
};

} // namespace

std::unique_ptr<ExclusiveStream> OpenExclusiveFile(const fs::path& path, StreamSharing sharing) {
    std::error_code parent_error;
    if (!fs::is_directory(path.parent_path(), parent_error) || parent_error) {
        throw RecordStoreError("capture record parent folder was not prepared");
    }
    // Nothing is shared by default. read_only lets another process read the file while it is written and lets it do nothing else: the
    // modes that allow another writer, or a delete or a move, are never given here.
    const DWORD share_mode = sharing == StreamSharing::read_only ? FILE_SHARE_READ : 0;
    const HANDLE handle = CreateFileW(
        path.c_str(),
        GENERIC_WRITE,
        share_mode,
        nullptr,
        CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_OPEN_REPARSE_POINT,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        throw std::system_error(
            static_cast<int>(GetLastError()),
            std::system_category(),
            "cannot exclusively create capture record stream");
    }
    return std::make_unique<HandleStream>(handle);
}

} // namespace detail
} // namespace a0::phase0::record_store
