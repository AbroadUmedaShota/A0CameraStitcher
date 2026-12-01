// Contracts of the file tools shared by the offline stitcher and the still review writer (src/m2/review_io.hpp).
//
// Every file and folder is made inside a temporary folder of this test; no known folder is read or written. The two folder shapes the
// writer is given are both exercised: the development window's (a review folder under the pair's folder) and the camera agent's
// (operator-wpd\pairs\<run>\review\ and review-fallback\). Directory junctions are made without special rights; when one cannot be made
// the test fails (it is never skipped).

#include "review_io.hpp"
#include "still_review_folder_reserve.hpp"

#include "a0/m2/experimental/still_review.hpp"

#include <Windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace io = a0::m2::review_io;
namespace ex = a0::m2::experimental;

int failures = 0;
int checks = 0;

void Check(bool condition, std::string_view message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool Throws(const std::function<void()>& action) {
    try {
        action();
    } catch (...) {
        return true;
    }
    return false;
}

std::string ThrownText(const std::function<void()>& action) {
    try {
        action();
    } catch (const std::exception& error) {
        return error.what();
    }
    return {};
}

class TempSandbox final {
public:
    TempSandbox() {
        static std::atomic<unsigned long long> sequence{};
        parent_ = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root_ = parent_ / ("a0-review-io-" + std::to_string(timestamp) + "-" + std::to_string(++sequence));
        if (root_.parent_path() != parent_ || root_.filename().empty()) {
            throw std::runtime_error("test sandbox path escaped temporary parent");
        }
        fs::create_directory(root_);
    }
    ~TempSandbox() {
        const fs::path normalized = fs::absolute(root_).lexically_normal();
        if (normalized.parent_path() != parent_ || normalized.filename().empty()) return;
        std::error_code cleanup_error;
        fs::remove_all(normalized, cleanup_error);
    }
    TempSandbox(const TempSandbox&) = delete;
    TempSandbox& operator=(const TempSandbox&) = delete;
    [[nodiscard]] const fs::path& Root() const noexcept { return root_; }

private:
    fs::path parent_;
    fs::path root_;
};

#pragma pack(push, 1)
struct MountPointReparseBufferHeader final {
    DWORD reparse_tag;
    WORD reparse_data_length;
    WORD reserved;
    WORD substitute_name_offset;
    WORD substitute_name_length;
    WORD print_name_offset;
    WORD print_name_length;
};
#pragma pack(pop)

// A directory junction made without special rights (FSCTL_SET_REPARSE_POINT with a mount point tag). The target does not have to
// exist (a broken junction). A junction that cannot be made is an error of the test.
class ScopedDirectoryJunction final {
public:
    ScopedDirectoryJunction(const fs::path& link, const fs::path& target) : link_(link) {
        if (!CreateDirectoryW(link_.c_str(), nullptr)) {
            throw std::runtime_error("junction fixture directory could not be created");
        }
        const HANDLE handle = CreateFileW(link_.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            (void)RemoveDirectoryW(link_.c_str());
            throw std::runtime_error("junction fixture directory could not be opened");
        }
        const std::wstring print_name = fs::absolute(target).lexically_normal().native();
        const std::wstring substitute_name = L"\\??\\" + print_name;
        const std::size_t substitute_bytes = substitute_name.size() * sizeof(wchar_t);
        const std::size_t print_bytes = print_name.size() * sizeof(wchar_t);
        const std::size_t path_bytes = substitute_bytes + sizeof(wchar_t) + print_bytes + sizeof(wchar_t);
        const std::size_t reparse_data_length = 8U + path_bytes;
        std::vector<unsigned char> buffer(8U + reparse_data_length, 0U);
        auto* header = reinterpret_cast<MountPointReparseBufferHeader*>(buffer.data());
        header->reparse_tag = IO_REPARSE_TAG_MOUNT_POINT;
        header->reparse_data_length = static_cast<WORD>(reparse_data_length);
        header->substitute_name_length = static_cast<WORD>(substitute_bytes);
        header->print_name_offset = static_cast<WORD>(substitute_bytes + sizeof(wchar_t));
        header->print_name_length = static_cast<WORD>(print_bytes);
        auto* path_buffer = reinterpret_cast<wchar_t*>(buffer.data() + sizeof(MountPointReparseBufferHeader));
        CopyMemory(path_buffer, substitute_name.data(), substitute_bytes);
        auto* print_buffer = reinterpret_cast<wchar_t*>(buffer.data() + sizeof(MountPointReparseBufferHeader) +
            header->print_name_offset);
        CopyMemory(print_buffer, print_name.data(), print_bytes);
        DWORD bytes_returned = 0;
        const BOOL created = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(),
            static_cast<DWORD>(buffer.size()), nullptr, 0, &bytes_returned, nullptr);
        (void)CloseHandle(handle);
        if (!created) {
            const auto error = GetLastError();
            (void)RemoveDirectoryW(link_.c_str());
            throw std::runtime_error("junction fixture could not be established, win32=" + std::to_string(error));
        }
        active_ = true;
    }
    ~ScopedDirectoryJunction() {
        if (active_) (void)RemoveDirectoryW(link_.c_str());
    }
    ScopedDirectoryJunction(const ScopedDirectoryJunction&) = delete;
    ScopedDirectoryJunction& operator=(const ScopedDirectoryJunction&) = delete;

private:
    fs::path link_;
    bool active_{};
};

