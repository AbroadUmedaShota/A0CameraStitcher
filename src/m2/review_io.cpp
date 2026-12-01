#include "review_io.hpp"

#include "a0/m2/experimental/still_review.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace a0::m2::review_io {

using render::PixelCount;

std::atomic<TestHook> before_partial_flush_hook{};

void InvokeTestHook(const std::atomic<TestHook>& hook) {
    if (const auto callback = hook.load(std::memory_order_acquire); callback != nullptr) {
        callback();
    }
}

ComApartment::ComApartment() {
    const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(result)) {
        uninitialize_ = true;
    } else if (result != RPC_E_CHANGED_MODE) {
        throw std::runtime_error("COM initialization failed");
    }
}

ComApartment::~ComApartment() {
    if (uninitialize_) {
        CoUninitialize();
    }
}

bool SameFileIdentity(const BY_HANDLE_FILE_INFORMATION& a, const BY_HANDLE_FILE_INFORMATION& b) {
    return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber
        && a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
}

LockedReadFile::LockedReadFile(const std::filesystem::path& path, const bool allow_rename,
    const bool reject_reparse) {
    handle_ = CreateFileW(
        path.c_str(),
        GENERIC_READ | (allow_rename ? DELETE : 0),
        FILE_SHARE_READ | (allow_rename ? FILE_SHARE_DELETE : 0),
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN
            | (reject_reparse ? FILE_FLAG_OPEN_REPARSE_POINT : 0),
        nullptr);
    if (handle_ == INVALID_HANDLE_VALUE) {
        throw std::invalid_argument("JPEG source cannot be locked for immutable read");
    }
    if (reject_reparse) {
        BY_HANDLE_FILE_INFORMATION information{};
        if (!GetFileInformationByHandle(handle_, &information)
            || (information.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
            throw std::invalid_argument("v2 source handle is not an ordinary immutable file");
        }
    }
}

LockedReadFile::~LockedReadFile() {
    if (handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(handle_);
    }
}

std::uint64_t LockedReadFile::Size() const {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle_, &size) || size.QuadPart < 0) {
        throw std::runtime_error("locked JPEG size inspection failed");
    }
    return static_cast<std::uint64_t>(size.QuadPart);
}

bool LockedReadFile::SameFileAs(const LockedReadFile& other) const {
    BY_HANDLE_FILE_INFORMATION a{}, b{};
    if (!GetFileInformationByHandle(handle_, &a) || !GetFileInformationByHandle(other.handle_, &b))
        throw std::runtime_error("v2 immutable source identity inspection failed");
    return SameFileIdentity(a, b);
}

void LockedReadFile::ValidateIdentity(const EncodedJpegIdentity& expected) const {
    BY_HANDLE_FILE_INFORMATION actual{};
    if (!GetFileInformationByHandle(handle_, &actual) || !SameFileIdentity(actual, expected.file))
        throw std::invalid_argument("v2 generated candidate file identity changed after encoding");
}

std::vector<std::uint8_t> LockedReadFile::ReadAll(
    const std::uint64_t maximum) const {
    const auto size = Size();
    if (size == 0 || size > maximum) {
        throw std::invalid_argument(maximum == kMaximumCompressedJpegBytes
            ? "compressed JPEG byte size is empty or exceeds the 64 MiB limit"
            : "locked profile byte size is empty or exceeds the 256 KiB limit");
    }
    LARGE_INTEGER beginning{};
    if (!SetFilePointerEx(handle_, beginning, nullptr, FILE_BEGIN)) {
        throw std::runtime_error("locked JPEG seek failed before snapshot read");
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto remaining = bytes.size() - offset;
        const auto request = static_cast<DWORD>(std::min<std::size_t>(remaining, 1024U * 1024U));
        DWORD read = 0;
        if (!ReadFile(handle_, bytes.data() + offset, request, &read, nullptr) || read == 0) {
            throw std::runtime_error("locked JPEG read failed before the declared size");
        }
        offset += read;
    }
    if (Size() != size) {
        throw std::runtime_error("locked JPEG size changed during snapshot read");
    }
    return bytes;
}

