// Contracts of the capture record store (src/phase0/record_store).
//
// This program links the store, the path-taking functions and the test answers for the root check. It does not link
// a0_phase0_core and it does not link the real known-folder answers, so a record root is made inside a temporary folder and no
// file outside that folder is touched. Directory junctions are made without special rights; when one cannot be made the test
// fails (it is never skipped).

#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/record_store/agent_settings.hpp"
#include "a0/phase0/record_store/caller_paths.hpp"
#include "a0/phase0/sha256_hex.hpp"
#include "a0/phase0/transport_error.hpp"
#include "record_root_test_seam.hpp"

#include "detail/path_ops.hpp"

#include <Windows.h>
#include <cwctype>
#include <cstdint>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace a0::phase0::record_store;
namespace seam = a0::phase0::record_store::test_seam;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

Clock::time_point CaptureDeadline() { return Clock::now() + std::chrono::minutes(5); }

int failures = 0;
int checks = 0;

void Check(bool condition, std::string_view message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

// True when `action` throws any exception.
bool Throws(const std::function<void()>& action) {
    try {
        action();
    } catch (...) {
        return true;
    }
    return false;
}

template <typename Exception>
bool ThrowsAs(const std::function<void()>& action) {
    try {
        action();
    } catch (const Exception&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Files and folders for the tests

class TempSandbox final {
public:
    TempSandbox() {
        static std::atomic<unsigned long long> sequence{};
        parent_ = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto timestamp = Clock::now().time_since_epoch().count();
        root_ = parent_ / ("a0-record-store-" + std::to_string(timestamp) + "-" + std::to_string(++sequence));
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
    [[nodiscard]] fs::path Child(std::string_view name) const { return root_ / std::string(name); }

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
// exist. A junction that cannot be made is an error of the test.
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

std::vector<unsigned char> Bytes(std::string_view text) {
    return std::vector<unsigned char>(text.begin(), text.end());
}

// A byte string that passes the marker check of IsValidJpeg.
std::vector<unsigned char> FakeJpeg(std::size_t middle, unsigned char fill) {
    std::vector<unsigned char> bytes{0xFF, 0xD8};
    bytes.insert(bytes.end(), middle, fill);
    bytes.push_back(0xFF);
    bytes.push_back(0xD9);
    return bytes;
}

std::vector<unsigned char> ReadAll(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::vector<unsigned char>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

bool Exists(const fs::path& path) {
    // Not following links: a junction that points nowhere still counts as present.
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

void MakeDirectories(const fs::path& path) {
    fs::create_directories(path);
}

void PlaceFile(const fs::path& path, std::string_view text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

// What is in a folder tree: every path under it, and the size and digest of every file.
std::map<std::string, std::string> Snapshot(const fs::path& directory) {
    std::map<std::string, std::string> result;
    std::error_code error;
    for (fs::recursive_directory_iterator iterator(directory, error), end; !error && iterator != end; iterator.increment(error)) {
        const std::string relative = iterator->path().lexically_relative(directory).generic_string();
        std::error_code type_error;
        if (iterator->is_directory(type_error)) {
            result[relative] = "dir";
        } else {
            result[relative] = "file:" + std::to_string(iterator->file_size(type_error)) + ":" +
                a0::phase0::Sha256Hex(ReadAll(iterator->path()));
        }
    }
    return result;
}

bool IsUnder(const fs::path& parent, const fs::path& child) {
    const fs::path relative = child.lexically_normal().lexically_relative(parent.lexically_normal());
    if (relative.empty() || *relative.begin() == "..") return false;
    return true;
}

SafeName Name(std::string_view text) {
    auto name = SafeName::Check(text);
    if (!name) throw std::runtime_error("test name is not a safe name");
    return *name;
}

RunId Id(std::string_view text) {
    auto id = RunId::Check(text);
    if (!id) throw std::runtime_error("test run id is not a run id");
    return *id;
}

// A record root inside a temporary folder: <sandbox>\A0CameraStitcher\operator-wpd. The known folder is the test's folder.
class RecordFixture final {
public:
    RecordFixture() : base_(box_.Child("A0CameraStitcher")) {
        seam::SetKnownFolderBase(base_);
        seam::SetDriveType(3);
    }

    [[nodiscard]] const TempSandbox& Box() const noexcept { return box_; }
    [[nodiscard]] const fs::path& Base() const noexcept { return base_; }
    [[nodiscard]] TrustedRecordRoot Root() const { return TrustedRecordRoot::ForKnownFolder(); }

private:
    TempSandbox box_;
    fs::path base_;
};

// Parts of a run, as paths (the layout of the store, written out for the checks).
struct Layout {
    fs::path root;
    fs::path run;
    fs::path transport;
    fs::path capture;       // the capture folder
    fs::path capture_alias; // the capture folder of CAM-A
    fs::path quarantine;
    fs::path quarantine_capture;
    fs::path quarantine_alias;
    fs::path state;
    fs::path review;
};

Layout LayoutOf(const RecordRun& run) {
    Layout layout;
    layout.root = run.RootPath();
    layout.run = run.Path();
    layout.transport = layout.run / "transport";
    layout.capture = layout.run / "capture";
    layout.capture_alias = layout.capture / "CAM-A";
    layout.quarantine = layout.run / "quarantine";
    layout.quarantine_capture = layout.quarantine / "capture";
    layout.quarantine_alias = layout.quarantine_capture / "CAM-A";
    layout.state = layout.run / "state";
    layout.review = layout.run / "review";
    return layout;
}

void MakeAllParts(const RecordRun& run) {
    CreateRunPart(run, RunPart::transport);
    CreateRunPart(run, RunPart::capture, Name("CAM-A"));
    CreateRunPart(run, RunPart::quarantine_capture, Name("CAM-A"));
    CreateRunPart(run, RunPart::state);
    CreateRunPart(run, RunPart::review);
    CreateRunPart(run, RunPart::review_fallback);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Names and types

void TestNameShapes() {
    static_assert(!std::is_constructible_v<SafeName, std::string>);
    static_assert(!std::is_constructible_v<RunId, std::string>);
    static_assert(!std::is_default_constructible_v<RecordRun>);
    static_assert(!std::is_constructible_v<RecordRun, fs::path, fs::path>);
    static_assert(!std::is_constructible_v<TrustedRecordRoot, fs::path>);
    static_assert(!std::is_constructible_v<TrustedRecordRoot, std::string>);
    static_assert(!std::is_convertible_v<fs::path, TrustedRecordRoot>);
    // A candidate holds its bytes by reference: bytes that are alive are accepted, a temporary byte string is refused.
    static_assert(std::is_constructible_v<Candidate, std::string_view, std::vector<unsigned char>&, bool>);
    static_assert(std::is_constructible_v<Candidate, std::string_view, const std::vector<unsigned char>&, bool>);
    static_assert(!std::is_constructible_v<Candidate, std::string_view, std::vector<unsigned char>, bool>);
    static_assert(!std::is_constructible_v<Candidate, std::string_view, std::vector<unsigned char>&&, bool>);
    static_assert(!std::is_constructible_v<Candidate, std::string_view, const std::vector<unsigned char>&&, bool>);
    static_assert(std::is_constructible_v<CaptureCandidate, const std::vector<unsigned char>&>);
    static_assert(!std::is_constructible_v<CaptureCandidate, const std::vector<unsigned char>&&>);
    static_assert(!std::is_constructible_v<CaptureCandidate, std::string_view, const std::vector<unsigned char>&>);
    static_assert(!std::is_invocable_v<decltype(&PersistOriginalExactlyOne), const RecordRun&, const SafeName&,
        const std::vector<CaptureCandidate>&, std::nullopt_t, const StateCallback&>);

    for (const char* good : {"CAM-A", "CAM-D", "a", "A_b-9", "original"}) {
        Check(SafeName::Check(good).has_value(), std::string("a safe name is accepted: ") + good);
    }
    Check(SafeName::Check(std::string(64, 'a')).has_value(), "a 64 character name is accepted");
    for (const std::string bad : {std::string(), std::string(".."), std::string("."), std::string("CAM-A:x"),
             std::string("a.b"), std::string("a/b"), std::string("a\\b"), std::string("a b"), std::string("CAM-A\n"),
             std::string("a\0b", 3), std::string(65, 'a'), std::string("\xE3\x82\xAB")}) {
        Check(!SafeName::Check(bad).has_value(), "an unsafe name is refused (length " + std::to_string(bad.size()) + ")");
    }

    // A run ID that NewRunId made is accepted; so is the shape that fixtures use.
    std::set<std::string> seen;
    for (int index = 0; index < 50; ++index) {
        const std::string made = NewRunId();
        Check(RunId::Check(made).has_value(), "NewRunId output is a run ID: " + made);
        seen.insert(made);
    }
    Check(seen.size() == 50, "NewRunId does not repeat");
    for (const char* good : {"run-231001-1", "run-1700000000000-1234567890", "run-1-1", "run-0-0"}) {
        Check(RunId::Check(good).has_value(), std::string("a run ID is accepted: ") + good);
    }
    for (const char* bad : {"", "run", "run-", "run-1", "run-1-", "run--1", "run-a-1", "run-1-a", "run-12345678901234-1",
             "run-1-12345678901", "run-1-1-1", "..", "run-1/../x", "run-1-1 ", "Run-1-1", "run-1-1\n", "run\\..\\x",
             "run-1-1.partial", "xrun-1-1"}) {
        Check(!RunId::Check(bad).has_value(), std::string("a malformed run ID is refused: ") + bad);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
// Root and run

void TestRootAndRunBasics() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    Check(root.Path() == fixture.Base() / "operator-wpd", "the root is <known folder base>\\operator-wpd");
    Check(!Exists(fixture.Base()), "making the root object creates no folder");

    RootFoldersState state = EnsureRootFolders(root);
    Check(state.root_created && state.pairs_present && state.approved_settings_present, "the first call makes the root");
    Check(fs::is_directory(root.Path() / "pairs") && fs::is_directory(root.Path() / "approved-settings"),
        "pairs and approved-settings exist");
    Check(!Exists(root.Path() / "holds"), "holds is not made by EnsureRootFolders");

    state = EnsureRootFolders(root);
    Check(!state.root_created && state.pairs_present && state.approved_settings_present, "an existing root is left as it is");

    // A folder that went missing is reported, not made again.
    fs::remove_all(root.Path() / "pairs");
    state = EnsureRootFolders(root);
    Check(!state.root_created && !state.pairs_present && state.approved_settings_present,
        "a missing pairs is reported as missing");
    Check(!Exists(root.Path() / "pairs"), "a missing pairs is not made again");
    Check(Throws([&] { (void)RecordRun::CreateExclusive(root, Id("run-1700000000000-1")); }),
        "a run is not made when pairs is missing");
    Check(!Exists(root.Path() / "pairs"), "CreateExclusive does not make pairs");

    // The root that is not a directory.
    fs::remove_all(root.Path());
    PlaceFile(root.Path(), "x");
    Check(Throws([&] { (void)EnsureRootFolders(root); }), "a root that is a file is refused");
}

void TestRunIsExclusive() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RunId id = Id("run-1700000000000-7");
    const RecordRun run = RecordRun::CreateExclusive(root, id);
    Check(run.Path() == root.Path() / "pairs" / "run-1700000000000-7", "the run folder is pairs\\<run ID>");
    Check(run.RootPath() == root.Path(), "the run knows its root");
    Check(fs::is_directory(run.Path()), "the run folder exists");

    PlaceFile(run.Path() / "marker.txt", "keep");
    Check(ThrowsAs<RecordStoreError>([&] { (void)RecordRun::CreateExclusive(root, id); }),
        "a run that exists is refused, as a RecordStoreError");
    Check(ReadAll(run.Path() / "marker.txt") == Bytes("keep"), "the run that exists is left untouched");

    const RunId other = Id("run-1700000000000-8");
    Check(RecordRun::CreateExclusive(root, other).Path() != run.Path(), "another run ID makes another folder");
}

// ---------------------------------------------------------------------------------------------------------------------------
// Parts and files

void TestPartsAndFiles() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    const Layout layout = LayoutOf(run);
    MakeAllParts(run);
    for (const fs::path& folder : {layout.transport, layout.capture_alias, layout.quarantine_alias, layout.state, layout.review}) {
        Check(fs::is_directory(folder), "a part folder exists: " + folder.filename().string());
    }

    // An alias is needed by capture and quarantine_capture, and by no other part.
    Check(Throws([&] { CreateRunPart(run, RunPart::capture); }), "capture without an alias is refused");
    Check(Throws([&] { CreateRunPart(run, RunPart::quarantine_capture); }), "quarantine_capture without an alias is refused");
    Check(Throws([&] { CreateRunPart(run, RunPart::state, Name("CAM-A")); }), "state with an alias is refused");
    Check(Throws([&] { CreateRunPart(run, RunPart::transport, Name("CAM-A")); }), "transport with an alias is refused");
    Check(!Exists(layout.state / "CAM-A"), "a refused part makes nothing");

    const std::optional<SafeName> none;
    const std::vector<unsigned char> payload = Bytes("payload-1");
    WriteRunFileExclusive(run, RunPart::state, none, Name("0001-started"), FileSuffix::json, payload);
    Check(ReadAll(layout.state / "0001-started.json") == payload, "a state file is written under state\\ with .json");
    WriteRunFileExclusive(run, RunPart::quarantine_capture, Name("CAM-A"), Name("0_x"), FileSuffix::bin, payload);
    Check(ReadAll(layout.quarantine_alias / "0_x.bin") == payload, "a quarantine file is written with .bin");
    WriteRunFileExclusive(run, RunPart::transport, none, Name("CAM-A"), FileSuffix::jpg_partial, payload);
    Check(ReadAll(layout.transport / "CAM-A.jpg.partial") == payload, "a transfer file is written with .jpg.partial");

    // The second write to the same name is refused and the first one stays.
    Check(Throws([&] {
        WriteRunFileExclusive(run, RunPart::state, none, Name("0001-started"), FileSuffix::json, Bytes("other"));
    }), "writing the same name twice is refused");
    Check(ReadAll(layout.state / "0001-started.json") == payload, "the first file is unchanged");

    // A part that was not made is not made by a write.
    const RecordRun bare = RecordRun::CreateExclusive(root, Id("run-1700000000000-2"));
    Check(Throws([&] {
        WriteRunFileExclusive(bare, RunPart::state, none, Name("0001-started"), FileSuffix::json, payload);
    }), "a write into a part that was not made is refused");
    Check(!Exists(bare.Path() / "state"), "a write does not make the part");

    // A transfer in progress.
    {
        auto stream = OpenExclusiveStream(run, RunPart::transport, none, Name("CAM-B"), FileSuffix::jpg_partial);
        const std::vector<unsigned char> first = Bytes("abc");
        const std::vector<unsigned char> second = Bytes("defg");
        stream->Write(first);
        stream->Write(second);
        stream->Finish();
        Check(ThrowsAs<RecordStoreError>([&] { stream->Write(first); }), "a finished stream takes no more bytes, as a RecordStoreError");
        Check(ThrowsAs<RecordStoreError>([&] { stream->Finish(); }), "a finished stream is not finished twice, as a RecordStoreError");
    }
    Check(ReadAll(layout.transport / "CAM-B.jpg.partial") == Bytes("abcdefg"), "a stream writes its pieces in order");
    Check(Throws([&] {
        (void)OpenExclusiveStream(run, RunPart::transport, none, Name("CAM-B"), FileSuffix::jpg_partial);
    }), "a stream is not opened over an existing file");
    {
        auto abandoned = OpenExclusiveStream(run, RunPart::transport, none, Name("CAM-C"), FileSuffix::jpg_partial);
        abandoned->Write(Bytes("xy"));
    }
    Check(ReadAll(layout.transport / "CAM-C.jpg.partial") == Bytes("xy"), "an unfinished stream leaves what it wrote and is closed");
}

// ---------------------------------------------------------------------------------------------------------------------------
// The original image

// The two parts of a calibration job's record (recalibration and recalibration\review) and the .png suffix.
void TestRecalibrationParts() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    const fs::path folder = run.Path() / "recalibration";
    const fs::path review = folder / "review";
    const std::optional<SafeName> none;

    // The review folder needs its parent: nothing is made for it and nothing above it.
    Check(ThrowsAs<RecordStoreError>([&] { (void)CreateRunPartExclusive(run, RunPart::recalibration_review); }),
        "recalibration_review is refused while recalibration is not there");
    Check(!Exists(folder) && !Exists(review), "a refused part makes nothing");

    Check(CreateRunPartExclusive(run, RunPart::recalibration), "recalibration is made");
    Check(fs::is_directory(folder), "the folder is recalibration under the run");
    Check(!CreateRunPartExclusive(run, RunPart::recalibration), "a folder that is there is not made again (false)");
    Check(CreateRunPartExclusive(run, RunPart::recalibration_review), "recalibration_review is made");
    Check(fs::is_directory(review), "the folder is review under recalibration");
    Check(!CreateRunPartExclusive(run, RunPart::recalibration_review), "the review folder is not made again (false)");

    // A part that needs an alias, or a part given an alias it does not take, is refused.
    Check(ThrowsAs<RecordStoreError>([&] { (void)CreateRunPartExclusive(run, RunPart::capture); }), "capture needs an alias: refused");
    Check(!Exists(run.Path() / "capture"), "a refused part makes nothing (capture)");

    // Files: .json and .png, exclusive, and the first one stays.
    const std::vector<unsigned char> report = Bytes("{\"report\":1}\n");
    const std::vector<unsigned char> png{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    WriteRunFileExclusive(run, RunPart::recalibration, none, Name("recalibration-report"), FileSuffix::json, report);
    WriteRunFileExclusive(run, RunPart::recalibration, none, Name("seam-crops"), FileSuffix::png, png);
    Check(ReadAll(folder / "recalibration-report.json") == report, "a record is written under recalibration with .json");
    Check(ReadAll(folder / "seam-crops.png") == png, "the seam crops are written under recalibration with .png");
    Check(Throws([&] {
        WriteRunFileExclusive(run, RunPart::recalibration, none, Name("seam-crops"), FileSuffix::png, Bytes("other"));
    }), "the second write of a name is refused");
    Check(ReadAll(folder / "seam-crops.png") == png, "the first file stays");

    // .png is for the recalibration part only: every other part of a run, with its folder there, refuses it and makes no file.
    {
        const RecordRun other = RecordRun::CreateExclusive(root, Id("run-1700000000000-3"));
        const SafeName cam_a = Name("CAM-A");
        CreateRunPart(other, RunPart::transport);
        CreateRunPart(other, RunPart::state);
        CreateRunPart(other, RunPart::review);
        CreateRunPart(other, RunPart::review_fallback);
        CreateRunPart(other, RunPart::capture, cam_a);
        CreateRunPart(other, RunPart::quarantine_capture, cam_a);
        Check(CreateRunPartExclusive(other, RunPart::recalibration), "recalibration is made in the other run");
        Check(CreateRunPartExclusive(other, RunPart::recalibration_review), "and so is its review folder");
        const auto png_before = Snapshot(other.Path());
        for (const RunPart part : {RunPart::transport, RunPart::state, RunPart::review, RunPart::review_fallback, RunPart::recalibration_review}) {
            Check(Throws([&] { WriteRunFileExclusive(other, part, none, Name("seam-crops"), FileSuffix::png, png); }),
                "a .png in a part other than recalibration is refused");
            Check(Throws([&] { (void)OpenExclusiveStream(other, part, none, Name("seam-crops"), FileSuffix::png); }),
                "a .png stream in a part other than recalibration is refused");
        }
        for (const RunPart part : {RunPart::capture, RunPart::quarantine_capture}) {
            Check(Throws([&] { WriteRunFileExclusive(other, part, cam_a, Name("seam-crops"), FileSuffix::png, png); }),
                "a .png in a capture part is refused");
        }
        Check(Snapshot(other.Path()) == png_before, "and no file or folder is made by those refusals");
        WriteRunFileExclusive(other, RunPart::recalibration, none, Name("seam-crops"), FileSuffix::png, png);
        Check(ReadAll(other.Path() / "recalibration" / "seam-crops.png") == png, "while the recalibration part still takes a .png");
    }
    Check(Throws([&] {
        WriteRunFileExclusive(run, RunPart::recalibration, Name("CAM-A"), Name("x"), FileSuffix::json, report);
    }), "a file in recalibration given an alias is refused");

    // Nothing else was made.
    const auto tree = Snapshot(run.Path());
    Check(tree.size() == 4 && tree.count("recalibration") == 1 && tree.count("recalibration/review") == 1 &&
        tree.count("recalibration/recalibration-report.json") == 1 && tree.count("recalibration/seam-crops.png") == 1,
        "the run holds the two folders and the two files and nothing else");

    // A junction in place of recalibration is not followed: the folder counts as there (false) and nothing is written through it.
    {
        const RecordRun linked = RecordRun::CreateExclusive(root, Id("run-1700000000000-2"));
        const fs::path outside = fixture.Box().Child("outside");
        fs::create_directory(outside);
        ScopedDirectoryJunction junction(linked.Path() / "recalibration", outside);
        Check(!CreateRunPartExclusive(linked, RunPart::recalibration), "a junction under the name counts as there");
        Check(ThrowsAs<RecordStoreError>([&] { (void)CreateRunPartExclusive(linked, RunPart::recalibration_review); }),
            "recalibration_review under a junction is refused");
        Check(Throws([&] {
            WriteRunFileExclusive(linked, RunPart::recalibration, none, Name("seam-crops"), FileSuffix::png, png);
        }), "a file under a junction is refused");
        Check(fs::is_empty(outside), "nothing is written through the junction");
    }
}

// T8 (#445): the folder of a remade version of a run's composite. The number is 2 to 999 and is made by Check only; the folder is
// review-rNNNN next to review, made exclusively and empty; a folder that is there (or a junction under the name) is not made again and
// nothing is written through it; the version 1 folder (review) is never touched.
void TestRevisionReviewFolders() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-4"));

    // The range of the number: 0, 1 and 1000 have no number; 2 and 999 have one.
    for (const std::uint32_t outside : {0U, 1U, 1000U, 4294967295U})
        Check(!ReviewRevisionNumber::Check(outside), "a version number outside 2..999 is not made");
    const auto two = ReviewRevisionNumber::Check(2);
    const auto last = ReviewRevisionNumber::Check(999);
    Check(two && two->Value() == 2U && last && last->Value() == 999U, "the numbers 2 and 999 are made with their value");

    // The path: four digits, next to review.
    Check(RevisionReviewPath(run, *two) == run.Path() / "review-r0002", "version 2 is review-r0002 in the run");
    Check(RevisionReviewPath(run, *last) == run.Path() / "review-r0999", "version 999 is review-r0999 in the run");

    // Version 1 is the capture's own review folder, with its report: it stays as it is.
    CreateRunPart(run, RunPart::review);
    const auto v1_report = Bytes("{\"version\":1}\n");
    {
        std::ofstream out(run.Path() / "review" / "uncalibrated-review.json", std::ios::binary);
        out.write(reinterpret_cast<const char*>(v1_report.data()), static_cast<std::streamsize>(v1_report.size()));
    }
    const auto v1_before = Snapshot(run.Path() / "review");

    // Exclusive: made once, empty; the second time false and the folder and what is in it stay.
    Check(CreateRevisionReviewExclusive(run, *two), "version 2's folder is made");
    Check(fs::is_directory(run.Path() / "review-r0002") && fs::is_empty(run.Path() / "review-r0002"), "it is made empty");
    {
        std::ofstream out(run.Path() / "review-r0002" / "uncalibrated-review.json", std::ios::binary);
        out << "{\"version\":2}\n";
    }
    const auto v2_before = Snapshot(run.Path() / "review-r0002");
    Check(!CreateRevisionReviewExclusive(run, *two), "a version folder that is there is not made again (false)");
    Check(Snapshot(run.Path() / "review-r0002") == v2_before, "and what is in it stays");

    // A later version is made next to it, and neither the earlier version nor version 1 changes.
    const auto three = ReviewRevisionNumber::Check(3);
    Check(three && CreateRevisionReviewExclusive(run, *three), "version 3's folder is made");
    Check(Snapshot(run.Path() / "review-r0002") == v2_before && Snapshot(run.Path() / "review") == v1_before,
        "the earlier versions stay as they were");
    Check(ReadAll(run.Path() / "review" / "uncalibrated-review.json") == v1_report, "the report of version 1 is the same bytes");

    // A junction under the name of a version counts as there: nothing is made through it.
    {
        const auto four = ReviewRevisionNumber::Check(4);
        const fs::path outside = fixture.Box().Child("outside-revision");
        fs::create_directory(outside);
        ScopedDirectoryJunction junction(run.Path() / "review-r0004", outside);
        bool made = true;
        try { made = CreateRevisionReviewExclusive(run, *four); } catch (const RecordStoreError&) { made = false; }
        Check(!made, "a junction under the name of a version is not made into a version");
        Check(fs::is_empty(outside), "nothing is written through the junction");
    }
}

void TestPersistOutcomes() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    const Layout layout = LayoutOf(run);
    const SafeName alias = Name("CAM-A");

    std::vector<std::pair<std::string, std::string>> states;
    const StateCallback record = [&](std::string_view state, std::string_view note) {
        states.emplace_back(std::string(state), std::string(note));
    };

    const std::vector<unsigned char> jpeg = FakeJpeg(1000, 0x11);
    {
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
        const PersistOutcome outcome = PersistOriginalExactlyOne(run, alias, candidates, CaptureDeadline(), record);
        Check(outcome.success, "one attributable JPEG is kept");
        Check(outcome.path == layout.capture_alias / "original.jpg", "the original is capture\\CAM-A\\original.jpg");
        Check(outcome.bytes == jpeg.size(), "the outcome reports the size");
        Check(outcome.sha256 == a0::phase0::Sha256Hex(jpeg), "the outcome reports the SHA-256");
        Check(ReadAll(outcome.path) == jpeg, "the original has the bytes that were given");
        Check(!Exists(layout.capture_alias / "original.jpg.partial"), "no partial file is left");
        Check(states.empty(), "a success reports no state");
    }
    {
        // A second original for the same camera is refused and the first stays.
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
        Check(Throws([&] { (void)PersistOriginalExactlyOne(run, alias, candidates, CaptureDeadline(), record); }),
            "an original is not replaced");
        Check(ReadAll(layout.capture_alias / "original.jpg") == jpeg, "the first original is unchanged");
    }

    // No candidate, several, late, not a JPEG: nothing is kept as the original.
    const RecordRun second = RecordRun::CreateExclusive(root, Id("run-1700000000000-2"));
    const Layout second_layout = LayoutOf(second);
    const std::vector<unsigned char> garbage = Bytes("not a jpeg");
    {
        states.clear();
        const PersistOutcome none = PersistOriginalExactlyOne(second, alias, {}, CaptureDeadline(), record);
        Check(!none.success && none.error_category == "no_candidate", "no candidate is reported as no_candidate");
        Check(!Exists(second_layout.quarantine), "no candidate makes no quarantine folder");
        Check(states.size() == 1 && states[0].first == "Quarantined", "the quarantine state is reported");
    }
    {
        states.clear();
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}, CaptureCandidate{jpeg, true}};
        const PersistOutcome outcome = PersistOriginalExactlyOne(second, alias, candidates, CaptureDeadline(), record);
        Check(!outcome.success && outcome.error_category == "ambiguous_candidates", "several candidates are ambiguous");
        Check(ReadAll(second_layout.quarantine_alias / "0_camera-original_jpg.bin") == jpeg &&
              ReadAll(second_layout.quarantine_alias / "1_camera-original_jpg.bin") == jpeg, "several candidates are all kept in quarantine");
        Check(!Exists(second_layout.capture_alias / "original.jpg"), "no original is made from several candidates");
    }
    const RecordRun third = RecordRun::CreateExclusive(root, Id("run-1700000000000-3"));
    const Layout third_layout = LayoutOf(third);
    {
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, false}};
        const PersistOutcome outcome = PersistOriginalExactlyOne(third, alias, candidates, CaptureDeadline(), record);
        Check(!outcome.success && outcome.error_category == "late_candidate", "a candidate that cannot be attributed is late");
        Check(ReadAll(third_layout.quarantine_alias / "0_camera-original_jpg.bin") == jpeg, "a late candidate is kept in quarantine");
    }
    const RecordRun fourth = RecordRun::CreateExclusive(root, Id("run-1700000000000-4"));
    const Layout fourth_layout = LayoutOf(fourth);
    {
        const std::vector<Candidate> candidates{Candidate{"bad name/..\\x", garbage, true}};
        const PersistOutcome outcome = caller::PersistOriginalExactlyOne(fourth.Path(), "capture", alias.Str(), candidates, std::nullopt, {}, {}, record);
        Check(!outcome.success && outcome.error_category == "invalid_jpeg", "a candidate that is not a JPEG is invalid_jpeg");
        Check(ReadAll(fourth_layout.quarantine_alias / "0_bad_name____x.bin") == garbage,
            "the name of a candidate is sanitized before it is a file name");
        Check(!Exists(fourth_layout.capture_alias / "original.jpg"), "no original is made from a non-JPEG");
    }

    // A past deadline: the candidate goes to quarantine and no original is made.
    const RecordRun fifth = RecordRun::CreateExclusive(root, Id("run-1700000000000-5"));
    const Layout fifth_layout = LayoutOf(fifth);
    {
        states.clear();
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
        const PersistOutcome outcome = PersistOriginalExactlyOne(
            fifth, alias, candidates, Clock::now() - std::chrono::seconds(1), record);
        Check(!outcome.success && outcome.error_category == "transaction_watchdog", "a past deadline is a watchdog failure");
        Check(ReadAll(fifth_layout.quarantine_alias / "watchdog_camera-original_jpg.bin") == jpeg,
            "the candidate of a past deadline is kept in quarantine");
        Check(!Exists(fifth_layout.capture_alias / "original.jpg") && !Exists(fifth_layout.capture_alias / "original.jpg.partial"),
            "no original and no partial file are made after the deadline");
        Check(states.size() == 1 && states[0].first == "PcOriginalPersistWatchdogExpired" && !states[0].second.empty(),
            "the watchdog state is reported with its note");
    }
    // Without a callback the same calls work.
    {
        const RecordRun sixth = RecordRun::CreateExclusive(root, Id("run-1700000000000-6"));
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
        Check(PersistOriginalExactlyOne(sixth, alias, candidates, CaptureDeadline(), StateCallback{}).success,
            "an empty state callback is accepted");
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
// The copy that a transfer wrote (#469): it goes only when the original of the same run and the same camera was read again and verified and
// the copy holds the same photograph.

// A run with the original of `alias` saved through the store and a copy with `copy` as its content.
PersistOutcome PlaceOriginalAndCopy(const RecordRun& run, std::string_view alias, const std::vector<unsigned char>& jpeg,
    const std::vector<unsigned char>& copy) {
    CreateRunPart(run, RunPart::transport);
    WriteRunFileExclusive(run, RunPart::transport, std::nullopt, Name(alias), FileSuffix::jpg_partial, copy);
    const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
    return PersistOriginalExactlyOne(run, Name(alias), candidates, CaptureDeadline(), {});
}

void TestTransportGoesAfterAVerifiedOriginal() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    const RecordRun other_run = RecordRun::CreateExclusive(root, Id("run-1700000000000-2"));
    const Layout layout = LayoutOf(run);
    const Layout other_layout = LayoutOf(other_run);
    const std::vector<unsigned char> jpeg = FakeJpeg(4096, 0x11);
    const auto saved_a = PlaceOriginalAndCopy(run, "CAM-A", jpeg, jpeg);
    const auto saved_b = PlaceOriginalAndCopy(run, "CAM-B", jpeg, jpeg);
    const auto saved_other = PlaceOriginalAndCopy(other_run, "CAM-A", jpeg, jpeg);
    Check(saved_a.success && saved_b.success && saved_other.success, "the originals are saved and verified");
    // A file beside the copy whose name only starts like it.
    PlaceFile(layout.transport / "CAM-A.jpg.partial.bin", "keep");
    const auto other_before = Snapshot(other_layout.run);

    Check(RetireTransportAfterVerifiedOriginal(run, Name("CAM-A"), saved_a.bytes, saved_a.sha256) == TransportRetire::Removed,
        "the copy of a verified photograph goes");
    Check(!Exists(layout.transport / "CAM-A.jpg.partial"), "the copy is gone when the call returns");
    Check(ReadAll(layout.capture_alias / "original.jpg") == jpeg, "the original is unchanged");
    Check(ReadAll(layout.transport / "CAM-B.jpg.partial") == jpeg, "the copy of the other camera stays, also with the same content");
    Check(ReadAll(layout.transport / "CAM-A.jpg.partial.bin") == Bytes("keep"), "a file with another name stays");
    Check(Snapshot(other_layout.run) == other_before, "nothing of another run changes");
    Check(fs::is_directory(layout.transport), "the folder stays");

    // Asked again there is nothing to do, and nothing changes.
    const auto before_again = Snapshot(layout.run);
    Check(RetireTransportAfterVerifiedOriginal(run, Name("CAM-A"), saved_a.bytes, saved_a.sha256) == TransportRetire::KeptNoTransferFile,
        "no copy: nothing to do");
    Check(Snapshot(layout.run) == before_again, "the second call changes nothing");
}

void TestTransportStaysWhenAnythingDiffers() {
    const std::vector<unsigned char> jpeg = FakeJpeg(4096, 0x11);
    const std::vector<unsigned char> same_size = FakeJpeg(4096, 0x12);
    const std::vector<unsigned char> shorter = FakeJpeg(4000, 0x11);
    const std::string sha = a0::phase0::Sha256Hex(jpeg);
    unsigned next = 0;
    // One scene: the outcome is the expected one and no file of the run changed.
    const auto expect_kept = [](const RecordRun& run, std::uint64_t bytes, std::string_view sha256, TransportRetire expected,
                                 const std::string& label) {
        const auto before = Snapshot(run.Path());
        Check(RetireTransportAfterVerifiedOriginal(run, Name("CAM-A"), bytes, sha256) == expected, label + ": the outcome");
        Check(Snapshot(run.Path()) == before, label + ": nothing of the run changes");
    };
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const auto make_run = [&] { return RecordRun::CreateExclusive(root, Id("run-1700000000000-" + std::to_string(100 + ++next))); };

    {
        const auto run = make_run();
        (void)PlaceOriginalAndCopy(run, "CAM-B", jpeg, jpeg);
        WriteRunFileExclusive(run, RunPart::transport, std::nullopt, Name("CAM-A"), FileSuffix::jpg_partial, jpeg);
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptOriginalMissing, "no original of this camera (the other camera has one)");
    }
    {
        // A candidate that was put in quarantine: there is no original.
        const auto run = make_run();
        CreateRunPart(run, RunPart::transport);
        WriteRunFileExclusive(run, RunPart::transport, std::nullopt, Name("CAM-A"), FileSuffix::jpg_partial, jpeg);
        const std::vector<CaptureCandidate> late{CaptureCandidate{jpeg, false}};
        Check(!PersistOriginalExactlyOne(run, Name("CAM-A"), late, CaptureDeadline(), {}).success, "a late candidate is kept in quarantine");
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptOriginalMissing, "a photograph in quarantine");
    }
    {
        const auto run = make_run();
        (void)PlaceOriginalAndCopy(run, "CAM-A", jpeg, jpeg);
        PlaceFile(LayoutOf(run).capture_alias / "original.jpg", std::string(same_size.begin(), same_size.end()));
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptOriginalDiffers, "an original with other bytes of the same size");
        PlaceFile(LayoutOf(run).capture_alias / "original.jpg", "");
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptOriginalDiffers, "an empty original");
    }
    {
        // What was recorded is not what is on the disk: the same for the size and for the digest.
        const auto run = make_run();
        (void)PlaceOriginalAndCopy(run, "CAM-A", jpeg, jpeg);
        expect_kept(run, jpeg.size() + 1, sha, TransportRetire::KeptOriginalDiffers, "another recorded size");
        expect_kept(run, jpeg.size(), a0::phase0::Sha256Hex(same_size), TransportRetire::KeptOriginalDiffers, "another recorded digest");
        expect_kept(run, jpeg.size(), "", TransportRetire::KeptOriginalDiffers, "no recorded digest");
        expect_kept(run, 0, sha, TransportRetire::KeptOriginalDiffers, "no recorded size");
    }
    {
        const auto run = make_run();
        (void)PlaceOriginalAndCopy(run, "CAM-A", jpeg, same_size);
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptTransferDiffers, "a copy with other bytes of the same size");
    }
    {
        const auto run = make_run();
        (void)PlaceOriginalAndCopy(run, "CAM-A", jpeg, shorter);
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptTransferDiffers, "a copy with another size");
    }
    {
        const auto run = make_run();
        (void)PlaceOriginalAndCopy(run, "CAM-A", jpeg, {});
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptTransferDiffers, "an empty copy");
    }
    {
        // A folder under the name of the copy.
        const auto run = make_run();
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
        CreateRunPart(run, RunPart::transport);
        MakeDirectories(LayoutOf(run).transport / "CAM-A.jpg.partial");
        Check(PersistOriginalExactlyOne(run, Name("CAM-A"), candidates, CaptureDeadline(), {}).success, "the original is saved");
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptTransferDiffers, "a folder under the name of the copy");
    }
    {
        // A copy that another process still reads, and one that may not be written: both stay.
        const auto run = make_run();
        (void)PlaceOriginalAndCopy(run, "CAM-A", jpeg, jpeg);
        const fs::path copy = LayoutOf(run).transport / "CAM-A.jpg.partial";
        {
            std::ifstream reader(copy, std::ios::binary);
            Check(reader.good(), "the copy is open for reading");
            expect_kept(run, jpeg.size(), sha, TransportRetire::KeptRemoveFailed, "a copy in use");
        }
        Check(SetFileAttributesW(copy.c_str(), FILE_ATTRIBUTE_READONLY) != 0, "the copy is made read-only");
        expect_kept(run, jpeg.size(), sha, TransportRetire::KeptRemoveFailed, "a read-only copy");
        Check(SetFileAttributesW(copy.c_str(), FILE_ATTRIBUTE_NORMAL) != 0, "the copy is made writable again");
        Check(RetireTransportAfterVerifiedOriginal(run, Name("CAM-A"), jpeg.size(), sha) == TransportRetire::Removed,
            "the same copy goes once nothing holds it");
    }
}