void WriteFileBytes(const fs::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out) throw std::runtime_error("test file could not be written");
}

std::vector<std::uint8_t> ReadFileBytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A SHA-256 stand-in: the tools must use the function they are given, never one of their own.
std::array<std::uint8_t, 32> FakeDigest(const std::vector<std::uint8_t>& bytes) {
    std::array<std::uint8_t, 32> digest{};
    digest[0] = static_cast<std::uint8_t>(bytes.size() & 0xFFU);
    digest[31] = 0xA5;
    return digest;
}
std::array<std::uint8_t, 32> OtherDigest(const std::vector<std::uint8_t>&) {
    std::array<std::uint8_t, 32> digest{};
    digest[31] = 0x5A;
    return digest;
}

// The folders of one shape: the review folder the writer is given, and the folder above it that a junction may replace.
struct ReviewShape {
    std::string name;
    fs::path above;   // the folder that holds the review folder
    fs::path review;  // the review folder itself (made before the writer runs)
};

std::vector<ReviewShape> Shapes(const fs::path& root) {
    const auto agent_run = root / L"agent" / L"operator-wpd" / L"pairs" / L"run-0001";
    return {
        {"window", root / L"window" / L"pair-0001", root / L"window" / L"pair-0001" / L"review"},
        {"agent review", agent_run, agent_run / L"review"},
        {"agent review-fallback", agent_run, agent_run / L"review-fallback"},
    };
}

// 1. The pin and reparse refusals of the present tests, in both shapes.
void PinsAndReparseInBothShapes() {
    TempSandbox sandbox;
    const auto shapes = Shapes(sandbox.Root());
    for (std::size_t index = 0; index < shapes.size(); ++index) {
        const auto& shape = shapes[index];
        fs::create_directories(shape.review);
        const auto file = shape.review / L"uncalibrated-review.jpg";
        WriteFileBytes(file, {1, 2, 3});
        // Plain folders: the pins hold and the file opens with reparse points refused.
        Check(!Throws([&] { io::V2PathPins pins; pins.Pin(file); pins.Pin(shape.review, true); }),
            shape.name + ": pins of plain folders hold");
        Check(!Throws([&] { io::LockedReadFile locked(file, false, true); (void)locked.ReadAll(); }),
            shape.name + ": an ordinary file opens with reparse points refused");
        // The review folder replaced by a junction: the pin of the folder and of a file below it are refused.
        const auto elsewhere = sandbox.Root() / (L"elsewhere-" + std::to_wstring(index));
        fs::create_directories(elsewhere);
        const auto redirected = shape.above / (shape.review.filename().native() + L"-junction");
        ScopedDirectoryJunction junction(redirected, elsewhere);
        Check(Throws([&] { io::V2PathPins pins; pins.Pin(redirected, true); }),
            shape.name + ": the pin refuses a review folder that is a junction");
        Check(Throws([&] { io::V2PathPins pins; pins.Pin(redirected / L"uncalibrated-review.jpg"); }),
            shape.name + ": the pin refuses a file below a junction");
        // A junction as the leaf is not an ordinary file for the reader or the flush.
        Check(Throws([&] { io::LockedReadFile locked(redirected, false, true); }),
            shape.name + ": the reader refuses a junction leaf");
        Check(Throws([&] { io::FlushGeneratedPartial(redirected, true); }),
            shape.name + ": the flush refuses a junction leaf");
    }
}