void LockedReadFile::RenameToWithoutReplace(const std::filesystem::path& destination) const {
    const auto absolute_destination = std::filesystem::absolute(destination).lexically_normal();
    const auto file_name = absolute_destination.native();
    const auto file_name_bytes = file_name.size() * sizeof(wchar_t);
    if (file_name_bytes > std::numeric_limits<DWORD>::max()) {
        throw std::invalid_argument("atomic JPEG publish destination is too long");
    }
    std::vector<std::uint8_t> buffer(
        sizeof(FILE_RENAME_INFO) + file_name_bytes);
    auto* rename = reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    rename->ReplaceIfExists = FALSE;
    rename->RootDirectory = nullptr;
    rename->FileNameLength = static_cast<DWORD>(file_name_bytes);
    std::memcpy(rename->FileName, file_name.c_str(), file_name_bytes + sizeof(wchar_t));
    const bool renamed = SetFileInformationByHandle(
        handle_, FileRenameInfo, rename, static_cast<DWORD>(buffer.size())) != FALSE;
    const DWORD rename_error = renamed ? ERROR_SUCCESS : GetLastError();
    if (!renamed) {
        throw std::runtime_error(
            "atomic JPEG publish failed without replacing an existing output (Win32 "
            + std::to_string(rename_error) + ")");
    }
}

[[noreturn]] void ThrowHresult(const std::string& operation, const HRESULT result) {
    throw std::runtime_error(operation + " failed (HRESULT " + std::to_string(result) + ")");
}

void CheckHresult(const HRESULT result, const std::string& operation) {
    if (FAILED(result)) {
        ThrowHresult(operation, result);
    }
}

ComPtr<IWICImagingFactory> CreateFactory() {
    IWICImagingFactory* raw = nullptr;
    CheckHresult(
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&raw)),
        "WIC factory creation");
    return ComPtr<IWICImagingFactory>(raw);
}

// Opens the single frame of a JPEG byte stream after confirming SOI/EOI
// markers, a recognized JPEG container, and exactly one frame. Shared by the
// full pixel decode (DecodeJpegSnapshot) and the dimension-only validation
// (ValidateJpegDimensions) below, since both need the same frame handle up to
// this point and diverge only on whether pixel data is ever decoded.
ComPtr<IWICBitmapFrameDecode> OpenJpegFrame(
    IWICImagingFactory* factory,
    const std::vector<std::uint8_t>& bytes,
    const std::string& description,
    const bool require_terminal_eoi) {
    const std::array<std::uint8_t, 2> eoi{0xff, 0xd9};
    const auto eoi_position = bytes.size() >= 4
        ? std::find_end(bytes.begin() + 2, bytes.end(), eoi.begin(), eoi.end())
        : bytes.end();
    if (bytes.size() < 4 || bytes[0] != 0xff || bytes[1] != 0xd8
        || eoi_position == bytes.end()
        || (require_terminal_eoi && eoi_position + 2 != bytes.end())) {
        throw std::invalid_argument(description + " is not a complete JPEG byte stream");
    }

    IWICStream* stream_raw = nullptr;
    CheckHresult(factory->CreateStream(&stream_raw), description + " memory stream creation");
    ComPtr<IWICStream> stream(stream_raw);
    CheckHresult(stream->InitializeFromMemory(
        const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size())),
        description + " memory stream initialization");

    IWICBitmapDecoder* decoder_raw = nullptr;
    CheckHresult(factory->CreateDecoderFromStream(
        stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder_raw),
        description + " decoder creation");
    ComPtr<IWICBitmapDecoder> decoder(decoder_raw);
    GUID container{};
    CheckHresult(decoder->GetContainerFormat(&container), description + " container inspection");
    if (container != GUID_ContainerFormatJpeg) {
        throw std::invalid_argument(description + " must be a JPEG container");
    }
    UINT frame_count = 0;
    CheckHresult(decoder->GetFrameCount(&frame_count), description + " frame count");
    if (frame_count != 1) {
        throw std::invalid_argument(description + " must contain exactly one frame");
    }

    IWICBitmapFrameDecode* frame_raw = nullptr;
    CheckHresult(decoder->GetFrame(0, &frame_raw), description + " frame decode");
    return ComPtr<IWICBitmapFrameDecode>(frame_raw);
}