// A link at any step of the way is never followed: what is behind it stays.
void TestTransportIsNotReachedThroughALink() {
    const std::vector<unsigned char> jpeg = FakeJpeg(4096, 0x11);
    const std::string sha = a0::phase0::Sha256Hex(jpeg);
    const auto scene = [&](const std::string& label, const std::function<fs::path(const Layout&)>& stage_of, TransportRetire expected) {
        RecordFixture fixture;
        const TrustedRecordRoot root = fixture.Root();
        (void)EnsureRootFolders(root);
        const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
        Check(PlaceOriginalAndCopy(run, "CAM-A", jpeg, jpeg).success, label + ": the original is saved");
        const fs::path stage = stage_of(LayoutOf(run));
        const fs::path moved = fixture.Box().Child("moved");
        fs::rename(stage, moved);
        ScopedDirectoryJunction junction(stage, moved);
        const auto before = Snapshot(moved);
        Check(RetireTransportAfterVerifiedOriginal(run, Name("CAM-A"), jpeg.size(), sha) == expected, label + ": the outcome");
        Check(Snapshot(moved) == before, label + ": the files behind the link stay");
    };
    scene("transport is a link", [](const Layout& l) { return l.transport; }, TransportRetire::KeptTransferDiffers);
    scene("the capture folder of the camera is a link", [](const Layout& l) { return l.capture_alias; }, TransportRetire::KeptOriginalDiffers);
    scene("the run is a link", [](const Layout& l) { return l.run; }, TransportRetire::KeptOriginalDiffers);

    // The name of the copy itself is a link to a folder.
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    CreateRunPart(run, RunPart::transport);
    const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
    Check(PersistOriginalExactlyOne(run, Name("CAM-A"), candidates, CaptureDeadline(), {}).success, "the original is saved");
    const fs::path elsewhere = fixture.Box().Child("elsewhere");
    MakeDirectories(elsewhere);
    PlaceFile(elsewhere / "file.txt", "keep");
    ScopedDirectoryJunction junction(LayoutOf(run).transport / "CAM-A.jpg.partial", elsewhere);
    Check(RetireTransportAfterVerifiedOriginal(run, Name("CAM-A"), jpeg.size(), sha) == TransportRetire::KeptTransferDiffers,
        "a link under the name of the copy is not the copy");
    Check(Exists(LayoutOf(run).transport / "CAM-A.jpg.partial") && ReadAll(elsewhere / "file.txt") == Bytes("keep"),
        "the link and what is behind it stay");
}