void ReservedCaptureDirectories() {
    namespace reserve = a0::m2::still_review_folder_reserve;
    TempSandbox sandbox;
    const auto run = sandbox.Root() / L"operator-wpd" / L"pairs" / L"run-1000-1";
    const auto review = run / L"review";
    const auto fallback = run / L"review-fallback";
    fs::create_directories(run);

    {
        io::V2PathPins pins;
        Check(Throws([&] { reserve::ValidateReviewDirectoryBeforeRead(review, pins); }),
            "capture reservation refuses a missing directory before reading originals");
        Check(Throws([&] { reserve::ReserveNewReviewDirectory(review, pins); }) && !fs::exists(review),
            "capture reservation does not create the missing directory");
        Check(Throws([&] { reserve::ReserveSessionParentDirectories(review, pins); }) &&
            Throws([&] { reserve::ReserveNewSessionDirectory(review, pins); }) && !fs::exists(review),
            "capture reservation refuses both session-only operations");
    }
    fs::create_directory(review);
    fs::create_directory(fallback);
    for (const auto& directory : {review, fallback}) {
        io::V2PathPins pins;
        reserve::ValidateReviewDirectoryBeforeRead(directory, pins);
        reserve::ReserveNewReviewDirectory(directory, pins);
        Check(fs::is_empty(directory), "pinning a reserved capture directory does not write it");
        const auto file = directory / L"already-present";
        const std::vector<std::uint8_t> bytes{17, 31};
        WriteFileBytes(file, bytes);
        Check(Throws([&] { reserve::ReserveNewReviewDirectory(directory, pins); }) && ReadFileBytes(file) == bytes,
            "capture reservation rechecks emptiness and preserves occupied contents");
    }
    const auto target = sandbox.Root() / L"empty-target";
    fs::create_directory(target);
    const auto link = run / L"redirected";
    {
        ScopedDirectoryJunction junction(link, target);
        io::V2PathPins pins;
        Check(Throws([&] { reserve::ValidateReviewDirectoryBeforeRead(link, pins); }) &&
            Throws([&] { reserve::ReserveNewReviewDirectory(link, pins); }) && fs::is_empty(target),
            "capture reservation leaves a directory junction and its target alone");
    }
    WriteFileBytes(link, {});
    {
        io::V2PathPins pins;
        Check(Throws([&] { reserve::ValidateReviewDirectoryBeforeRead(link, pins); }),
            "capture reservation refuses an ordinary empty file");
    }
}

// 2. A name that is already there (a file, or a broken junction) is refused, and what was there keeps its bytes.
void ExistingNamesAreRefused() {
    TempSandbox sandbox;
    for (const auto& shape : Shapes(sandbox.Root())) {
        fs::create_directories(shape.review);
        const auto existing = shape.review / L"uncalibrated-review.json.partial";
        const std::vector<std::uint8_t> before{9, 8, 7, 6};
        WriteFileBytes(existing, before);
        Check(Throws([&] { io::WriteBytesToNewFile(existing, {1, 2, 3}); }),
            shape.name + ": writing over an existing file is refused");
        Check(ReadFileBytes(existing) == before, shape.name + ": the existing file keeps its bytes");
        Check(Throws([&] { io::ComPtr<io::NewJpegStream> stream(new io::NewJpegStream(existing)); }),
            shape.name + ": a new JPEG stream over an existing file is refused");
        Check(ReadFileBytes(existing) == before, shape.name + ": the existing file keeps its bytes after the stream");
        const auto broken = shape.review / L"uncalibrated-review.jpg.partial";
        ScopedDirectoryJunction junction(broken, sandbox.Root() / L"no-such-target");
        Check(Throws([&] { io::WriteBytesToNewFile(broken, {1, 2, 3}); }),
            shape.name + ": writing where a broken junction is is refused");
        Check(Throws([&] { io::ComPtr<io::NewJpegStream> stream(new io::NewJpegStream(broken)); }),
            shape.name + ": a new JPEG stream where a broken junction is is refused");
        Check(!fs::exists(sandbox.Root() / L"no-such-target"), shape.name + ": nothing was written through the broken junction");
    }
}