Image DecodeJpegSnapshot(
    IWICImagingFactory* factory,
    const std::vector<std::uint8_t>& bytes,
    const std::string& description,
    const bool require_terminal_eoi) {
    const auto frame = OpenJpegFrame(factory, bytes, description, require_terminal_eoi);
    UINT width = 0;
    UINT height = 0;
    CheckHresult(frame->GetSize(&width, &height), description + " dimensions");
    const auto pixels = PixelCount(width, height);

    IWICFormatConverter* converter_raw = nullptr;
    CheckHresult(factory->CreateFormatConverter(&converter_raw), description + " pixel converter creation");
    ComPtr<IWICFormatConverter> converter(converter_raw);
    CheckHresult(converter->Initialize(
        frame.get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0.0,
        WICBitmapPaletteTypeCustom), description + " pixel conversion");
    Image image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(pixels * 3))};
    CheckHresult(converter->CopyPixels(
        nullptr, width * 3U, static_cast<UINT>(image.bgr.size()), image.bgr.data()),
        description + " complete pixel read");
    return image;
}

// GitHub Issue #99: confirms `bytes` is a syntactically complete, single-frame
// JPEG (SOI/EOI markers present, recognized container, one decodable frame
// header) and returns its declared dimensions, without ever decoding pixel
// data. Callers that only need the declared width/height -- not the decoded
// pixels -- use this instead of DecodeJpegSnapshot to skip the WIC format
// conversion and full-resolution CopyPixels, both of which are wasted work
// when the result is discarded immediately.
//
// What this does NOT check, relative to a full decode: entropy-coded scan
// data (the compressed pixel payload) is never decoded, so a JPEG whose frame
// header parses fine but whose Huffman-coded MCU data is corrupted will pass
// this check even though DecodeJpegSnapshot would fail on it during
// CopyPixels. Callers that need that stronger guarantee must keep using
// DecodeJpegSnapshot/ReadJpegSnapshot.
JpegDimensions ValidateJpegDimensions(
    IWICImagingFactory* factory,
    const std::vector<std::uint8_t>& bytes,
    const std::string& description,
    const bool require_terminal_eoi) {
    const auto frame = OpenJpegFrame(factory, bytes, description, require_terminal_eoi);
    UINT width = 0;
    UINT height = 0;
    CheckHresult(frame->GetSize(&width, &height), description + " dimensions");
    (void)PixelCount(width, height);
    return {width, height};
}

JpegSnapshot ReadJpegSnapshot(
    IWICImagingFactory* factory,
    const LockedReadFile& locked_file,
    const std::string& description,
    const bool require_terminal_eoi,
    const Sha256Function sha256) {
    JpegSnapshot snapshot;
    snapshot.compressed = locked_file.ReadAll();
    snapshot.sha256 = sha256(snapshot.compressed);
    snapshot.image = DecodeJpegSnapshot(
        factory, snapshot.compressed, description, require_terminal_eoi);
    return snapshot;
}