void TestFreeRoomOfTheRecords() {
    static_assert(noexcept(RecordVolumeFreeBytes(std::declval<const TrustedRecordRoot&>())));
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    Check(!RecordVolumeFreeBytes(root), "a root that is not made yet: the room cannot be told");
    Check(!Exists(fixture.Base()), "asking for the room makes no folder");
    (void)EnsureRootFolders(root);
    const auto before = Snapshot(root.Path());
    const auto room = RecordVolumeFreeBytes(root);
    ULARGE_INTEGER total{};
    Check(GetDiskFreeSpaceExW(root.Path().c_str(), nullptr, &total, nullptr) != 0, "the size of the test's disk is read");
    Check(room && *room <= total.QuadPart, "the room of a root that exists is a number within the disk");
    Check(Snapshot(root.Path()) == before, "asking for the room changes nothing");
}

// ---------------------------------------------------------------------------------------------------------------------------
// (c) Names that are already taken

void TestTakenNames() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    MakeAllParts(run);
    const Layout layout = LayoutOf(run);
    const SafeName alias = Name("CAM-A");
    const std::optional<SafeName> none;
    const std::vector<unsigned char> jpeg = FakeJpeg(200, 0x22);
    const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
    const fs::path nowhere = fixture.Box().Child("nowhere");

    // A file that is already there.
    PlaceFile(layout.state / "0001-old.json", "OLD");
    Check(Throws([&] {
        WriteRunFileExclusive(run, RunPart::state, none, Name("0001-old"), FileSuffix::json, Bytes("NEW"));
    }), "a file that exists is not written over");
    Check(ReadAll(layout.state / "0001-old.json") == Bytes("OLD"), "the file that exists keeps its bytes");

    // A junction that points nowhere, under the name of a state file.
    {
        ScopedDirectoryJunction dangling(layout.state / "0002-link.json", nowhere);
        Check(Throws([&] {
            WriteRunFileExclusive(run, RunPart::state, none, Name("0002-link"), FileSuffix::json, Bytes("NEW"));
        }), "a link that points nowhere is not written through");
        Check(!Exists(nowhere), "nothing is made at the target of the link (state file)");
        Check(Throws([&] {
            (void)OpenExclusiveStream(run, RunPart::state, none, Name("0002-link"), FileSuffix::json);
        }), "a stream is not opened through a link");
        Check(!Exists(nowhere), "nothing is made at the target of the link (stream)");
    }

    // The partial file of the original, as a file.
    PlaceFile(layout.capture_alias / "original.jpg.partial", "OLD-PARTIAL");
    Check(Throws([&] { (void)PersistOriginalExactlyOne(run, alias, candidates, CaptureDeadline(), {}); }),
        "an original is not written over an existing partial file");
    Check(ReadAll(layout.capture_alias / "original.jpg.partial") == Bytes("OLD-PARTIAL"), "the existing partial file is unchanged");
    Check(!Exists(layout.capture_alias / "original.jpg"), "no original is made when the partial name is taken");
    fs::remove(layout.capture_alias / "original.jpg.partial");

    // The partial file of the original, as a link that points nowhere.
    {
        ScopedDirectoryJunction dangling(layout.capture_alias / "original.jpg.partial", nowhere);
        Check(Throws([&] { (void)PersistOriginalExactlyOne(run, alias, candidates, CaptureDeadline(), {}); }),
            "an original is not written through a link at the partial name");
        Check(!Exists(nowhere), "nothing is made at the target of the link (partial)");
        Check(!Exists(layout.capture_alias / "original.jpg"), "no original is made when the partial name is a link");
    }

    // The final name, as a file: the partial file is written, the rename is refused, the file stays.
    PlaceFile(layout.capture_alias / "original.jpg", "OLD-ORIGINAL");
    Check(Throws([&] { (void)PersistOriginalExactlyOne(run, alias, candidates, CaptureDeadline(), {}); }),
        "an original is not replaced by a rename");
    Check(ReadAll(layout.capture_alias / "original.jpg") == Bytes("OLD-ORIGINAL"), "the original that exists keeps its bytes");
    fs::remove(layout.capture_alias / "original.jpg.partial");
    fs::remove(layout.capture_alias / "original.jpg");

    // The final name, as a link that points nowhere (a dangling link looks absent to a call that follows links).
    {
        ScopedDirectoryJunction dangling(layout.capture_alias / "original.jpg", nowhere);
        Check(Throws([&] { (void)PersistOriginalExactlyOne(run, alias, candidates, CaptureDeadline(), {}); }),
            "an original is not published over a link");
        Check(!Exists(nowhere), "nothing is made at the target of the link (original)");
        Check(caller::IsReparsePoint(layout.capture_alias / "original.jpg"), "the link at the final name is still there");
    }
    fs::remove(layout.capture_alias / "original.jpg.partial");

    // The names a hold would use, through the functions that take a path.
    const fs::path released = root.Path() / "holds" / "released";
    caller::PrepareReparseFreeDirectory(root.Path(), released);
    PlaceFile(released / "x.json", "OLD-HOLD");
    Check(Throws([&] { caller::WriteBytesExclusive(released / "x.json", Bytes("NEW")); }), "a hold file is not written over");
    Check(ReadAll(released / "x.json") == Bytes("OLD-HOLD"), "the hold file keeps its bytes");
    PlaceFile(root.Path() / "holds" / "x.json.partial", "FROM");
    Check(Throws([&] { caller::PublishWithoutReplace(root.Path() / "holds" / "x.json.partial", released / "x.json"); }),
        "a move onto an existing file is refused");
    Check(ReadAll(released / "x.json") == Bytes("OLD-HOLD"), "the target of a refused move keeps its bytes");
    Check(ReadAll(root.Path() / "holds" / "x.json.partial") == Bytes("FROM"), "the source of a refused move stays");
    {
        ScopedDirectoryJunction dangling(released / "y.json", nowhere);
        Check(Throws([&] { caller::PublishWithoutReplace(root.Path() / "holds" / "x.json.partial", released / "y.json"); }),
            "a move onto a link is refused");
        Check(!Exists(nowhere), "nothing is made at the target of the link (move)");
    }
    caller::PublishWithoutReplace(root.Path() / "holds" / "x.json.partial", released / "z.json");
    Check(ReadAll(released / "z.json") == Bytes("FROM") && !Exists(root.Path() / "holds" / "x.json.partial"),
        "a move onto a free name is done");
    Check(Throws([&] { caller::PublishWithoutReplace(root.Path() / "holds" / "missing.partial", released / "w.json"); }),
        "a move of a file that is not there is refused");
}