// 3. The path limit of the writer (B-L1): 259 characters pass, 260 are refused, and the message carries no path.
void PathLengthLimit() {
    const std::wstring stem = L"C:\\";
    const fs::path longest_allowed(stem + std::wstring(259 - stem.size(), L'a'));
    const fs::path too_long(stem + std::wstring(260 - stem.size(), L'a'));
    Check(longest_allowed.native().size() == 259 && too_long.native().size() == 260, "path length fixture sizes");
    Check(!Throws([&] { io::RequireReviewPathLength(longest_allowed); }), "a 259-character path passes");
    const auto text = ThrownText([&] { io::RequireReviewPathLength(too_long); });
    Check(!text.empty(), "a 260-character path is refused");
    Check(text.find("aaaa") == std::string::npos && text.find("C:") == std::string::npos, "the refusal carries no path");
    Check(Throws([&] { io::RequireReviewPathLength(fs::path(stem + std::wstring(400, L'a'))); }), "a longer path is refused");
}

// 4. The tools hash with the function they are given.
void ShaIsTheCallers() {
    TempSandbox sandbox;
    const auto file = sandbox.Root() / L"bytes.bin";
    const std::vector<std::uint8_t> bytes{1, 2, 3, 4, 5};
    WriteFileBytes(file, bytes);
    io::LockedReadFile locked(file, false, true);
    io::JpegSnapshot snapshot;
    snapshot.compressed = bytes;
    snapshot.sha256 = FakeDigest(bytes);
    Check(!Throws([&] { io::ValidateSnapshotHash(snapshot, locked, "fixture", FakeDigest); }),
        "the reread hash is the given function's");
    Check(Throws([&] { io::ValidateSnapshotHash(snapshot, locked, "fixture", OtherDigest); }),
        "another function's hash is refused");
}

// 5. The removal of a composite without its report (its body moved into review_io.cpp unchanged).
void ReportlessRemoval() {
    TempSandbox sandbox;
    const auto folder = sandbox.Root() / L"review";
    Check(ex::RemoveReportlessReviewComposite(folder) == ex::ReportlessCompositeRemoval::no_composite, "no folder: no composite");
    fs::create_directories(folder);
    const auto jpeg = folder / L"uncalibrated-review.jpg";
    const auto report = folder / L"uncalibrated-review.json";
    WriteFileBytes(jpeg, {1});
    WriteFileBytes(report, {2});
    Check(ex::RemoveReportlessReviewComposite(folder) == ex::ReportlessCompositeRemoval::complete_kept && fs::exists(jpeg),
        "a complete pair is kept");
    fs::remove(report);
    Check(ex::RemoveReportlessReviewComposite(folder) == ex::ReportlessCompositeRemoval::removed && !fs::exists(jpeg),
        "a composite without its report is removed");
    const auto target = sandbox.Root() / L"target";
    fs::create_directories(target);
    WriteFileBytes(target / L"uncalibrated-review.jpg", {3});
    ScopedDirectoryJunction junction(sandbox.Root() / L"redirected", target);
    Check(ex::RemoveReportlessReviewComposite(sandbox.Root() / L"redirected") == ex::ReportlessCompositeRemoval::not_removed
        && fs::exists(target / L"uncalibrated-review.jpg"), "a junction is not followed");
}

} // namespace

int main() {
    try {
        PinsAndReparseInBothShapes();
        ReservedCaptureDirectories();
        ExistingNamesAreRefused();
        PathLengthLimit();
        ShaIsTheCallers();
        ReportlessRemoval();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: unexpected exception: " << error.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " of " << checks << " review_io checks failed\n";
        return 1;
    }
    std::cout << "review_io contracts: " << checks << " checks passed\n";
    return 0;
}