// GitHub Issue #99: lightweight sibling of ReadJpegSnapshot for callers that
// need the compressed bytes, their SHA-256, and (optionally) confirmation of
// the declared JPEG dimensions, but never touch decoded pixel data. The
// returned snapshot's `.image` field is left default-constructed (empty) --
// callers of this function must not read it. See ValidateJpegDimensions for
// exactly what validation is and is not performed.
JpegSnapshot ReadJpegSnapshotStructureOnly(
    IWICImagingFactory* factory,
    const LockedReadFile& locked_file,
    const std::string& description,
    const bool require_terminal_eoi,
    const Sha256Function sha256,
    JpegDimensions* out_dimensions) {
    JpegSnapshot snapshot;
    snapshot.compressed = locked_file.ReadAll();
    snapshot.sha256 = sha256(snapshot.compressed);
    const auto dimensions = ValidateJpegDimensions(
        factory, snapshot.compressed, description, require_terminal_eoi);
    if (out_dimensions != nullptr) {
        *out_dimensions = dimensions;
    }
    return snapshot;
}

// GitHub Issue #102 (item 1, deliberately left unchanged): this re-reads and
// re-hashes the file the caller already read via ReadJpegSnapshot /
// ReadJpegSnapshotStructureOnly, even though the LockedReadFile handle in use
// for the whole operation excludes concurrent writers (see the FILE_SHARE_READ
// comments at each call site) and ReadAll() already re-checks the file size
// did not change during its own read. This looks redundant, but it is kept as
// an explicit, independent proof that the exact bytes snapshotted earlier are
// still the exact bytes on disk immediately before they are trusted (hashed
// into the manifest, or renamed into place) -- a second, cheap check against
// any future change to LockedReadFile/ReadAll that might weaken that
// guarantee. Not changed by the #99/#102 performance work in this file: the
// evidence needed to prove it is safe to remove was not conclusive enough to
// risk it in a safety-critical (safety:S1) path.
void ValidateSnapshotHash(
    const JpegSnapshot& snapshot,
    const LockedReadFile& locked_file,
    const std::string& description,
    const Sha256Function sha256) {
    const auto reread = locked_file.ReadAll();
    if (sha256(reread) != snapshot.sha256 || reread != snapshot.compressed) {
        throw std::runtime_error(description + " SHA-256 or bytes changed on locked reread");
    }
}

void WriteBytesToNewFile(
    const std::filesystem::path& path,
    const std::vector<std::uint8_t>& bytes) {
    HANDLE handle = CreateFileW(
        path.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("explicit export partial creation failed");
    }
    try {
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            const auto remaining = bytes.size() - offset;
            const auto request = static_cast<DWORD>(std::min<std::size_t>(remaining, 1024U * 1024U));
            DWORD written = 0;
            if (!WriteFile(handle, bytes.data() + offset, request, &written, nullptr) || written == 0) {
                throw std::runtime_error("explicit export partial write failed");
            }
            offset += written;
        }
        if (!FlushFileBuffers(handle)) {
            throw std::runtime_error("explicit export partial flush failed");
        }
    } catch (...) {
        CloseHandle(handle);
        throw;
    }
    if (!CloseHandle(handle)) {
        throw std::runtime_error("explicit export partial close failed");
    }
}

std::string ToLowerHex(const std::array<std::uint8_t, 32>& digest) {
    static constexpr std::string_view digits = "0123456789abcdef";
    std::string hex;
    hex.reserve(digest.size() * 2U);
    for (const auto byte : digest) {
        hex.push_back(digits[(byte >> 4U) & 0x0FU]);
        hex.push_back(digits[byte & 0x0FU]);
    }
    return hex;
}

void ValidateCanonicalPath(const std::filesystem::path& path, const char* alias) {
    if (path.filename() != L"original.jpg") {
        throw std::invalid_argument(std::string(alias) + " input must be a canonical original.jpg");
    }
    if (!std::filesystem::is_regular_file(path)) {
        throw std::invalid_argument(std::string(alias) + " canonical original does not exist");
    }
}