// ---------------------------------------------------------------------------------------------------------------------------
// (b) A junction at every step

// One operation of the store and the folder it writes into or makes.
struct Probe {
    fs::path target;   // the folder that the operation writes into or makes
    std::string what;
    std::function<void()> action;
};

std::vector<Probe> AgentProbes(const TrustedRecordRoot& root, const RecordRun& run, const fs::path& pairs_for_new_run) {
    const Layout layout = LayoutOf(run);
    const std::optional<SafeName> none;
    const std::vector<unsigned char> jpeg = FakeJpeg(64, 0x33);
    const std::vector<unsigned char> garbage = Bytes("zzz");
    std::vector<Probe> probes;
    probes.push_back({root.Path(), "EnsureRootFolders", [=] { (void)EnsureRootFolders(root); }});
    const auto approvals = root.Path() / "approved-settings";
    probes.push_back({approvals, "read the current settings approval", [=] { (void)ReadApprovedSettings(root); }});
    probes.push_back({approvals, "publish a settings approval", [=] {
        WriteApprovedSettingsExclusive(root, garbage, std::chrono::steady_clock::now() + std::chrono::seconds{5});
    }});
    probes.push_back({pairs_for_new_run, "make a second run", [=] {
        (void)RecordRun::CreateExclusive(root, Id("run-1700000000000-99"));
    }});
    probes.push_back({layout.transport, "make transport", [=] { CreateRunPart(run, RunPart::transport); }});
    probes.push_back({layout.capture_alias, "make capture", [=] { CreateRunPart(run, RunPart::capture, Name("CAM-A")); }});
    probes.push_back({layout.quarantine_alias, "make quarantine",
        [=] { CreateRunPart(run, RunPart::quarantine_capture, Name("CAM-A")); }});
    probes.push_back({layout.state, "make state", [=] { CreateRunPart(run, RunPart::state); }});
    probes.push_back({layout.review, "make review", [=] { CreateRunPart(run, RunPart::review); }});
    probes.push_back({layout.run / "review-fallback", "make review fallback", [=] { CreateRunPart(run, RunPart::review_fallback); }});
    probes.push_back({layout.transport, "write into transport", [=] {
        WriteRunFileExclusive(run, RunPart::transport, none, Name("probe"), FileSuffix::jpg_partial, garbage);
    }});
    probes.push_back({layout.capture_alias, "write into capture", [=] {
        WriteRunFileExclusive(run, RunPart::capture, Name("CAM-A"), Name("probe"), FileSuffix::json, garbage);
    }});
    probes.push_back({layout.quarantine_alias, "write into quarantine", [=] {
        WriteRunFileExclusive(run, RunPart::quarantine_capture, Name("CAM-A"), Name("probe"), FileSuffix::bin, garbage);
    }});
    probes.push_back({layout.state, "write into state", [=] {
        WriteRunFileExclusive(run, RunPart::state, none, Name("probe"), FileSuffix::json, garbage);
    }});
    probes.push_back({layout.review, "write into review", [=] {
        WriteRunFileExclusive(run, RunPart::review, none, Name("probe"), FileSuffix::json, garbage);
    }});
    probes.push_back({layout.run / "review-fallback", "write into review fallback", [=] {
        WriteRunFileExclusive(run, RunPart::review_fallback, none, Name("probe"), FileSuffix::json, garbage);
    }});
    probes.push_back({layout.transport, "stream into transport", [=] {
        auto stream = OpenExclusiveStream(run, RunPart::transport, none, Name("probe-stream"), FileSuffix::jpg_partial);
        stream->Write(garbage);
        stream->Finish();
    }});
    probes.push_back({layout.capture_alias, "persist an original", [=] {
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
        (void)PersistOriginalExactlyOne(run, Name("CAM-A"), candidates, CaptureDeadline(), {});
    }});
    probes.push_back({layout.quarantine_alias, "persist a rejected candidate", [=] {
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{garbage, true}};
        (void)PersistOriginalExactlyOne(run, Name("CAM-A"), candidates, CaptureDeadline(), {});
    }});
    return probes;
}

// Builds the tree, then moves the folder `stage` to <sandbox>\moved and puts a junction named `stage` that points at it. Every
// operation whose target is under the stage must be refused, and the moved tree must not change by one byte.
void RunJunctionStage(const std::string& stage_name, const std::function<fs::path(const Layout&, const fs::path& outer, const fs::path& base)>& stage_of) {
    TempSandbox box;
    const fs::path outer = box.Child("outer");
    const fs::path base = outer / "A0CameraStitcher";
    seam::SetKnownFolderBase(base);
    seam::SetDriveType(3);
    const TrustedRecordRoot root = TrustedRecordRoot::ForKnownFolder();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    MakeAllParts(run);
    const Layout layout = LayoutOf(run);
    const fs::path stage = stage_of(layout, outer, base);
    const fs::path moved = box.Child("moved");
    fs::rename(stage, moved);
    ScopedDirectoryJunction junction(stage, moved);
    const auto before = Snapshot(moved);

    const std::vector<Probe> probes = AgentProbes(root, run, root.Path() / "pairs");
    int expected_refusals = 0;
    for (const Probe& probe : probes) {
        const bool under = probe.target == stage || IsUnder(stage, probe.target);
        bool threw = false;
        bool right_type = true;
        bool path_in_text = false;
        try {
            probe.action();
        } catch (const RecordStoreError& error) {
            threw = true;
            path_in_text = std::string_view(error.what()).find(box.Root().string()) != std::string_view::npos;
        } catch (...) {
            threw = true;
            right_type = false;
        }
        if (under) {
            ++expected_refusals;
            Check(threw, "junction at " + stage_name + ": refused: " + probe.what);
            Check(right_type, "junction at " + stage_name + ": refused as a RecordStoreError: " + probe.what);
            Check(!path_in_text, "junction at " + stage_name + ": the text holds no path: " + probe.what);
        }
    }
    Check(expected_refusals > 0, "junction at " + stage_name + ": at least one operation goes through the stage");
    Check(Snapshot(moved) == before, "junction at " + stage_name + ": the tree behind the junction is unchanged");
}

void TestJunctionAtEveryStep() {
    using Pick = std::function<fs::path(const Layout&, const fs::path&, const fs::path&)>;
    const std::vector<std::pair<std::string, Pick>> stages{
        {"the folder above the known folder base", [](const Layout&, const fs::path& outer, const fs::path&) { return outer; }},
        {"the known folder base", [](const Layout&, const fs::path&, const fs::path& base) { return base; }},
        {"the root", [](const Layout& l, const fs::path&, const fs::path&) { return l.root; }},
        {"pairs", [](const Layout& l, const fs::path&, const fs::path&) { return l.root / "pairs"; }},
        {"approved-settings", [](const Layout& l, const fs::path&, const fs::path&) { return l.root / "approved-settings"; }},
        {"the run", [](const Layout& l, const fs::path&, const fs::path&) { return l.run; }},
        {"capture (the transaction)", [](const Layout& l, const fs::path&, const fs::path&) { return l.capture; }},
        {"capture\\CAM-A (the alias)", [](const Layout& l, const fs::path&, const fs::path&) { return l.capture_alias; }},
        {"transport", [](const Layout& l, const fs::path&, const fs::path&) { return l.transport; }},
        {"quarantine", [](const Layout& l, const fs::path&, const fs::path&) { return l.quarantine; }},
        {"quarantine\\capture", [](const Layout& l, const fs::path&, const fs::path&) { return l.quarantine_capture; }},
        {"quarantine\\capture\\CAM-A", [](const Layout& l, const fs::path&, const fs::path&) { return l.quarantine_alias; }},
        {"state", [](const Layout& l, const fs::path&, const fs::path&) { return l.state; }},
        {"review", [](const Layout& l, const fs::path&, const fs::path&) { return l.review; }},
        {"review-fallback", [](const Layout& l, const fs::path&, const fs::path&) { return l.run / "review-fallback"; }},
    };
    for (const auto& [name, pick] : stages) RunJunctionStage(name, pick);
}

// The folders that are not made by a function of the store yet (holds, approved-settings) and the move into them, through the
// functions that take a path.
void RunPathStage(const std::string& stage_name, const std::function<fs::path(const fs::path& root)>& stage_of) {
    TempSandbox box;
    const fs::path base = box.Child("outer") / "A0CameraStitcher";
    seam::SetKnownFolderBase(base);
    seam::SetDriveType(3);
    const TrustedRecordRoot root = TrustedRecordRoot::ForKnownFolder();
    (void)EnsureRootFolders(root);
    const fs::path holds = root.Path() / "holds";
    for (const char* folder : {"released", "cleared"}) caller::PrepareReparseFreeDirectory(root.Path(), holds / folder);
    const fs::path approved = root.Path() / "approved-settings";
    for (const fs::path& folder : {holds, holds / "released", holds / "cleared", approved}) {
        PlaceFile(folder / "existing.json", "keep");
    }
    // Where the files to move come from: outside the stage, in the same root.
    const fs::path stage = stage_of(root.Path());
    const fs::path source_folder = (stage == approved || IsUnder(approved, stage)) ? root.Path() / "pairs" : approved;
    PlaceFile(source_folder / "move-me.partial", "FROM");

    const fs::path moved = box.Child("moved");
    fs::rename(stage, moved);
    ScopedDirectoryJunction junction(stage, moved);
    const auto before = Snapshot(moved);

    const std::vector<fs::path> directories{
        stage, stage / "child", holds, holds / "released", holds / "cleared", approved};
    int expected_refusals = 0;
    for (const fs::path& directory : directories) {
        // Only the folders whose chain goes through the stage.
        if (!(directory == stage || IsUnder(stage, directory))) continue;
        ++expected_refusals;
        Check(Throws([&] { caller::PrepareReparseFreeDirectory(root.Path(), directory); }),
            "junction at " + stage_name + ": refused to prepare " + directory.lexically_relative(root.Path()).string());
        Check(Throws([&] {
            caller::PrepareReparseFreeDirectory(root.Path(), directory);
            caller::WriteBytesExclusive(directory / "probe.json", Bytes("NEW"));
        }), "junction at " + stage_name + ": refused to write into " + directory.lexically_relative(root.Path()).string());
        Check(Throws([&] { caller::PublishWithoutReplace(source_folder / "move-me.partial", directory / "moved.json"); }),
            "junction at " + stage_name + ": refused to move into " + directory.lexically_relative(root.Path()).string());
    }
    Check(expected_refusals > 0, "junction at " + stage_name + ": at least one folder goes through the stage");
    Check(Snapshot(moved) == before, "junction at " + stage_name + ": the tree behind the junction is unchanged");
    Check(ReadAll(source_folder / "move-me.partial") == Bytes("FROM"), "junction at " + stage_name + ": the file to move stays");
}

