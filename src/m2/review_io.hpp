#pragma once
// Private to src/m2 (not under include/): the immutable-file and WIC tools that the offline stitcher's publish path and the still
// review writer both use. They were private to offline_stitcher.cpp; their bodies are unchanged. SHA-256 is taken from the caller
// (Sha256Function): this library neither loads nor names a cryptography provider. It creates no folder: a caller that writes here
// writes into a folder that already exists.

#include "a0/m2/offline_stitcher.hpp"
#include "a0/m2/render.hpp"

#include <Windows.h>
#include <wincodec.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace a0::m2::review_io {

using TestHook = void (*)();
// Called before a generated partial is flushed, by the offline stitcher's publish path and by the review writer. Empty in a product
// run; the setter (SetBeforePartialFlushTestHook) stays in offline_stitcher.cpp.
extern std::atomic<TestHook> before_partial_flush_hook;

void InvokeTestHook(const std::atomic<TestHook>& hook);

// The caller's SHA-256 of a byte string.
using Sha256Function = std::array<std::uint8_t, 32> (*)(const std::vector<std::uint8_t>&);

template <typename T>
struct ComReleaser {
    void operator()(T* value) const noexcept {
        if (value != nullptr) {
            value->Release();
        }
    }
};

template <typename T>
using ComPtr = std::unique_ptr<T, ComReleaser<T>>;

class ComApartment final {
public:
    ComApartment();
    ~ComApartment();

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

private:
    bool uninitialize_{};
};

using Image = render::BgrImage;

struct JpegSnapshot {
    std::vector<std::uint8_t> compressed;
    std::array<std::uint8_t, 32> sha256{};
    Image image;
};

// Declared pixel dimensions of a JPEG frame, without any decoded pixel data.
struct JpegDimensions {
    std::uint32_t width{};
    std::uint32_t height{};
};

struct EncodedJpegIdentity {
    BY_HANDLE_FILE_INFORMATION file{};
    std::array<std::uint8_t, 32> sha256{};
    std::uint64_t size{};
};

bool SameFileIdentity(const BY_HANDLE_FILE_INFORMATION& a, const BY_HANDLE_FILE_INFORMATION& b);

class LockedReadFile final {
public:
    explicit LockedReadFile(const std::filesystem::path& path, bool allow_rename = false, bool reject_reparse = false);
    ~LockedReadFile();

    LockedReadFile(const LockedReadFile&) = delete;
    LockedReadFile& operator=(const LockedReadFile&) = delete;

    [[nodiscard]] std::uint64_t Size() const;
    bool SameFileAs(const LockedReadFile& other) const;
    void ValidateIdentity(const EncodedJpegIdentity& expected) const;
    [[nodiscard]] std::vector<std::uint8_t> ReadAll(std::uint64_t maximum = kMaximumCompressedJpegBytes) const;
    void RenameToWithoutReplace(const std::filesystem::path& destination) const;

private:
    HANDLE handle_{INVALID_HANDLE_VALUE};
};

[[noreturn]] void ThrowHresult(const std::string& operation, HRESULT result);
void CheckHresult(HRESULT result, const std::string& operation);
ComPtr<IWICImagingFactory> CreateFactory();

ComPtr<IWICBitmapFrameDecode> OpenJpegFrame(
    IWICImagingFactory* factory,
    const std::vector<std::uint8_t>& bytes,
    const std::string& description,
    bool require_terminal_eoi);
Image DecodeJpegSnapshot(
    IWICImagingFactory* factory,
    const std::vector<std::uint8_t>& bytes,
    const std::string& description,
    bool require_terminal_eoi);
JpegDimensions ValidateJpegDimensions(
    IWICImagingFactory* factory,
    const std::vector<std::uint8_t>& bytes,
    const std::string& description,
    bool require_terminal_eoi);
JpegSnapshot ReadJpegSnapshot(
    IWICImagingFactory* factory,
    const LockedReadFile& locked_file,
    const std::string& description,
    bool require_terminal_eoi,
    Sha256Function sha256);
JpegSnapshot ReadJpegSnapshotStructureOnly(
    IWICImagingFactory* factory,
    const LockedReadFile& locked_file,
    const std::string& description,
    bool require_terminal_eoi,
    Sha256Function sha256,
    JpegDimensions* out_dimensions = nullptr);
void ValidateSnapshotHash(
    const JpegSnapshot& snapshot,
    const LockedReadFile& locked_file,
    const std::string& description,
    Sha256Function sha256);
void WriteBytesToNewFile(
    const std::filesystem::path& path,
    const std::vector<std::uint8_t>& bytes);
std::string ToLowerHex(const std::array<std::uint8_t, 32>& digest);
void ValidateCanonicalPath(const std::filesystem::path& path, const char* alias);

// A v2 encoder owns a CREATE_NEW handle throughout encoding and metadata
// stamping. It cannot replace a pre-existing candidate or patch a substituted
// path; WIC writes and the JFIF correction address this exact same object.
class NewJpegStream final : public IStream {
public:
    explicit NewJpegStream(const std::filesystem::path& path);
    ~NewJpegStream();
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE Read(void* buffer, ULONG count, ULONG* read) override;
    HRESULT STDMETHODCALLTYPE Write(const void* buffer, ULONG count, ULONG* written) override;
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER distance, DWORD origin, ULARGE_INTEGER* result) override;
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER size) override;
    HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override;
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override;
    HRESULT STDMETHODCALLTYPE Revert() override;
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override;
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override;
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* result, DWORD) override;
    HRESULT STDMETHODCALLTYPE Clone(IStream**) override;
    std::vector<std::uint8_t> Snapshot();
    void ReplaceOwnedBytes(const std::vector<std::uint8_t>& bytes);
    EncodedJpegIdentity Identity(const std::vector<std::uint8_t>& verified, Sha256Function sha256) const;
private:
    std::atomic<ULONG> references_{1};
    HANDLE handle_{INVALID_HANDLE_VALUE};
};

void FlushGeneratedPartial(const std::filesystem::path& partial, bool reject_reparse = false,
    const EncodedJpegIdentity* expected = nullptr);

std::filesystem::path NormalizedAbsolute(const std::filesystem::path& path);

// V2 paths are local absolute ordinary paths. Pin every existing ancestor
// without write/delete sharing so path inspection cannot be invalidated by a
// junction/rename while profile, inputs and the commit pipeline are active.
class V2PathPins final {
public:
    enum class MissingPath { Allow, Reject };

    ~V2PathPins();
    void Pin(const std::filesystem::path& path, bool leaf_is_directory = false,
        MissingPath missing = MissingPath::Allow);
private:
    std::vector<HANDLE> handles_;
};

// The review writer's paths stay below the Windows path limit: a path of 260 characters or more is refused before anything is
// created, opened or moved (the message carries no path). 259 characters pass.
inline constexpr std::size_t kReviewPathLengthLimit = 260;
void RequireReviewPathLength(const std::filesystem::path& path);

} // namespace a0::m2::review_io