NewJpegStream::NewJpegStream(const std::filesystem::path& path) {
    handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle_ == INVALID_HANDLE_VALUE)
        throw std::runtime_error("v2 JPEG partial exclusive creation failed");
}
NewJpegStream::~NewJpegStream() { if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_); }
HRESULT STDMETHODCALLTYPE NewJpegStream::QueryInterface(REFIID id, void** result) {
    if (!result) return E_POINTER;
    *result = nullptr;
    if (id == IID_IUnknown || id == IID_ISequentialStream || id == IID_IStream) {
        *result = static_cast<IStream*>(this); AddRef(); return S_OK;
    }
    return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE NewJpegStream::AddRef() { return ++references_; }
ULONG STDMETHODCALLTYPE NewJpegStream::Release() {
    const auto count = --references_; if (!count) delete this; return count;
}
HRESULT STDMETHODCALLTYPE NewJpegStream::Read(void* buffer, ULONG count, ULONG* read) {
    DWORD actual{};
    if (!ReadFile(handle_, buffer, count, &actual, nullptr)) return STG_E_READFAULT;
    if (read) *read = actual;
    return actual == count ? S_OK : S_FALSE;
}
HRESULT STDMETHODCALLTYPE NewJpegStream::Write(const void* buffer, ULONG count, ULONG* written) {
    LARGE_INTEGER zero{}, position{};
    if (written) *written = 0;
    if (!SetFilePointerEx(handle_, zero, &position, FILE_CURRENT)
        || position.QuadPart < 0
        || static_cast<std::uint64_t>(position.QuadPart) + count > kMaximumCompressedJpegBytes)
        return STG_E_MEDIUMFULL;
    DWORD actual{};
    if (!WriteFile(handle_, buffer, count, &actual, nullptr)) return STG_E_WRITEFAULT;
    if (written) *written = actual;
    return actual == count ? S_OK : STG_E_WRITEFAULT;
}
HRESULT STDMETHODCALLTYPE NewJpegStream::Seek(LARGE_INTEGER distance, DWORD origin, ULARGE_INTEGER* result) {
    if (origin > STREAM_SEEK_END) return STG_E_INVALIDFUNCTION;
    LARGE_INTEGER position{};
    if (!SetFilePointerEx(handle_, distance, &position, origin)) return STG_E_SEEKERROR;
    if (result) result->QuadPart = static_cast<ULONGLONG>(position.QuadPart);
    return S_OK;
}
HRESULT STDMETHODCALLTYPE NewJpegStream::SetSize(ULARGE_INTEGER size) {
    if (size.QuadPart > kMaximumCompressedJpegBytes) return STG_E_MEDIUMFULL;
    LARGE_INTEGER zero{}, previous{}, end{};
    end.QuadPart = static_cast<LONGLONG>(size.QuadPart);
    if (!SetFilePointerEx(handle_, zero, &previous, FILE_CURRENT)
        || !SetFilePointerEx(handle_, end, nullptr, FILE_BEGIN)
        || !SetEndOfFile(handle_)
        || !SetFilePointerEx(handle_, previous, nullptr, FILE_BEGIN)) return STG_E_WRITEFAULT;
    return S_OK;
}
HRESULT STDMETHODCALLTYPE NewJpegStream::CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) { return E_NOTIMPL; }
HRESULT STDMETHODCALLTYPE NewJpegStream::Commit(DWORD) { return S_OK; } // shared durable flush follows
HRESULT STDMETHODCALLTYPE NewJpegStream::Revert() { return E_NOTIMPL; }
HRESULT STDMETHODCALLTYPE NewJpegStream::LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) { return STG_E_INVALIDFUNCTION; }
HRESULT STDMETHODCALLTYPE NewJpegStream::UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) { return STG_E_INVALIDFUNCTION; }
HRESULT STDMETHODCALLTYPE NewJpegStream::Stat(STATSTG* result, DWORD) {
    if (!result) return E_POINTER;
    *result = {}; LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle_, &size) || size.QuadPart < 0) return STG_E_READFAULT;
    result->type = STGTY_STREAM; result->cbSize.QuadPart = static_cast<ULONGLONG>(size.QuadPart);
    result->grfMode = STGM_READWRITE; return S_OK;
}
HRESULT STDMETHODCALLTYPE NewJpegStream::Clone(IStream**) { return E_NOTIMPL; }
std::vector<std::uint8_t> NewJpegStream::Snapshot() {
    STATSTG information{}; CheckHresult(Stat(&information, STATFLAG_NONAME), "v2 partial size");
    if (!information.cbSize.QuadPart || information.cbSize.QuadPart > kMaximumCompressedJpegBytes)
        throw std::runtime_error("v2 generated JPEG exceeds its byte bound");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(information.cbSize.QuadPart));
    LARGE_INTEGER start{}; CheckHresult(Seek(start, STREAM_SEEK_SET, nullptr), "v2 partial rewind");
    ULONG read{}; CheckHresult(Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read), "v2 partial snapshot");
    if (read != bytes.size()) throw std::runtime_error("v2 partial snapshot was short");
    return bytes;
}
void NewJpegStream::ReplaceOwnedBytes(const std::vector<std::uint8_t>& bytes) {
    LARGE_INTEGER start{}; CheckHresult(Seek(start, STREAM_SEEK_SET, nullptr), "v2 metadata rewind");
    ULONG written{}; CheckHresult(Write(bytes.data(), static_cast<ULONG>(bytes.size()), &written), "v2 metadata write");
    if (written != bytes.size()) throw std::runtime_error("v2 metadata write was short");
    ULARGE_INTEGER size{}; size.QuadPart = bytes.size();
    CheckHresult(SetSize(size), "v2 metadata final length");
}
EncodedJpegIdentity NewJpegStream::Identity(const std::vector<std::uint8_t>& verified, const Sha256Function sha256) const {
    EncodedJpegIdentity identity;
    if (!GetFileInformationByHandle(handle_, &identity.file))
        throw std::runtime_error("v2 encoded candidate identity inspection failed");
    identity.sha256 = sha256(verified); identity.size = verified.size();
    return identity;
}