void TestJunctionAtEveryFolderOfTheOtherPlaces() {
    RunPathStage("holds", [](const fs::path& root) { return root / "holds"; });
    RunPathStage("holds\\released", [](const fs::path& root) { return root / "holds" / "released"; });
    RunPathStage("holds\\cleared", [](const fs::path& root) { return root / "holds" / "cleared"; });
    RunPathStage("approved-settings", [](const fs::path& root) { return root / "approved-settings"; });
}

void TestHoldStore() {
    TempSandbox box;
    seam::SetKnownFolderBase(box.Child("outer") / "A0CameraStitcher");
    seam::SetDriveType(3);
    const auto root = TrustedRecordRoot::ForKnownFolder();
    (void)EnsureRootFolders(root);
    const auto holds = HoldsLocation::From(root);
    const auto folder = root.Path() / "holds";
    const auto alias = Name("CAM-A");
    const auto number = Name("37");
    static_assert(!std::is_constructible_v<HoldsLocation, fs::path>);
    static_assert(!std::is_constructible_v<HoldEntry, std::wstring>);
    Check(HoldEntry::ListHolds(holds).records_missing && !Exists(folder), "missing holds is reported without creating it");
    Check(Throws([&] { CreateHoldExclusive(holds, HoldFileKind::power_cycle, alias, Bytes("a")); }),
        "a writer cannot make the hold folder");
    fs::rename(root.Path() / "pairs", root.Path() / "pairs-aside");
    PlaceFile(folder, "obstruction");
    Check(Throws([&] { CreateHoldsFolders(holds); }) && !Exists(root.Path() / "pairs"),
        "repair checks every folder before creating any missing folder");
    fs::remove(folder);
    fs::rename(root.Path() / "pairs-aside", root.Path() / "pairs");
    CreateHoldsFolders(holds);
    Check(!HoldEntry::ListHolds(holds).records_missing, "explicit repair prepares the full layout");
    Check(Throws([&] { CreateHoldExclusive(holds, HoldFileKind::power_cycle, Name("CON"), Bytes("a")); }),
        "hold creation rejects a checked name that is not a registered alias shape");
    fs::rename(folder / "cleared", folder / "cleared-aside");
    fs::rename(folder / "cleared-aside", folder / "CLEARED");
    Check(Throws([&] { (void)HoldEntry::ListHolds(holds); }), "an archive spelling alias cannot be listed as an unknown entry");
    fs::rename(folder / "CLEARED", folder / "cleared-aside");
    fs::rename(folder / "cleared-aside", folder / "cleared");
    {
        ScopedDirectoryJunction taken(folder / "CAM-A.power-cycle", box.Child("not-present"));
        Check(Throws([&] { CreateHoldExclusive(holds, HoldFileKind::power_cycle, alias, Bytes("a")); }),
            "creating an active hold refuses a broken junction");
        Check(Throws([&] { (void)HoldEntry::ListHolds(holds); }), "listing refuses an active reparse point");
    }
    CreateHoldExclusive(holds, HoldFileKind::power_cycle, alias, Bytes("original"));
    Check(Throws([&] { CreateHoldExclusive(holds, HoldFileKind::power_cycle, alias, Bytes("replacement")); }),
        "creating an active hold refuses an existing file");
    const auto listed = HoldEntry::ListHolds(holds);
    Check(listed.entries.size() == 1, "listing returns the one active file");
    if (listed.entries.size() != 1) return;
    const auto& entry = listed.entries.front();
    Check(entry.ReadHoldFile(holds) == Bytes("original"), "reading the active hold returns the original bytes");
    const auto archive = folder / "released" / "CAM-A.power-cycle.37.json";
    {
        ScopedDirectoryJunction taken(archive, box.Child("not-present"));
        Check(Throws([&] { entry.MoveHold(holds, HoldDestination::released, HoldArchiveName::record, number); }),
            "moving an active hold refuses a broken junction at destination");
    }
    PlaceFile(archive, "untouched");
    Check(Throws([&] { entry.MoveHold(holds, HoldDestination::released, HoldArchiveName::record, number); }),
        "moving an active hold refuses an existing file at destination");
    Check(entry.ReadHoldFile(holds) == Bytes("original") && ReadAll(archive) == Bytes("untouched"),
        "failed moves leave both entries unchanged");
    entry.MoveHold(holds, HoldDestination::cleared, HoldArchiveName::record, number);
    Check(HoldEntry::ListHolds(holds).entries.empty(), "archive does not remain in the active listing");
    Check(ReadAll(folder / "cleared" / archive.filename()) == Bytes("original"), "successful move preserves the record bytes");
}

void TestHoldStoreJunctions() {
    for (const char* stage_name : {"holds", "holds/cleared", "holds/released", "approved-settings"}) {
        TempSandbox box;
        seam::SetKnownFolderBase(box.Child("outer") / "A0CameraStitcher");
        seam::SetDriveType(3);
        const auto root = TrustedRecordRoot::ForKnownFolder();
        (void)EnsureRootFolders(root);
        const auto holds = HoldsLocation::From(root);
        CreateHoldsFolders(holds);
        CreateHoldExclusive(holds, HoldFileKind::power_cycle, Name("CAM-A"), Bytes("keep"));
        const auto entry = HoldEntry::ListHolds(holds).entries.at(0);
        const auto stage = root.Path() / stage_name;
        const auto moved = box.Child("moved");
        fs::rename(stage, moved);
        ScopedDirectoryJunction junction(stage, moved);
        const auto before = Snapshot(moved);
        try {
            (void)HoldEntry::ListHolds(holds);
            Check(false, "hold layout with junction is refused");
        } catch (const RecordStoreError& error) {
            Check(std::string_view(error.what()).find(box.Root().string()) == std::string_view::npos,
                "hold layout error has no private path");
        }
        Check(Throws([&] { CreateHoldsFolders(holds); }), "repair refuses a junction in the holds layout");
        a0::phase0::experimental::CameraHoldSession session;
        bool core_called = false;
        const auto run = a0::phase0::experimental::RunHeldPairCapture(session, holds, {"CAM-A", "CAM-B"}, std::string(64, 'a'), [&] {
            core_called = true;
            return std::vector<a0::phase0::experimental::CaptureHoldSignals>{};
        });
        Check(run == a0::phase0::experimental::HeldPairCaptureResult::hold_record_unreadable && !core_called,
            "the capture hold policy refuses a junction without calling the core");
        if (std::string_view(stage_name) == "holds") {
            Check(Throws([&] { (void)entry.ReadHoldFile(holds); }), "read rechecks the source folder");
            Check(Throws([&] { CreateHoldExclusive(holds, HoldFileKind::card_check, Name("CAM-A"), Bytes("new")); }),
                "creation rechecks the source folder");
        }
        if (std::string_view(stage_name) != "approved-settings") {
            const auto destination = std::string_view(stage_name) == "holds/released"
                ? HoldDestination::released : HoldDestination::cleared;
            Check(Throws([&] { entry.MoveHold(holds, destination, HoldArchiveName::record, Name("37")); }),
                "move refuses a junction in the source or destination chain");
        }
        Check(Snapshot(moved) == before, "the tree behind the junction is unchanged");
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
// (e) The root check, and the lengths

void ExpectRootRefused(const std::string& name, const fs::path& base, unsigned drive_type = 3) {
    seam::SetKnownFolderBase(base);
    seam::SetDriveType(drive_type);
    Check(ThrowsAs<RecordStoreError>([] { (void)TrustedRecordRoot::ForKnownFolder(); }), "the root is refused: " + name);
}

void TestRootChecks() {
    TempSandbox box;
    const std::wstring sandbox = box.Root().native();

    ExpectRootRefused("network path", fs::path(L"\\\\server\\share\\x"));
    ExpectRootRefused("network path with forward slashes", fs::path(L"//server/share/x"));
    ExpectRootRefused("extended-length path", fs::path(L"\\\\?\\C:\\x"));
    ExpectRootRefused("device path", fs::path(L"\\\\.\\C:\\x"));
    ExpectRootRefused("alternate data stream", fs::path(sandbox + L"\\a:b"));
    ExpectRootRefused("relative path", fs::path(L"relative\\x"));
    ExpectRootRefused("empty known folder", fs::path());
    ExpectRootRefused("device name CON", fs::path(sandbox + L"\\CON"));
    ExpectRootRefused("device name com1", fs::path(sandbox + L"\\com1"));
    ExpectRootRefused("device name with an extension", fs::path(sandbox + L"\\nul.txt"));
    ExpectRootRefused("trailing dot", fs::path(sandbox + L"\\dir."));
    ExpectRootRefused("trailing space", fs::path(sandbox + L"\\dir "));
    ExpectRootRefused("dot-dot", fs::path(sandbox + L"\\a\\..\\b"));
    ExpectRootRefused("dot", fs::path(sandbox + L"\\.\\b"));
    ExpectRootRefused("doubled separator", fs::path(sandbox + L"\\\\b"));
    ExpectRootRefused("forward slash", fs::path(box.Root().generic_wstring() + L"/b"));
    for (const unsigned drive : {0u, 1u, 2u, 4u, 5u, 6u}) {
        ExpectRootRefused("drive type " + std::to_string(drive), box.Child("A0CameraStitcher"), drive);
    }

    // A good root is accepted, and it is not made.
    seam::SetKnownFolderBase(box.Child("A0CameraStitcher"));
    seam::SetDriveType(3);
    bool accepted = true;
    try {
        (void)TrustedRecordRoot::ForKnownFolder();
    } catch (...) {
        accepted = false;
    }
    Check(accepted, "a good root is accepted");
    Check(!Exists(box.Child("A0CameraStitcher")), "a good root is not made by the check");

    // A junction in the chain: at the base, and above it.
    {
        const fs::path real = box.Child("real");
        MakeDirectories(real / "A0CameraStitcher");
        ScopedDirectoryJunction junction(box.Child("link"), real);
        ExpectRootRefused("junction above the base", box.Child("link") / "A0CameraStitcher");
        ScopedDirectoryJunction base_junction(box.Child("base-link"), real / "A0CameraStitcher");
        ExpectRootRefused("junction at the base", box.Child("base-link"));
        const fs::path root_target = box.Child("elsewhere");
        MakeDirectories(root_target);
        MakeDirectories(box.Child("plain-base"));
        ScopedDirectoryJunction root_junction(box.Child("plain-base") / "operator-wpd", root_target);
        ExpectRootRefused("junction at the root", box.Child("plain-base"));
        Check(fs::is_empty(root_target), "a root that is a junction makes nothing behind it");
    }
}

// A base folder name that makes the root exactly `wanted` characters long.
fs::path BaseForRootLength(const TempSandbox& box, std::size_t wanted) {
    constexpr std::size_t suffix = sizeof("\\A0CameraStitcher\\operator-wpd") - 1;
    const std::size_t head = box.Root().native().size() + 1;
    if (wanted < head + 1 + suffix) throw std::runtime_error("the sandbox path is too long for this test");
    const std::size_t padding = wanted - head - suffix;
    if (padding > 200) throw std::runtime_error("the padding does not fit in one folder name");
    return box.Root() / std::string(padding, 'p') / "A0CameraStitcher";
}

// The places of a calibration job fit under a root at the limit.
void TestRecalibrationLengths() {
    constexpr std::size_t kLimit = 166;
    TempSandbox box;
    seam::SetDriveType(3);
    seam::SetKnownFolderBase(BaseForRootLength(box, kLimit));
    const TrustedRecordRoot root = TrustedRecordRoot::ForKnownFolder();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1234567890"));
    Check(CreateRunPartExclusive(run, RunPart::recalibration), "recalibration is made under a root at the limit");
    Check(CreateRunPartExclusive(run, RunPart::recalibration_review), "recalibration_review is made under a root at the limit");
    const std::optional<SafeName> none;
    WriteRunFileExclusive(run, RunPart::recalibration, none, Name("recalibration-report"), FileSuffix::json, Bytes("{}"));
    const fs::path longest_review_file = run.Path() / "recalibration" / "review" / "uncalibrated-review.json.partial";
    Check(longest_review_file.native().size() == kLimit + 89, "the longest path of the review folder is 89 under the root");
    Check(longest_review_file.native().size() <= 259, "the review folder's longest path fits");
}

void TestLengths() {
    constexpr std::size_t kLimit = 166; // 259, the longest path that fits, minus the longest relative path of the store (93)
    TempSandbox box;
    seam::SetDriveType(3);
    const std::vector<unsigned char> jpeg = FakeJpeg(32, 0x44);

    // A root at the limit is accepted and the longest path under it is written; one character more is refused.
    {
        const fs::path base = BaseForRootLength(box, kLimit);
        seam::SetKnownFolderBase(base);
        const TrustedRecordRoot root = TrustedRecordRoot::ForKnownFolder();
        Check(root.Path().native().size() == kLimit, "the test root is exactly at the limit");
        (void)EnsureRootFolders(root);
        const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1234567890"));
        Check(run.Path().filename().string().size() == 28, "the run ID is the longest run ID");

        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
        const PersistOutcome longest = PersistOriginalExactlyOne(
            run, Name("CAM-A"), candidates, Clock::now() - std::chrono::seconds(1), {});
        const fs::path longest_file = run.Path() / "quarantine" / "capture" / "CAM-A" / "watchdog_camera-original_jpg.bin";
        Check(longest_file.native().size() == 259, "the longest file of the store is 259 characters under a root at the limit");
        Check(!longest.success && ReadAll(longest_file) == jpeg, "the file of 259 characters is written");

        // The same file with an alias of 6 characters is 260 characters: refused, and nothing is made for it.
        const bool refused = ThrowsAs<RecordStoreError>([&] {
            (void)PersistOriginalExactlyOne(run, Name("CAM-A2"), candidates, Clock::now() - std::chrono::seconds(1), {});
        });
        Check(refused, "a file of 260 characters is refused");
        Check(!Exists(run.Path() / "quarantine" / "capture" / "CAM-A2"), "a refused path makes no folder");
        Check(ThrowsAs<RecordStoreError>([&] {
            WriteRunFileExclusive(run, RunPart::quarantine_capture, Name("CAM-A2"),
                Name("watchdog_camera-original_jpg"), FileSuffix::bin, jpeg);
        }), "a file of 260 characters is refused by a plain write too");
        Check(ThrowsAs<RecordStoreError>([&] {
            (void)OpenExclusiveStream(run, RunPart::quarantine_capture, Name("CAM-A2"),
                Name("watchdog_camera-original_jpg"), FileSuffix::bin);
        }), "a file of 260 characters is refused by a stream too");
    }
    {
        const fs::path base = BaseForRootLength(box, kLimit + 1);
        seam::SetKnownFolderBase(base);
        Check(ThrowsAs<RecordStoreError>([] { (void)TrustedRecordRoot::ForKnownFolder(); }), "a root one character over the limit is refused");
    }
    {
        const fs::path base = BaseForRootLength(box, 201);
        seam::SetKnownFolderBase(base);
        Check(ThrowsAs<RecordStoreError>([] { (void)TrustedRecordRoot::ForKnownFolder(); }), "a root of 201 characters is refused");
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
// The settings entrance (agent_settings.hpp)

constexpr std::string_view kRevisions = "wpd-fixed-composite-revisions";
constexpr std::string_view kMarks = "wpd-recalibration-marks";

// <known folder>\phase0 with the revisions folder and the first revision, as a technician's first set-up leaves them.
fs::path MakeSettingsFolder(const RecordFixture& fixture, bool with_revisions = true) {
    const fs::path phase0 = fixture.Base() / "phase0";
    fs::create_directories(phase0);
    if (with_revisions) {
        fs::create_directories(phase0 / std::string(kRevisions));
        PlaceFile(phase0 / std::string(kRevisions) / "r000001.json", "first");
    }
    return phase0;
}

TrustedSettingsRoot SettingsRootOf(const RecordFixture& fixture) {
    const TrustedRecordRoot records = fixture.Root();
    return TrustedSettingsRoot::ForSameKnownFolder(records);
}

// The text of the RecordStoreError that an action throws; empty when it throws nothing (or something else).
std::string RefusalText(const std::function<void()>& action) {
    try {
        action();
    } catch (const RecordStoreError& error) {
        return error.what();
    } catch (...) {
    }
    return {};
}

std::string Sixteen(const std::vector<unsigned char>& bytes) {
    return a0::phase0::Sha256Hex(bytes).substr(0, 16);
}

void TestSettingsTypes() {
    static_assert(!std::is_constructible_v<TrustedSettingsRoot, fs::path>);
    static_assert(!std::is_default_constructible_v<TrustedSettingsRoot>);
    static_assert(!std::is_convertible_v<TrustedSettingsRoot, TrustedRecordRoot>);
    static_assert(!std::is_convertible_v<TrustedRecordRoot, TrustedSettingsRoot>);
    static_assert(!std::is_constructible_v<RevisionNumber, std::uint32_t>);
    static_assert(!std::is_constructible_v<ProfileSha256, std::string>);
    Check(!RevisionNumber::Check(0), "revision number 0 is refused");
    Check(RevisionNumber::Check(1) && RevisionNumber::Check(1)->Value() == 1, "revision number 1 is accepted");
    Check(RevisionNumber::Check(999999) && RevisionNumber::Check(999999)->Value() == 999999, "revision number 999999 is accepted");
    Check(!RevisionNumber::Check(1000000), "revision number 1000000 is refused");
    const std::string good(64, 'a');
    Check(ProfileSha256::Check(good) && ProfileSha256::Check(good)->Str() == good, "a lower-case 64 digit hash is accepted");
    Check(!ProfileSha256::Check(std::string(63, 'a')), "63 digits are refused");
    Check(!ProfileSha256::Check(std::string(65, 'a')), "65 digits are refused");
    Check(!ProfileSha256::Check(std::string(64, 'A')), "upper-case digits are refused");
    Check(!ProfileSha256::Check(std::string(63, 'a') + "g"), "a non-hex digit is refused");
    Check(!ProfileSha256::Check(""), "an empty hash is refused");
}

void TestSettingsRoot() {
    {
        RecordFixture fixture;
        const TrustedRecordRoot records = fixture.Root();
        Check(ThrowsAs<RecordStoreError>([&] { (void)TrustedSettingsRoot::ForSameKnownFolder(records); }),
            "the settings root is refused when phase0 is not there");
        Check(!Exists(fixture.Base() / "phase0"), "a refused settings root makes nothing");
    }
    {
        RecordFixture fixture;
        const fs::path phase0 = MakeSettingsFolder(fixture);
        const auto before = Snapshot(fixture.Base());
        const TrustedSettingsRoot root = SettingsRootOf(fixture);
        Check(root.Path() == phase0, "the settings root is phase0 beside the capture records root");
        Check(Snapshot(fixture.Base()) == before, "making the settings root makes and writes nothing");
        const TrustedRecordRoot records = fixture.Root();
        Check(!IsUnder(records.Path(), root.Path()) && !IsUnder(root.Path(), records.Path()), "the two roots do not overlap");
    }
    {
        RecordFixture fixture;
        fs::create_directories(fixture.Base());
        PlaceFile(fixture.Base() / "phase0", "a file");
        const TrustedRecordRoot records = fixture.Root();
        Check(ThrowsAs<RecordStoreError>([&] { (void)TrustedSettingsRoot::ForSameKnownFolder(records); }),
            "phase0 that is a file is refused");
    }
    {
        RecordFixture fixture;
        fs::create_directories(fixture.Base());
        const fs::path outside = fixture.Box().Child("elsewhere");
        fs::create_directories(outside);
        ScopedDirectoryJunction junction(fixture.Base() / "phase0", outside);
        const TrustedRecordRoot records = fixture.Root();
        Check(ThrowsAs<RecordStoreError>([&] { (void)TrustedSettingsRoot::ForSameKnownFolder(records); }),
            "phase0 that is a junction is refused");
    }
    {
        RecordFixture fixture;
        (void)MakeSettingsFolder(fixture);
        const TrustedRecordRoot records = fixture.Root();
        seam::SetDriveType(4);
        Check(ThrowsAs<RecordStoreError>([&] { (void)TrustedSettingsRoot::ForSameKnownFolder(records); }),
            "a settings root on a drive that is not fixed is refused");
        seam::SetDriveType(3);
        Check(!Throws([&] { (void)TrustedSettingsRoot::ForSameKnownFolder(records); }), "and accepted again on a fixed drive");
    }
    // The refusal of the settings root says it is the settings root that cannot be used, and that of the capture records root is as it was.
    {
        RecordFixture fixture;
        (void)MakeSettingsFolder(fixture);
        const TrustedRecordRoot records = fixture.Root();
        seam::SetDriveType(4);
        Check(RefusalText([&] { (void)TrustedSettingsRoot::ForSameKnownFolder(records); }) ==
                "settings root cannot be used: it is not on a fixed local drive",
            "the settings root's refusal starts with the settings root");
        Check(RefusalText([] { (void)TrustedRecordRoot::ForKnownFolder(); }) ==
                "capture record root cannot be used: it is not on a fixed local drive",
            "and the capture records root's refusal is unchanged");
        seam::SetDriveType(3);
    }
}

void TestSettingsRevision() {
    RecordFixture fixture;
    const fs::path phase0 = MakeSettingsFolder(fixture);
    const fs::path revisions = phase0 / std::string(kRevisions);
    const TrustedSettingsRoot root = SettingsRootOf(fixture);
    const auto number = [](std::uint32_t value) { return *RevisionNumber::Check(value); };
    const std::vector<unsigned char> second = Bytes("{\"second\":true}\n");

    Check(PublishRevisionExclusive(root, number(2), second) == SettingsPublished::placed, "revision 2 is placed");
    Check(ReadAll(revisions / "r000002.json") == second, "revision 2 is r000002.json with the bytes");
    const auto after_second = Snapshot(phase0);
    Check(after_second.size() == 3, "a placed revision leaves no partial file: revisions, r000001 and r000002");

    Check(PublishRevisionExclusive(root, number(2), second) == SettingsPublished::same_bytes, "the same bytes under the name are done");
    Check(Snapshot(phase0) == after_second, "and nothing is written");
    Check(Throws([&] { (void)PublishRevisionExclusive(root, number(2), Bytes("other")); }), "other bytes under the name are refused");
    Check(ReadAll(revisions / "r000002.json") == second, "and the first file stays");
    Check(Snapshot(phase0) == after_second, "and nothing else is written");

    Check(Throws([&] { (void)PublishRevisionExclusive(root, number(4), second); }), "a number is never skipped");
    Check(!Exists(revisions / "r000004.json"), "a skipped number makes no file");

    // The first revision is not made here, whether or not a file is under that name.
    {
        const auto before_first = Snapshot(phase0);
        Check(Throws([&] { (void)PublishRevisionExclusive(root, number(1), second); }), "revision 1 with other bytes under the name is refused");
        Check(Throws([&] { (void)PublishRevisionExclusive(root, number(1), Bytes("first")); }), "revision 1 with the same bytes is refused too");
        Check(Snapshot(phase0) == before_first, "and nothing is written for revision 1");
        Check(ReadAll(revisions / "r000001.json") == Bytes("first"), "and the first revision stays as it was");
    }

    // A partial file that an earlier failure left does not stand in the way, and stays.
    PlaceFile(revisions / "r000003.json.0000000000000000.partial", "left over");
    Check(PublishRevisionExclusive(root, number(3), second) == SettingsPublished::placed, "a left-over partial file does not stop a revision");
    Check(ReadAll(revisions / "r000003.json.0000000000000000.partial") == Bytes("left over"), "and it is left as it was");

    Check(Throws([&] { (void)PublishRevisionExclusive(root, number(4), {}); }), "an empty revision is refused");
    Check(Throws([&] { (void)PublishRevisionExclusive(root, number(4), std::vector<unsigned char>(16 * 1024 + 1, 'x')); }),
        "a revision over 16 KiB is refused");
    Check(PublishRevisionExclusive(root, number(4), std::vector<unsigned char>(16 * 1024, 'x')) == SettingsPublished::placed,
        "a revision of 16 KiB is accepted");

    // Something that is not a plain file under the name.
    fs::create_directory(revisions / "r000005.json");
    Check(Throws([&] { (void)PublishRevisionExclusive(root, number(5), second); }), "a folder under the name is refused");
    Check(fs::is_directory(revisions / "r000005.json"), "and stays");

    // No revisions folder: nothing is made.
    {
        RecordFixture bare;
        (void)MakeSettingsFolder(bare, false);
        const TrustedSettingsRoot bare_root = SettingsRootOf(bare);
        Check(Throws([&] { (void)PublishRevisionExclusive(bare_root, number(2), second); }), "the revisions folder is not made");
        Check(!Exists(bare.Base() / "phase0" / std::string(kRevisions)), "and it is not there");
    }
    // The revisions folder is a junction: nothing is written through it.
    {
        RecordFixture linked;
        const fs::path linked_phase0 = linked.Base() / "phase0";
        fs::create_directories(linked_phase0);
        const fs::path outside = linked.Box().Child("outside-revisions");
        fs::create_directories(outside);
        PlaceFile(outside / "r000001.json", "first");
        ScopedDirectoryJunction junction(linked_phase0 / std::string(kRevisions), outside);
        const TrustedSettingsRoot linked_root = SettingsRootOf(linked);
        Check(Throws([&] { (void)PublishRevisionExclusive(linked_root, number(2), second); }), "a junction as the revisions folder is refused");
        Check(Snapshot(outside).size() == 1, "nothing is written through the junction");
    }
}

void TestSettingsProfile() {
    RecordFixture fixture;
    const fs::path phase0 = MakeSettingsFolder(fixture);
    const TrustedSettingsRoot root = SettingsRootOf(fixture);
    const std::vector<unsigned char> profile = Bytes("{\"profile\":\"bytes\"}\n");
    const std::string expected = "wpd-fixed-composite-profile-" + Sixteen(profile) + ".json";

    Check(PublishProfileCopyExclusive(root, profile) == expected, "the profile copy is named by the first 16 digits of its SHA-256");
    Check(ReadAll(phase0 / expected) == profile, "and holds the bytes");
    const auto after = Snapshot(phase0);
    Check(PublishProfileCopyExclusive(root, profile) == expected, "the same bytes again are done and give the same name");
    Check(Snapshot(phase0) == after, "and nothing is written");

    // Other bytes under that name are not ours to replace.
    const std::vector<unsigned char> other = Bytes("{\"profile\":\"other\"}\n");
    PlaceFile(phase0 / ("wpd-fixed-composite-profile-" + Sixteen(other) + ".json"), "not the profile");
    Check(Throws([&] { (void)PublishProfileCopyExclusive(root, other); }), "other bytes under the name are refused");
    Check(ReadAll(phase0 / ("wpd-fixed-composite-profile-" + Sixteen(other) + ".json")) == Bytes("not the profile"), "and the file stays");
    Check(Throws([&] { (void)PublishProfileCopyExclusive(root, {}); }), "an empty profile is refused");
    Check(Throws([&] { (void)PublishProfileCopyExclusive(root, std::vector<unsigned char>(256 * 1024 + 1, 'p')); }),
        "a profile over 256 KiB is refused");
}

void TestSettingsMark() {
    RecordFixture fixture;
    const fs::path phase0 = MakeSettingsFolder(fixture);
    const fs::path marks = phase0 / std::string(kMarks);
    const TrustedSettingsRoot root = SettingsRootOf(fixture);
    const std::string profile_text = "0123456789abcdef" + std::string(48, 'b');
    const ProfileSha256 profile = *ProfileSha256::Check(profile_text);
    const std::vector<unsigned char> mark = Bytes("{\"mark\":1}\n");

    Check(!Exists(marks), "there is no marks folder yet");
    Check(PublishRecalibrationMarkExclusive(root, profile, mark) == SettingsPublished::placed, "the mark is placed");
    Check(fs::is_directory(marks), "the marks folder is made by the first mark");
    Check(ReadAll(marks / "0123456789abcdef.json") == mark, "the mark is named by the first 16 digits of the profile");
    const auto after = Snapshot(phase0);
    Check(PublishRecalibrationMarkExclusive(root, profile, mark) == SettingsPublished::same_bytes, "the same bytes are done");
    Check(Snapshot(phase0) == after, "and nothing is written");
    Check(Throws([&] { (void)PublishRecalibrationMarkExclusive(root, profile, Bytes("{\"mark\":2}\n")); }), "other bytes are refused");
    Check(ReadAll(marks / "0123456789abcdef.json") == mark, "and the mark stays");
    // A profile that shares the first 16 digits with another and not the rest names the same file: the bytes decide.
    const ProfileSha256 same_head = *ProfileSha256::Check("0123456789abcdef" + std::string(48, 'c'));
    Check(Throws([&] { (void)PublishRecalibrationMarkExclusive(root, same_head, Bytes("{\"mark\":3}\n")); }),
        "a profile with the same first 16 digits and other bytes is refused");
    Check(Throws([&] { (void)PublishRecalibrationMarkExclusive(root, profile, {}); }), "an empty mark is refused");
    Check(Throws([&] { (void)PublishRecalibrationMarkExclusive(root, profile, std::vector<unsigned char>(1025, 'm')); }),
        "a mark over 1 KiB is refused");

    // The marks folder is a file, or a junction.
    {
        RecordFixture file_case;
        const fs::path file_phase0 = MakeSettingsFolder(file_case);
        PlaceFile(file_phase0 / std::string(kMarks), "a file");
        const TrustedSettingsRoot file_root = SettingsRootOf(file_case);
        Check(Throws([&] { (void)PublishRecalibrationMarkExclusive(file_root, profile, mark); }), "a file as the marks folder is refused");
        Check(ReadAll(file_phase0 / std::string(kMarks)) == Bytes("a file"), "and stays");
    }
    {
        RecordFixture link_case;
        const fs::path link_phase0 = MakeSettingsFolder(link_case);
        const fs::path outside = link_case.Box().Child("outside-marks");
        fs::create_directories(outside);
        ScopedDirectoryJunction junction(link_phase0 / std::string(kMarks), outside);
        const TrustedSettingsRoot link_root = SettingsRootOf(link_case);
        Check(Throws([&] { (void)PublishRecalibrationMarkExclusive(link_root, profile, mark); }), "a junction as the marks folder is refused");
        Check(Snapshot(outside).empty(), "nothing is written through the junction");
    }
}

// What the entrance can make under the settings folder: the three places and nothing else, whatever is asked in what order.
void TestSettingsOnlyThreePlaces() {
    RecordFixture fixture;
    const fs::path phase0 = MakeSettingsFolder(fixture);
    const TrustedSettingsRoot root = SettingsRootOf(fixture);
    const std::vector<unsigned char> profile = Bytes("{\"profile\":1}\n");
    const ProfileSha256 hash = *ProfileSha256::Check(a0::phase0::Sha256Hex(profile));
    (void)PublishRecalibrationMarkExclusive(root, hash, Bytes("{\"mark\":1}\n"));
    const std::string profile_name = PublishProfileCopyExclusive(root, profile);
    (void)PublishRevisionExclusive(root, *RevisionNumber::Check(2), Bytes("{\"revision\":2}\n"));

    std::set<std::string> names;
    for (const auto& [name, kind] : Snapshot(phase0)) {
        (void)kind;
        names.insert(name);
    }
    const std::set<std::string> expected{
        std::string(kRevisions), std::string(kRevisions) + "/r000001.json", std::string(kRevisions) + "/r000002.json",
        profile_name, std::string(kMarks), std::string(kMarks) + "/" + hash.Str().substr(0, 16) + ".json"};
    Check(names == expected, "phase0 holds the revisions, the profile copy and the mark and nothing else");
    for (const char* technician_file : {"camera-map-wpd.json", "wpd-merge-policy.json", "wpd-mount-orientation.json",
             "wpd-registration-policy.json", "wpd-fixed-composite-condition.json"}) {
        Check(!Exists(phase0 / technician_file), std::string("the entrance does not make ") + technician_file);
    }
    Check(!Exists(fixture.Base() / "operator-wpd"), "the entrance does not make the capture records root");
}

// A root at the limit of the capture records root leaves room for the longest settings path.
void TestSettingsLengths() {
    TempSandbox box;
    seam::SetDriveType(3);
    seam::SetKnownFolderBase(BaseForRootLength(box, 166));
    const TrustedRecordRoot records = TrustedRecordRoot::ForKnownFolder();
    fs::create_directories(records.Path().parent_path() / "phase0" / std::string(kRevisions));
    PlaceFile(records.Path().parent_path() / "phase0" / std::string(kRevisions) / "r000001.json", "first");
    const TrustedSettingsRoot root = TrustedSettingsRoot::ForSameKnownFolder(records);
    const fs::path longest = root.Path() / "wpd-fixed-composite-profile-0123456789abcdef.json.0123456789abcdef.partial";
    Check(longest.native().size() == root.Path().native().size() + 75, "the longest settings path is 75 under the root");
    Check(longest.native().size() <= 259, "and fits");
    Check(!Throws([&] { (void)PublishProfileCopyExclusive(root, Bytes("{\"p\":1}\n")); }), "a profile is placed under the longest root");
    Check(!Throws([&] { (void)PublishRevisionExclusive(root, *RevisionNumber::Check(2), Bytes("{\"r\":2}\n")); }),
        "a revision is placed under the longest root");
}

// ---------------------------------------------------------------------------------------------------------------------------
// (f) The deadline

struct SteppedClock {
    Clock::time_point start;
    int expire_at;
    int calls{0};
    Clock::time_point operator()() {
        ++calls;
        return calls >= expire_at ? start + std::chrono::seconds(20) : start;
    }
};

void TestDeadlineAtEveryCheck() {
    // The deadline is checked five times: before the write, after the partial file, before the rename (after the hook), after the
    // rename, after the read-back. The clock answers "late" from the n-th question on.
    const std::vector<unsigned char> jpeg = FakeJpeg(500, 0x55);
    for (int expire_at = 1; expire_at <= 6; ++expire_at) {
        TempSandbox box;
        const fs::path run_root = box.Child("run");
        const fs::path directory = run_root / "capture" / "CAM-A";
        const fs::path quarantine = run_root / "quarantine" / "capture" / "CAM-A";
        SteppedClock stepped{Clock::now(), expire_at};
        const auto deadline = stepped.start + std::chrono::seconds(10);
        int renames_asked = 0;
        std::vector<std::string> states;
        const std::vector<Candidate> candidates{Candidate{"camera-original.jpg", jpeg, true}};
        const PersistOutcome outcome = caller::PersistOriginalExactlyOne(
            run_root, "capture", "CAM-A", candidates, deadline,
            [&] { ++renames_asked; }, [&] { return stepped(); },
            [&](std::string_view state, std::string_view) { states.emplace_back(state); });
        const std::string label = "deadline question " + std::to_string(expire_at) + ": ";
        const bool partial = Exists(directory / "original.jpg.partial");
        const bool final_file = Exists(directory / "original.jpg");
        switch (expire_at) {
        case 1:
            Check(!outcome.success && outcome.error_category == "transaction_watchdog", label + "watchdog failure");
            Check(!partial && !final_file && renames_asked == 0, label + "nothing is written to the original place");
            Check(ReadAll(quarantine / "watchdog_camera-original_jpg.bin") == jpeg, label + "the candidate is in quarantine");
            Check(outcome.path == quarantine, label + "the outcome names the quarantine folder");
            break;
        case 2:
            Check(!outcome.success && outcome.error_category == "transaction_watchdog", label + "watchdog failure");
            Check(partial && !final_file && renames_asked == 0, label + "the partial file stays and no rename was asked");
            Check(outcome.path == directory / "original.jpg.partial", label + "the outcome names the partial file");
            break;
        case 3:
            Check(!outcome.success && outcome.error_category == "transaction_watchdog", label + "watchdog failure");
            Check(partial && !final_file && renames_asked == 1, label + "the rename is not done after the deadline");
            Check(outcome.path == directory / "original.jpg.partial", label + "the outcome names the partial file");
            break;
        case 4:
            Check(!outcome.success && outcome.error_category == "transaction_watchdog", label + "watchdog failure");
            Check(!partial && final_file, label + "the rename was done before the deadline");
            Check(outcome.path == directory / "original.jpg", label + "the outcome names the original");
            break;
        case 5:
            Check(!outcome.success && outcome.error_category == "transaction_watchdog", label + "watchdog failure");
            Check(!partial && final_file, label + "the original is there");
            break;
        default:
            Check(outcome.success && outcome.error_category.empty(), label + "success");
            Check(!partial && final_file && ReadAll(directory / "original.jpg") == jpeg, label + "the original is complete");
            Check(outcome.sha256 == a0::phase0::Sha256Hex(jpeg) && outcome.bytes == jpeg.size(), label + "size and digest");
            break;
        }
        if (expire_at <= 5) {
            Check(states == std::vector<std::string>{"PcOriginalPersistWatchdogExpired"}, label + "the watchdog state is reported once");
        } else {
            Check(states.empty(), label + "no state on success");
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
// Moves, JPEG, names

void TestPublishWithoutReplace() {
    TempSandbox box;
    const fs::path folder = box.Child("f");
    MakeDirectories(folder);
    PlaceFile(folder / "a.partial", "A");
    PlaceFile(folder / "b.partial", "B");
    caller::PublishWithoutReplace(folder / "a.partial", folder / "a.json");
    Check(ReadAll(folder / "a.json") == Bytes("A") && !Exists(folder / "a.partial"), "a move to a free name is done");
    PlaceFile(folder / "taken.json", "T");
    Check(Throws([&] { caller::PublishWithoutReplace(folder / "b.partial", folder / "taken.json"); }),
        "a move onto a taken name is refused");
    Check(ReadAll(folder / "taken.json") == Bytes("T") && ReadAll(folder / "b.partial") == Bytes("B"), "both files are unchanged");
    Check(Throws([&] { caller::PublishWithoutReplace(folder / "b.partial", folder / "no-such-folder" / "b.json"); }),
        "a move into a folder that is not there is refused");
    Check(ReadAll(folder / "b.partial") == Bytes("B"), "the source stays");
}

void TestJpegChecks() {
    Check(IsValidJpeg({0xFF, 0xD8, 0x00, 0xFF, 0xD9}), "JPEG markers are accepted");
    Check(!IsValidJpeg({0xFF, 0xD8, 0x00}), "a truncated JPEG is refused");
    Check(!IsValidJpeg({}), "empty bytes are refused");
    Check(!IsValidJpeg({0xFF, 0xD8, 0xFF}), "three bytes are refused");
    Check(!IsValidJpeg({0x00, 0xD8, 0x00, 0xFF, 0xD9}), "a wrong start is refused");
    Check(IsValidJpeg({0xFF, 0xD8, 0xFF, 0xD9}), "the shortest JPEG by markers is accepted");

    // The full decode refuses bytes that are not an image, with the error category the callers expect.
    bool category_ok = false;
    try {
        (void)FullyDecodeJpeg(FakeJpeg(100, 0x00), 10, 10);
    } catch (const a0::phase0::TransportError& error) {
        category_ok = error.Category() == "invalid_jpeg_decode";
    }
    Check(category_ok, "bytes that are not an image are refused by the full decode");
    category_ok = false;
    try {
        (void)FullyDecodeJpeg({}, 10, 10);
    } catch (const a0::phase0::TransportError& error) {
        category_ok = error.Category() == "invalid_jpeg_decode";
    }
    Check(category_ok, "empty bytes are refused by the full decode");
    category_ok = false;
    try {
        (void)FullyDecodeJpeg(FakeJpeg(100, 0x00), 0, 10);
    } catch (const a0::phase0::TransportError& error) {
        category_ok = error.Category() == "invalid_jpeg_decode";
    }
    Check(category_ok, "zero expected dimensions are refused by the full decode");
}

void TestSanitizedNames() {
    Check(caller::SanitizeFileName("camera-original.jpg") == "camera-original_jpg", "a dot becomes an underscore");
    Check(caller::SanitizeFileName("a/b\\c:d") == "a_b_c_d", "separators and colons become underscores");
    Check(caller::SanitizeFileName("") == "candidate", "an empty name becomes candidate");
    Check(caller::SanitizeFileName("OK_name-9") == "OK_name-9", "a safe name is kept");
}

void TestOriginalSurvivesCallerAndAgentPath() {
    // The same bytes give the same files by the two entrances: the caller's layout with the transaction name "capture" is the
    // layout of the agent's.
    const std::vector<unsigned char> jpeg = FakeJpeg(300, 0x66);
    TempSandbox box;
    const fs::path caller_run = box.Child("caller-run");
    const std::vector<Candidate> candidates{Candidate{"camera-original.jpg", jpeg, true}};
    const PersistOutcome by_caller = caller::PersistOriginalExactlyOne(
        caller_run, "capture", "CAM-A", candidates, std::nullopt, {}, {}, {});

    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    const PersistOutcome by_agent = PersistOriginalExactlyOne(run, Name("CAM-A"), {CaptureCandidate{jpeg}}, CaptureDeadline(), {});

    Check(by_caller.success && by_agent.success, "both entrances keep the original");
    Check(by_caller.sha256 == by_agent.sha256 && by_caller.bytes == by_agent.bytes, "both entrances report the same size and digest");
    Check(ReadAll(by_caller.path) == ReadAll(by_agent.path), "both entrances write the same bytes");
    Check(by_caller.path.lexically_relative(caller_run) == by_agent.path.lexically_relative(run.Path()),
        "both entrances use the same layout below the run folder");
}

// ---------------------------------------------------------------------------------------------------------------------------
// (a) A path that leaves the root is refused by the functions themselves, with no caller in between

struct Outcome {
    bool threw{false};
    bool record_store_error{false};
    std::string text;
};

Outcome Try(const std::function<void()>& action) {
    Outcome outcome;
    try {
        action();
    } catch (const RecordStoreError& error) {
        outcome.threw = true;
        outcome.record_store_error = true;
        outcome.text = error.what();
    } catch (const std::exception& error) {
        outcome.threw = true;
        outcome.text = error.what();
    } catch (...) {
        outcome.threw = true;
    }
    return outcome;
}

bool Contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

void TestEscapeIsRefused() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    MakeAllParts(run);
    const fs::path box = fixture.Box().Root();
    const fs::path r = root.Path();
    const auto before = Snapshot(box);
    const std::vector<unsigned char> jpeg = FakeJpeg(40, 0x77);
    const std::vector<unsigned char> garbage = Bytes("zz");

    // A drive that is not the one of the test folder.
    const wchar_t test_drive = static_cast<wchar_t>(::towupper(r.native()[0]));
    const wchar_t other_drive = test_drive == L'Q' ? L'R' : L'Q';
    const fs::path other_volume(std::wstring(1, other_drive) + L":\\record-store-escape-probe");

    const std::vector<std::pair<std::string, fs::path>> escapes{
        {"one level above the root", r / ".." / "x"},
        {"two levels above the root", r / "pairs" / ".." / ".." / "y"},
        {"a folder next to the root", r / ".." / "operator-wpd-copy"},
        {"the folder above the root", r / ".."},
        {"another volume", other_volume},
    };
    for (const auto& [name, target] : escapes) {
        const Outcome prepared = Try([&] { caller::PrepareReparseFreeDirectory(r, target); });
        Check(prepared.threw, "PrepareReparseFreeDirectory refuses " + name);
        Check(Contains(prepared.text, "escaped its trusted run root"), "PrepareReparseFreeDirectory says it escaped: " + name);

        const Outcome exclusive = Try([&] { detail::CreateDirectoryExclusive(r, target); });
        Check(exclusive.record_store_error, "CreateDirectoryExclusive refuses " + name + " as a RecordStoreError");
        const Outcome required = Try([&] { detail::RequireReparseFreeDirectory(r, target); });
        Check(required.record_store_error, "RequireReparseFreeDirectory refuses " + name + " as a RecordStoreError");
        Check(Snapshot(box) == before, "nothing is made anywhere after the refusals: " + name);
    }

    // A transaction or an alias that climbs out of the run folder, by the function that keeps an original.
    struct Names {
        const char* label;
        const char* transaction;
        const char* alias;
        bool valid_candidate;
        bool expired;
    };
    const std::vector<Names> names{
        {"transaction ..", "..", "CAM-A", true, false},
        {"alias climbing out of capture", "capture", "..\\..\\x", true, false},
        {"transaction climbing out", "..\\..", "x", true, false},
        {"quarantine alias climbing out", "capture", "..\\..\\..\\x", false, false},
        {"quarantine transaction climbing out", "..\\..", "x", false, false},
        {"expired deadline, alias climbing out of quarantine", "capture", "..\\..\\..\\x", true, true},
    };
    for (const Names& entry : names) {
        const std::vector<Candidate> candidates{Candidate{"camera-original.jpg", entry.valid_candidate ? jpeg : garbage, true}};
        const std::optional<Clock::time_point> deadline = entry.expired
            ? std::optional<Clock::time_point>(Clock::now() - std::chrono::seconds(1))
            : std::nullopt;
        const Outcome outcome = Try([&] {
            (void)caller::PersistOriginalExactlyOne(run.Path(), entry.transaction, entry.alias, candidates, deadline, {}, {}, {});
        });
        Check(outcome.threw, std::string("PersistOriginalExactlyOne refuses ") + entry.label);
        Check(Contains(outcome.text, "escaped its trusted run root"), std::string("PersistOriginalExactlyOne says it escaped: ") + entry.label);
        Check(Snapshot(box) == before, std::string("nothing is made anywhere after the refusal: ") + entry.label);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------
// The text of a failure holds no path and does not change from one folder to the next

std::string FailureText(const std::function<void(const TrustedRecordRoot&, const RecordRun&, const fs::path& box)>& make_failure,
    bool& threw_record_store_error, bool& path_found) {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    std::string text;
    threw_record_store_error = false;
    try {
        make_failure(root, run, fixture.Box().Root());
    } catch (const RecordStoreError& error) {
        threw_record_store_error = true;
        text = error.what();
    } catch (...) {
    }
    path_found = Contains(text, fixture.Box().Root().string()) || Contains(text, "Users") || Contains(text, ":\\");
    return text;
}

void TestFailureTextHasNoPath() {
    const std::optional<SafeName> none;
    const std::vector<unsigned char> jpeg = FakeJpeg(40, 0x88);
    struct Failure {
        const char* label;
        std::function<void(const TrustedRecordRoot&, const RecordRun&, const fs::path&)> make;
    };
    const std::vector<Failure> failures_to_make{
        {"a file where the capture folder should be (CreateRunPart)", [&](const TrustedRecordRoot&, const RecordRun& run, const fs::path&) {
            PlaceFile(run.Path() / "capture", "x");
            CreateRunPart(run, RunPart::capture, Name("CAM-A"));
        }},
        {"a file where the capture folder should be (PersistOriginalExactlyOne)", [&](const TrustedRecordRoot&, const RecordRun& run, const fs::path&) {
            PlaceFile(run.Path() / "capture", "x");
            const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
            (void)PersistOriginalExactlyOne(run, Name("CAM-A"), candidates, CaptureDeadline(), {});
        }},
        {"a file where the state folder should be (WriteRunFileExclusive)", [&](const TrustedRecordRoot&, const RecordRun& run, const fs::path&) {
            PlaceFile(run.Path() / "state", "x");
            WriteRunFileExclusive(run, RunPart::state, none, Name("0001-x"), FileSuffix::json, Bytes("a"));
        }},
        {"a file where the transport folder should be (OpenExclusiveStream)", [&](const TrustedRecordRoot&, const RecordRun& run, const fs::path&) {
            PlaceFile(run.Path() / "transport", "x");
            (void)OpenExclusiveStream(run, RunPart::transport, none, Name("CAM-A"), FileSuffix::jpg_partial);
        }},
        {"a run that exists (CreateExclusive)", [&](const TrustedRecordRoot& root, const RecordRun&, const fs::path&) {
            (void)RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
        }},
        {"a root that is a file (EnsureRootFolders)", [&](const TrustedRecordRoot& root, const RecordRun&, const fs::path&) {
            fs::remove_all(root.Path());
            PlaceFile(root.Path(), "x");
            (void)EnsureRootFolders(root);
        }},
    };
    for (const Failure& failure : failures_to_make) {
        bool first_is_record_store_error = false;
        bool first_has_path = true;
        const std::string first = FailureText(failure.make, first_is_record_store_error, first_has_path);
        bool second_is_record_store_error = false;
        bool second_has_path = true;
        const std::string second = FailureText(failure.make, second_is_record_store_error, second_has_path);
        const std::string label = failure.label;
        Check(first_is_record_store_error && second_is_record_store_error, "a RecordStoreError: " + label);
        Check(!first_has_path && !second_has_path, "the text holds no path: " + label);
        Check(!first.empty() && first == second, "the text is the same in another folder: " + label);
    }
    // The operating system's code is kept as a number.
    bool is_error = false;
    bool has_path = true;
    const std::string exists_text = FailureText([](const TrustedRecordRoot& root, const RecordRun&, const fs::path&) {
        (void)RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    }, is_error, has_path);
    Check(Contains(exists_text, "183"), "the error code of the system is in the text as a number");
}

// ---------------------------------------------------------------------------------------------------------------------------
// The stream and the state callback keep the promise of the header

struct CallerFailure {
    int number;
};

void TestStreamAndCallbackFailures() {
    RecordFixture fixture;
    const TrustedRecordRoot root = fixture.Root();
    (void)EnsureRootFolders(root);
    const RecordRun run = RecordRun::CreateExclusive(root, Id("run-1700000000000-1"));
    MakeAllParts(run);
    const std::optional<SafeName> none;

    // A write that the operating system refuses (a buffer that cannot be read) comes out as a RecordStoreError with the code as a
    // number and no path. The stream is closed when it goes out of scope.
    {
        auto stream = OpenExclusiveStream(run, RunPart::transport, none, Name("CAM-A"), FileSuffix::jpg_partial);
        const auto* unreadable = reinterpret_cast<const unsigned char*>(static_cast<std::uintptr_t>(0x10));
        const Outcome write = Try([&] { stream->Write(std::span<const unsigned char>(unreadable, 4)); });
        Check(write.record_store_error, "a refused write is a RecordStoreError");
        Check(Contains(write.text, "error code"), "a refused write keeps the code of the system as a number");
        Check(!Contains(write.text, fixture.Box().Root().string()), "a refused write holds no path");
    }

    // What the state callback throws is not a failure of the place: it comes out as it was thrown.
    const SafeName alias = Name("CAM-A");
    const std::vector<CaptureCandidate> none_found;
    {
        std::string seen;
        const StateCallback throws_runtime_error = [&](std::string_view state, std::string_view) {
            seen = std::string(state);
            throw std::runtime_error("callback failed");
        };
        const Outcome outcome = Try([&] { (void)PersistOriginalExactlyOne(run, alias, none_found, CaptureDeadline(), throws_runtime_error); });
        Check(outcome.threw && !outcome.record_store_error, "a runtime error of the callback is not turned into a RecordStoreError");
        Check(outcome.text == "callback failed", "the text of the callback's runtime error is kept");
        Check(seen == "Quarantined", "the callback was called at the state of the store");
    }
    {
        const StateCallback throws_transport_error = [](std::string_view, std::string_view) {
            throw a0::phase0::TransportError("callback_category", "callback transport failure");
        };
        bool kept = false;
        try {
            (void)PersistOriginalExactlyOne(run, alias, none_found, CaptureDeadline(), throws_transport_error);
        } catch (const a0::phase0::TransportError& error) {
            kept = error.Category() == "callback_category";
        } catch (...) {
        }
        Check(kept, "a TransportError of the callback keeps its type and its category");
    }
    {
        const StateCallback throws_other = [](std::string_view, std::string_view) { throw CallerFailure{7}; };
        int number = 0;
        try {
            (void)PersistOriginalExactlyOne(run, alias, none_found, CaptureDeadline(), throws_other);
        } catch (const CallerFailure& failure) {
            number = failure.number;
        } catch (...) {
        }
        Check(number == 7, "an exception of any other type from the callback passes through");
    }
    // A failure of the place is still a RecordStoreError when a callback is given.
    {
        const RecordRun obstructed = RecordRun::CreateExclusive(root, Id("run-1700000000000-2"));
        PlaceFile(obstructed.Path() / "capture", "x");
        const std::vector<unsigned char> jpeg = FakeJpeg(40, 0x99);
        const std::vector<CaptureCandidate> candidates{CaptureCandidate{jpeg, true}};
        const StateCallback quiet = [](std::string_view, std::string_view) {};
        Check(ThrowsAs<RecordStoreError>([&] { (void)PersistOriginalExactlyOne(obstructed, alias, candidates, CaptureDeadline(), quiet); }),
            "a failure of the place is a RecordStoreError when a callback is given");
    }
}

void RunTest(const char* name, void (*test)()) {
    try {
        test();
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "FAIL: " << name << " stopped with an exception: " << error.what() << '\n';
    } catch (...) {
        ++failures;
        std::cerr << "FAIL: " << name << " stopped with an unknown exception\n";
    }
}

} // namespace

int main() {
    RunTest("TestNameShapes", TestNameShapes);
    RunTest("TestRootAndRunBasics", TestRootAndRunBasics);
    RunTest("TestRunIsExclusive", TestRunIsExclusive);
    RunTest("TestEscapeIsRefused", TestEscapeIsRefused);
    RunTest("TestFailureTextHasNoPath", TestFailureTextHasNoPath);
    RunTest("TestStreamAndCallbackFailures", TestStreamAndCallbackFailures);
    RunTest("TestPartsAndFiles", TestPartsAndFiles);
    RunTest("TestRecalibrationParts", TestRecalibrationParts);
    RunTest("TestRevisionReviewFolders", TestRevisionReviewFolders);
    RunTest("TestRecalibrationLengths", TestRecalibrationLengths);
    RunTest("TestPersistOutcomes", TestPersistOutcomes);
    RunTest("TestTransportGoesAfterAVerifiedOriginal", TestTransportGoesAfterAVerifiedOriginal);
    RunTest("TestTransportStaysWhenAnythingDiffers", TestTransportStaysWhenAnythingDiffers);
    RunTest("TestTransportIsNotReachedThroughALink", TestTransportIsNotReachedThroughALink);
    RunTest("TestFreeRoomOfTheRecords", TestFreeRoomOfTheRecords);
    RunTest("TestTakenNames", TestTakenNames);
    RunTest("TestJunctionAtEveryStep", TestJunctionAtEveryStep);
    RunTest("TestJunctionAtEveryFolderOfTheOtherPlaces", TestJunctionAtEveryFolderOfTheOtherPlaces);
    RunTest("TestHoldStore", TestHoldStore);
    RunTest("TestHoldStoreJunctions", TestHoldStoreJunctions);
    RunTest("TestRootChecks", TestRootChecks);
    RunTest("TestLengths", TestLengths);
    RunTest("TestSettingsTypes", TestSettingsTypes);
    RunTest("TestSettingsRoot", TestSettingsRoot);
    RunTest("TestSettingsRevision", TestSettingsRevision);
    RunTest("TestSettingsProfile", TestSettingsProfile);
    RunTest("TestSettingsMark", TestSettingsMark);
    RunTest("TestSettingsOnlyThreePlaces", TestSettingsOnlyThreePlaces);
    RunTest("TestSettingsLengths", TestSettingsLengths);
    RunTest("TestDeadlineAtEveryCheck", TestDeadlineAtEveryCheck);
    RunTest("TestPublishWithoutReplace", TestPublishWithoutReplace);
    RunTest("TestJpegChecks", TestJpegChecks);
    RunTest("TestSanitizedNames", TestSanitizedNames);
    RunTest("TestOriginalSurvivesCallerAndAgentPath", TestOriginalSurvivesCallerAndAgentPath);
    std::cout << "record store contracts: " << checks << " checks, " << failures << " failed, 0 skipped\n";
    return failures == 0 ? 0 : 1;
}