void FlushGeneratedPartial(const std::filesystem::path& partial, const bool reject_reparse,
    const EncodedJpegIdentity* expected) {
    HANDLE handle = CreateFileW(
        partial.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | (reject_reparse ? FILE_FLAG_OPEN_REPARSE_POINT : 0),
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("generated JPEG partial flush open failed");
    }
    if (reject_reparse) {
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle, &info)
            || (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) {
            CloseHandle(handle);
            throw std::invalid_argument("v2 generated JPEG partial is redirected or nonregular");
        }
        if (expected && !SameFileIdentity(info, expected->file)) {
            CloseHandle(handle);
            throw std::invalid_argument("v2 generated JPEG partial identity changed before flush");
        }
    }
    const bool flushed = FlushFileBuffers(handle) != FALSE;
    const bool closed = CloseHandle(handle) != FALSE;
    if (!flushed || !closed) {
        throw std::runtime_error("generated JPEG partial flush failed");
    }
}

std::filesystem::path NormalizedAbsolute(const std::filesystem::path& path) {
    return std::filesystem::absolute(path).lexically_normal();
}

V2PathPins::~V2PathPins() { for (const auto handle : handles_) CloseHandle(handle); }
void V2PathPins::Pin(const std::filesystem::path& path, const bool leaf_is_directory, MissingPath missing) {
    const auto text = path.native();
    if (text.size() < 3 || text[1] != L':' || (text[2] != L'\\' && text[2] != L'/')
        || !((text[0] >= L'A' && text[0] <= L'Z') || (text[0] >= L'a' && text[0] <= L'z'))
        || text.find(L':', 2) != std::wstring::npos
        || GetDriveTypeW(path.root_path().make_preferred().c_str()) != DRIVE_FIXED)
        throw std::invalid_argument("v2 paths require an ordinary local absolute fixed-drive path");
    for (const auto& component : path.relative_path()) {
        auto name = component.native();
        if (name.empty() || name == L"." || name == L".." || name.back() == L'.' || name.back() == L' '
            || name.find_first_of(L"<>\"|?*:") != std::wstring::npos
            || std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < 32; }))
            throw std::invalid_argument("v2 path component is ambiguous or redirected");
        const auto dot = name.find(L'.');
        name.resize(dot == std::wstring::npos ? name.size() : dot);
        for (auto& c : name) if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
        if (name == L"CON" || name == L"PRN" || name == L"AUX" || name == L"NUL"
            || name == L"CONIN$" || name == L"CONOUT$" || name == L"CLOCK$"
            || (name.size() == 4 && (name.starts_with(L"COM") || name.starts_with(L"LPT"))
                && ((name[3] >= L'1' && name[3] <= L'9')
                    || name[3] == L'\u00B9' || name[3] == L'\u00B2' || name[3] == L'\u00B3')))
            throw std::invalid_argument("v2 path contains a device component");
    }
    const auto leaf_attributes = GetFileAttributesW(path.c_str());
    if (leaf_attributes != INVALID_FILE_ATTRIBUTES && (leaf_attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::invalid_argument("v2 path is redirected");
    auto directory = leaf_is_directory ? path : path.parent_path();
    std::vector<std::filesystem::path> ancestors;
    while (!directory.empty()) {
        ancestors.push_back(directory);
        const auto parent = directory.parent_path();
        if (directory == parent) break;
        directory = parent;
    }
    for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
        HANDLE handle = CreateFileW(it->c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr,
            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            const auto error = GetLastError();
            if (missing == MissingPath::Allow && (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)) continue;
            throw std::invalid_argument("v2 path ancestor cannot be pinned");
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle, &info)
            || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            CloseHandle(handle);
            throw std::invalid_argument("v2 path ancestor is not an ordinary directory");
        }
        handles_.push_back(handle);
    }
}

void RequireReviewPathLength(const std::filesystem::path& path) {
    if (path.native().size() >= kReviewPathLengthLimit) {
        throw std::invalid_argument("review path reaches the Windows path length limit");
    }
}

} // namespace a0::m2::review_io

namespace a0::m2::experimental {

// A composite JPEG without its report looks like a finished one. After a failure this removes that one file, and nothing else:
// only `uncalibrated-review.jpg` in `review_directory`, only when the folder is a plain directory and the file a plain file (a
// symbolic link or junction is never followed), and only when `uncalibrated-review.json` is absent. The originals are not in this
// folder and are never touched; a `.partial` file is left as it is. A complete pair (JPEG and report) is kept.
ReportlessCompositeRemoval RemoveReportlessReviewComposite(const std::filesystem::path& review_directory){
    namespace fs=std::filesystem;
    std::error_code ec;
    // Absent is not an error; any other error means the state is unknown, and then nothing is removed.
    const auto missing=[](const fs::file_status& status,const std::error_code& error){return status.type()==fs::file_type::not_found || error==std::errc::no_such_file_or_directory;};
    const auto folder=fs::symlink_status(review_directory,ec);
    if(missing(folder,ec))return ReportlessCompositeRemoval::no_composite;
    if(ec || !fs::is_directory(folder))return ReportlessCompositeRemoval::not_removed;   // a link, a junction or a file: not followed, not touched
    const auto jpeg_path=review_directory/L"uncalibrated-review.jpg",report_path=review_directory/L"uncalibrated-review.json";
    ec.clear();
    const auto jpeg=fs::symlink_status(jpeg_path,ec);
    if(missing(jpeg,ec))return ReportlessCompositeRemoval::no_composite;
    if(ec)return ReportlessCompositeRemoval::not_removed;
    const auto report=fs::symlink_status(report_path,ec);
    if(!missing(report,ec))return ec?ReportlessCompositeRemoval::not_removed:ReportlessCompositeRemoval::complete_kept;
    if(!fs::is_regular_file(jpeg))return ReportlessCompositeRemoval::not_removed;
    ec.clear();
    return fs::remove(jpeg_path,ec) && !ec?ReportlessCompositeRemoval::removed:ReportlessCompositeRemoval::not_removed;
}

} // namespace a0::m2::experimental
