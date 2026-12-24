// Contracts of the diagnostic file of the camera agent (src/phase0/record_store/agent_diagnostics.cpp, agent_records.hpp: "Diagnostic lines").
//
// Like record_store_contract_tests.cpp, this program links the store and the test answers for the root check, so a capture records root is
// made inside a temporary folder and no file outside that folder is touched. The real known folder is never opened. A directory junction
// is made without special rights; when one cannot be made the test fails (it is never skipped).
//
// The file is held open while a DiagnosticFile or a DiagnosticLogSink lives (the store's exclusive stream), and another handle may open it
// for reading only: a test can read a file while the object that writes it lives, and no other handle can open it for writing or deleting.
//
// The product never removes a file of the folder: a test that needs room makes it itself (a file that the test placed, in a folder of the
// test's own), and every other test checks that nothing of what it placed or what the folder held has gone or changed.

#include "a0/phase0/record_store/agent_records.hpp"
#include "record_root_test_seam.hpp"

#include <Windows.h>
#include <winioctl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

using namespace a0::phase0::record_store;
namespace seam = a0::phase0::record_store::test_seam;
namespace fs = std::filesystem;
using SystemClock = std::chrono::system_clock;

int checks = 0;
int failures = 0;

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

class TempSandbox final {
public:
    TempSandbox() {
        static std::atomic<unsigned long long> sequence{};
        parent_ = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root_ = parent_ / ("a0-diag-" + std::to_string(stamp) + "-" + std::to_string(++sequence));
        if (root_.parent_path() != parent_ || root_.filename().empty()) throw std::runtime_error("test sandbox path escaped temporary parent");
        fs::create_directory(root_);
    }
    ~TempSandbox() {
        const fs::path normalized = fs::absolute(root_).lexically_normal();
        if (normalized.parent_path() != parent_ || normalized.filename().empty()) return;
        std::error_code ignored;
        fs::remove_all(normalized, ignored);
    }
    TempSandbox(const TempSandbox&) = delete;
    TempSandbox& operator=(const TempSandbox&) = delete;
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

// A directory junction made without special rights. The target does not have to exist.
class ScopedDirectoryJunction final {
public:
    ScopedDirectoryJunction(const fs::path& link, const fs::path& target) : link_(link) {
        if (!CreateDirectoryW(link_.c_str(), nullptr)) throw std::runtime_error("junction fixture directory could not be created");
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
        auto* print_buffer = reinterpret_cast<wchar_t*>(buffer.data() + sizeof(MountPointReparseBufferHeader) + header->print_name_offset);
        CopyMemory(print_buffer, print_name.data(), print_bytes);
        DWORD bytes_returned = 0;
        const BOOL created = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, 0,
            &bytes_returned, nullptr);
        (void)CloseHandle(handle);
        if (!created) {
            (void)RemoveDirectoryW(link_.c_str());
            throw std::runtime_error("junction fixture could not be established");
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

bool Exists(const fs::path& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

void PlaceFile(const fs::path& path, std::string_view text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::vector<std::string> ReadLines(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line)) lines.push_back(line);
    return lines;
}

std::string ReadAll(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

// The names in a folder that have the exact shape of the diagnostic files (1 to 13 digits, a dash, 1 to 10 digits), oldest first (by the
// numbers in the name). Plain files only.
std::vector<fs::path> OwnFiles(const fs::path& folder) {
    std::vector<std::pair<std::pair<unsigned long long, unsigned long long>, fs::path>> found;
    std::error_code error;
    for (fs::directory_iterator iterator(folder, error), end; !error && iterator != end; iterator.increment(error)) {
        const std::string name = iterator->path().filename().string();
        if (name.rfind("diag-", 0) != 0 || name.size() < 12 || name.substr(name.size() - 4) != ".log") continue;
        const std::string body = name.substr(5, name.size() - 9);
        const auto dash = body.find('-');
        if (dash == std::string::npos) continue;
        const std::string milliseconds = body.substr(0, dash);
        const std::string sequence = body.substr(dash + 1);
        const auto digits = [](const std::string& text, std::size_t most) {
            return !text.empty() && text.size() <= most && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
        };
        if (!digits(milliseconds, 13) || !digits(sequence, 10)) continue;
        std::error_code kind;
        if (!iterator->is_regular_file(kind) || kind) continue;
        found.push_back({{std::stoull(milliseconds), std::stoull(sequence)}, iterator->path()});
    }
    std::sort(found.begin(), found.end());
    std::vector<fs::path> result;
    for (const auto& entry : found) result.push_back(entry.second);
    return result;
}

// Every path under a folder, with the size of every file.
std::map<std::string, std::uintmax_t> Snapshot(const fs::path& directory, std::string_view skip_top) {
    std::map<std::string, std::uintmax_t> result;
    std::error_code error;
    for (fs::recursive_directory_iterator iterator(directory, error), end; !error && iterator != end; iterator.increment(error)) {
        const std::string relative = iterator->path().lexically_relative(directory).generic_string();
        if (!skip_top.empty() && (relative == skip_top || relative.rfind(std::string(skip_top) + "/", 0) == 0)) continue;
        std::error_code type_error;
        result[relative] = iterator->is_directory(type_error) ? 0U : iterator->file_size(type_error) + 1U;
    }
    return result;
}

SystemClock::time_point At(int plus_seconds = 0) {
    using namespace std::chrono;
    return time_point_cast<SystemClock::duration>(sys_days{year{2026} / December / 21} + hours{5} + minutes{12} + seconds{33} + milliseconds{123}) +
        seconds{plus_seconds};
}

// <known folder>\A0CameraStitcher\operator-wpd inside a temporary folder. The root is made only when a test asks.
class Fixture final {
public:
    Fixture() : base_(box_.Child("A0CameraStitcher")) {
        seam::SetKnownFolderBase(base_);
        seam::SetDriveType(3);
    }
    [[nodiscard]] TrustedRecordRoot Root() const { return TrustedRecordRoot::ForKnownFolder(); }
    void MakeRoot() const { (void)EnsureRootFolders(Root()); }
    [[nodiscard]] fs::path RootPath() const { return Root().Path(); }
    [[nodiscard]] fs::path Diagnostics() const { return RootPath() / "diagnostics"; }
    [[nodiscard]] const TempSandbox& Box() const noexcept { return box_; }

private:
    TempSandbox box_;
    fs::path base_;
};

// A line made of words of 'g' (not a run of hexadecimal letters) with exactly `total` characters.
std::string Words(std::size_t total) {
    std::string line;
    while (line.size() < total) {
        if (!line.empty()) line.push_back(' ');
        line.append(std::min<std::size_t>(40, total - line.size()), 'g');
    }
    return line;
}

// ---------------------------------------------------------------------------------------------------------------------------

void TestConstants() {
    static_assert(kDiagnosticLineMaxChars == 200);
    static_assert(kDiagnosticFileMaxBytes == 256U * 1024U);
    static_assert(kDiagnosticFilesMax == 256);
    static_assert(kDiagnosticPendingMaxLines == 64);
    static_assert(kDiagnosticQueueMaxLines == 256);
    static_assert(!std::is_copy_constructible_v<DiagnosticFile>);
    static_assert(!std::is_copy_constructible_v<DiagnosticLogSink>);
    static_assert(!std::is_constructible_v<DiagnosticFile, std::filesystem::path>);
    static_assert(!std::is_constructible_v<DiagnosticLogSink, std::filesystem::path>);
    static_assert(noexcept(IsDiagnosticLine(std::string_view{})));
    static_assert(noexcept(IsKeptDiagnosticLine(std::string_view{})));
    Check(true, "constants");
}

void TestShapeAccepted() {
    const std::vector<std::string> accepted{
        "capture_pair stage=request outcome=accepted",
        "capture_pair stage=request outcome=refused reason=one_camera_target",
        "capture_pair settings_close_live_start=withheld reason=previous-session-ending",
        "capture_pair live_restart=dropped reason=nothing_kept",
        "capture_pair stage=finish outcome=failed reason=write_failed",
        "CAM-A failure code=101 step=open hr=0x80070005",
        "CAM-B transport_close_complete=1 hr=0x0",
        "CAM-B control_settled=1 mtp=0x2001",
        "CAM-A start_ready=0x0",
        "inventory registered=2 bound=2 SDK=0",
        "result_preview_ms load_ms=123 level_ms=45 plan_ms=6 region_ms=7 encode_ms=89 threads=4 held_mb=512",
        "live_start_failed=bodies reason=none-found",
        "lease=acquired",
        "serve_end=parent_ended",
        "log_line_withheld=1",
        "diagnostic_log opened=1",
        "diagnostic_log refused=3 unwritten=0",
        "capture_live_restart=1",
        "capture_pair stage=hold outcome=kept notice_code=0x4009",
        "CAM-A notice_code=0x1",
        "CAM-B notice_code=0xffff",
        "CAM-A shutdown_both_stops_attempted=1",
        "CAM-A camera_live_view_ended=1 cause_confirmed=0",
        "a",
        "a b c d e f g h i j k l m n o p",
        "count=0 count=999999",
        Words(200),
    };
    for (const auto& line : accepted) Check(IsDiagnosticLine(line), "a fixed line is accepted: " + line);
}

void TestShapeRefused() {
    const std::vector<std::pair<std::string, std::string>> refused{
        {"empty", ""},
        {"a newline inside", std::string("capture_pair stage=a\nstage=b")},
        {"a newline at the end", std::string("capture_pair stage=a\n")},
        {"a carriage return", std::string("capture_pair\rstage=a")},
        {"a tab", std::string("capture_pair\tstage=a")},
        {"a control character", std::string("capture_pair stage=a\x01")},
        {"a delete character", std::string("capture_pair stage=a\x7f")},
        {"a double space", "capture_pair  stage=a"},
        {"a leading space", " capture_pair"},
        {"a trailing space", "capture_pair "},
        {"too long (201)", Words(201)},
        {"17 words", "a b c d e f g h i j k l m n o p q"},
        {"a backslash", "capture_pair stage=a\\b"},
        {"a path with a drive", "capture_pair folder=C:\\Users\\someone\\x"},
        {"a path value", "capture_pair reason=C:\\Users\\someone\\x"},
        {"a colon and a backslash", "capture_pair reason=a:\\b"},
        {"a slash", "capture_pair reason=a/b"},
        {"a share path", "capture_pair reason=\\\\host\\share"},
        {"a point in a value", "capture_pair reason=a.b"},
        {"a decimal number", "CAM-A elapsed_seconds=12.5"},
        {"a quote", "capture_pair reason=\"a\""},
        {"a non-ASCII character", "capture_pair reason=\xc3\xa9"},
        {"a device identifier", "CAM-A reason=USB\\VID_04B0&PID_0412\\SERIAL"},
        {"a braced identifier", "capture_pair reason={1234}"},
        {"a second equals sign", "capture_pair key=value=x"},
        {"a key that starts with a digit", "capture_pair 1x=2"},
        {"a one letter key", "capture_pair S=12"},
        {"a capital word", "STOP"},
        {"a lower case alias", "cam-a failure"},
        {"an unknown alias", "CAM-E failure"},
        {"a long alias", "CAM-AB failure"},
        {"a serial key", "capture_pair serial=123456"},
        {"a key with serial", "capture_pair camera_serial=abc"},
        {"a digest key", "capture_pair digest=abc"},
        {"a sha key", "capture_pair sha256=123"},
        {"a hash key", "capture_pair hash=abc"},
        {"a label key", "capture_pair label=abc"},
        {"a path key", "capture_pair path=abc"},
        {"a folder key", "capture_pair folder=abc"},
        {"a value key", "capture_pair value=3"},
        {"a map key", "capture_pair live_view_map=3"},
        {"a tilt key", "capture_pair tilt_a=3"},
        {"a tilt word inside a key that is a failure flag (the line that the mat tilt thread logs is not written)", "mat_tilt_thread_failed=1"},
        {"a seam key", "capture_pair seam_max=3"},
        {"an offset key", "capture_pair offset=3"},
        {"an angle key", "capture_pair angle=3"},
        {"a letters and digits value", "capture_pair tag=a1b2c3d4"},
        {"a hexadecimal letters value", "capture_pair tag=deadbeef"},
        {"a hexadecimal value of a key that is not a code", "CAM-A property=0x5004"},
        {"a hexadecimal value too long", "CAM-A hr=0x123456789"},
        {"a hexadecimal value in capitals", "CAM-A hr=0xABC"},
        {"a hexadecimal value of nothing", "CAM-A hr=0x"},
        {"a notice code of 5 digits", "capture_pair notice_code=0x12345"},
        {"a notice code of nothing", "capture_pair notice_code=0x"},
        {"a notice code with a capital prefix", "capture_pair notice_code=0X4009"},
        {"a notice code in capitals", "capture_pair notice_code=0x40AB"},
        {"a notice code that is not hexadecimal", "capture_pair notice_code=0x40g9"},
        {"a hexadecimal value of a key like notice_code", "capture_pair notice=0x4009"},
        {"a hexadecimal value of a longer key", "capture_pair notice_codes=0x4009"},
        {"a number of 7 digits", "capture_pair count=1234567"},
        {"a number with a leading zero", "capture_pair count=007"},
        {"a negative number", "capture_pair count=-5"},
        {"a sign", "capture_pair count=+5"},
        {"an empty value", "capture_pair reason="},
        {"an empty key", "=value"},
        {"a digit in a bare word", "capture_pair a1"},
        {"a bare number", "capture_pair 12"},
        {"a word of 41 letters", std::string(41, 'g')},
        {"a key of 41 characters", std::string(41, 'k') + "=1"},
        // The list of words that the key "reasons" alone may hold (#467): every part has the shape of a word, and nothing else is joined by ','.
        {"a comma in the value of another key", "capture_pair reason=a,b"},
        {"a list of words under a key that only looks like the list key", "capture_pair reasons_list=a,b"},
        {"a list that ends with a comma", "live_estimate_refused reasons=a, source=auto-start"},
        {"a list that starts with a comma", "live_estimate_refused reasons=,a source=auto-start"},
        {"an empty part of a list", "live_estimate_refused reasons=a,,b source=auto-start"},
        {"a part of a list with a digit", "live_estimate_refused reasons=a,b1 source=auto-start"},
        {"a part of a list that is a path", "live_estimate_refused reasons=a,b/c source=auto-start"},
        {"a part of a list with a capital", "live_estimate_refused reasons=a,B source=auto-start"},
        {"a part of a list that is a number", "live_estimate_refused reasons=a,12 source=auto-start"},
        {"a part of a list that is an alias", "live_estimate_refused reasons=a,CAM-A source=auto-start"},
        {"a list of nine words", "live_estimate_refused reasons=a,b,c,d,e,f,g,h,i source=auto-start"},
    };
    for (const auto& [label, line] : refused) Check(!IsDiagnosticLine(line), "a line is refused: " + label);
    Check(IsDiagnosticLine("live_estimate_refused reasons=a,b,c,d,e,f,g,h source=auto-start"), "a list of eight words is accepted for the key reasons");
    Check(IsDiagnosticLine("live_estimate_refused reasons=too-dark source=manual"), "one word is accepted for the key reasons");
    // The same words with a plain value are accepted, so the refusals above are about the one thing each names.
    Check(IsDiagnosticLine("capture_pair count=999999"), "six digits are accepted");
    Check(IsDiagnosticLine(std::string(40, 'g')), "a word of 40 letters is accepted");
    Check(IsDiagnosticLine(std::string(40, 'k') + "=1"), "a key of 40 characters is accepted");
    Check(IsDiagnosticLine("CAM-A hr=0x12345678"), "eight hexadecimal digits are accepted for a result code");
    Check(IsDiagnosticLine("capture_pair notice_code=0x4009"), "four hexadecimal digits are accepted for a notice code");
    Check(IsDiagnosticLine("capture_pair notice_code=0x1"), "one hexadecimal digit is accepted for a notice code");
    Check(!IsDiagnosticLine("CAM-A hr=0x123456789"), "nine hexadecimal digits are still refused for a result code");
}

// The lines that the camera agent writes, as read from its sources (read from them, not run: no agent was started): each of them has a head that
// is on the list. The lines under it have the shape of a fixed line but a head that is not, or no head, and are not kept.
void TestKeptHeads() {
    const std::vector<std::string> kept{
        "lease=acquired",
        "lease=kept_until_exit",
        "serve_end=parent_ended",
        "refused=parent",
        "failed=lease category=abandoned",
        "agent_shutdown=begin",
        "agent_peer_refused=pipe",
        "agent_session_fault=tick",
        "agent_answer_lost=send",
        "capture_pair stage=request outcome=accepted",
        "capture_pair stage=original camera=CAM-A outcome=saved",
        "capture_pair stage=hold outcome=kept notice_code=0x4009",
        "capture_pair settings_close_live_start=withheld reason=previous-session-ending",
        "capture_pair live_restart=none reason=nothing_kept",
        "inventory registered=2 bound=2 SDK=0",
        "inventory_refused registered=2 d810=1 unreadable=0 SDK=0",
        "live_start_failed=bodies reason=none-found",
        "live_start_cancelled=1",
        "live_stop_requested=1",
        "live_failure_acknowledged=1",
        "live_session_finished closed=1 failed=0",
        "live_session_abandoned=1",
        "CAM-A failure code=101 step=open hr=0x80070005",
        "CAM-B thread_failure code=1",
        "CAM-B stop_failure code=0",
        "CAM-A close_failure code=0",
        "CAM-A close failed",
        "CAM-A start_ready=0x0",
        "CAM-B control_settled=1 mtp=0x2001",
        "CAM-A start_interrupted_by_stop=1",
        "CAM-A camera_live_view_ended=1 cause_confirmed=0",
        "CAM-A communication_device_unavailable=1 cause_confirmed=0",
        "CAM-A communication_session_unavailable=1 cause_confirmed=0",
        "CAM-A transfer_error=3 received=0",
        "CAM-A transport_open_begin=1",
        "CAM-A transport_open_complete=1",
        "CAM-B transport_close_begin=1",
        "CAM-B transport_close_complete=1 hr=0x0",
        "CAM-B transport_cancel_begin=1",
        "CAM-B transport_cancel_complete=1 hr=0x0",
        "CAM-A shutdown_transfers_drained=1",
        "CAM-A shutdown_both_stops_attempted=1",
        "CAM-A peer_camera_end_observation_begin=1 scheduling_grace_ms=2000 original_stop_deadline=1",
        "CAM-A peer_camera_end_live_off_observed=1 stop_commands=0",
        "CAM-A peer_camera_end_observation_failed code=0",
        "live_estimate_refused reasons=none source=fixed-condition",
        "live_estimate_refused reasons=too-dark source=auto-start",
        "live_estimate_refused reasons=unique-blocks,coarse-ambiguous source=auto-button",
        "live_estimate_placed ask=start source=auto-start",
        "live_estimate_placed ask=condition-changed source=auto-start",
        "live_estimate_placed ask=button source=auto-button",
        "live_estimate_press result=accepted",
        "live_estimate_press result=busy",
        "live_estimate_press result=capturing",
        "live_estimate_press result=disabled",
        "live_estimate_dropped reason=capture",
        "remake_basis refused reason=placement_differs",
        "recalibration_phase=mat_pair",
        "recalibration_press_refused=no-shot",
        "recalibration_shot_ignored=1",
        "recalibration_mat_pair_outdated=1",
        "recalibration_job_started=1",
        "recalibration_job_finished=1 verdict=usable",
        "recalibration_confirmed=0 reason=write-failed",
        "recalibration_decided_composite condition_reread=0",
        "recalibration_composed=0",
        "diagnostic_log opened=1",
        "diagnostic_log refused=3 unwritten=0",
    };
    for (const auto& line : kept) {
        Check(IsDiagnosticLine(line), "a line of the list has the shape: " + line);
        Check(IsKeptDiagnosticLine(line), "a line of the list is kept: " + line);
    }
    // A fixed shape is not enough: the head decides. These lines are refused whatever else they say.
    const std::vector<std::pair<std::string, std::string>> not_kept{
        {"a line of a drawing preview", "result_preview_ms load_ms=123 level_ms=45 plan_ms=6 region_ms=7 encode_ms=89 threads=4 held_mb=512"},
        {"the replacement of a withheld line", "log_line_withheld=1"},
        {"a head that looks like a frame line", "live_frame count=5"},
        {"a head that is a tick", "tick count=1"},
        {"a bare word", "a"},
        {"a key as the first word", "count=1 capture_pair"},
        {"an alias alone", "CAM-A"},
        {"two aliases", "CAM-A CAM-B failure"},
        {"a head that is longer than a head of the list", "capture_pairs stage=a"},
        {"a head that starts with one of the list", "xcapture_pair stage=a"},
        {"a head that is a part of one of the list", "capture stage=a"},
        {"a head of a worker line that is not on the list", "CAM-A level_header_words"},
        {"a recalibration line of the job", "recalibration_stage name=mat"},
        {"a hexadecimal property line", "CAM-A property"},
    };
    for (const auto& [label, line] : not_kept) {
        Check(IsDiagnosticLine(line), "the line has the shape, so that the head is the only reason: " + label);
        Check(!IsKeptDiagnosticLine(line), "a line whose head is not on the list is not kept: " + label);
    }
    // A head on the list does not make a line of the wrong shape pass. The last one is a line that the dispatcher writes: its value has capital
    // letters, so the shape refuses it, as it does without the list.
    for (const char* line : {"capture_pair folder=a", "capture_pair reason=a/b", "lease=C:\\x", "capture_pair serial=1", "CAM-A failure reason=a.b",
             "agent_press_ledger=control-full press=StopLive remembered=0"})
        Check(!IsKeptDiagnosticLine(line), std::string("a head on the list does not excuse the shape: ") + line);
}

void TestAppendWritesLines() {
    const Fixture fixture;
    fixture.MakeRoot();
    {
        DiagnosticFile file(fixture.Root());
        Check(file.Append("capture_pair stage=request outcome=accepted", At()), "a fixed line is written");
        Check(file.Append("capture_pair stage=finish outcome=failed reason=write_failed", At(1)), "a second line is written");
        const auto counts = file.Counts();
        Check(counts.written == 2 && counts.refused == 0 && counts.unwritten == 0, "the counts say two lines written");
        Check(counts.files_opened == 1, "one file was opened");
    }
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 1, "one file for one run");
    if (files.size() != 1) return;
    const auto lines = ReadLines(files.front());
    Check(lines.size() == 3, "a header and two lines");
    if (lines.size() != 3) return;
    Check(lines[0].size() > 25 && lines[0].substr(lines[0].size() - 24) == " diagnostic_log opened=1" && lines[0].back() != '\r', "the first line says the file was opened");
    Check(lines[1] == "2026-12-21T05:12:33.123Z capture_pair stage=request outcome=accepted", "the line is written with its UTC time: " + lines[1]);
    Check(lines[2] == "2026-12-21T05:12:34.123Z capture_pair stage=finish outcome=failed reason=write_failed", "the second line follows");
    Check(IsDiagnosticLine("diagnostic_log opened=1") && IsDiagnosticLine("diagnostic_log refused=1 unwritten=1"), "the lines that the file writes about itself have the shape");
    // The name has the shape that the count of files goes by.
    const std::string name = files.front().filename().string();
    Check(name.rfind("diag-", 0) == 0 && name.substr(name.size() - 4) == ".log", "the file name has the fixed shape");
}

void TestRefusedLinesAreNotWritten() {
    const Fixture fixture;
    fixture.MakeRoot();
    {
        DiagnosticFile file(fixture.Root());
        const std::vector<std::string> bad{
            std::string("capture_pair stage=a\nstage=b"), "capture_pair folder=C:\\Users\\x", Words(201), "capture_pair reason=a/b",
            "capture_pair serial=123", std::string("capture_pair\x01"), "capture_pair reason=\xc3\xa9", ""};
        for (const auto& line : bad) Check(!file.Append(line, At()), "a refused line is not written");
        Check(file.Counts().refused == bad.size() && file.Counts().written == 0, "the refused lines are only counted");
        Check(!Exists(fixture.Diagnostics()), "refused lines alone make no folder and no file");
        Check(file.Append("capture_pair stage=request", At()), "a fixed line after them is written");
        for (const auto& line : bad) (void)file.Append(line, At(2));
        Check(file.Append("capture_pair stage=finish", At(3)), "and one more");
        file.NoteCounts();
        Check(file.Counts().refused == 2 * bad.size(), "every refusal is counted");
    }
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 1, "one file");
    if (files.size() != 1) return;
    const std::string text = ReadAll(files.front());
    for (const char* leaked : {"Users", "serial", "\\", "/", ":\\", "\xc3\xa9", "\x01"}) Check(text.find(leaked) == std::string::npos, std::string("a refused line left nothing in the file: ") + leaked);
    const auto lines = ReadLines(files.front());
    Check(lines.size() == 4, "header, two lines, the note of the counts, and nothing else");
    if (lines.size() == 4) Check(lines[3].size() > 38 && lines[3].substr(lines[3].size() - 38) == " diagnostic_log refused=16 unwritten=0", "the counts of the refused lines are noted: " + lines[3]);
    for (const auto& line : lines) {
        Check(line.size() > 25 && line[4] == '-' && line[10] == 'T' && line[23] == 'Z' && line[24] == ' ', "every line starts with a UTC time");
        if (line.size() > 25) Check(IsDiagnosticLine(line.substr(25)), "every line of the file has the shape: " + line);
    }
}

// Names that are not the diagnostic file's own name shape, in the folder of the files, and a folder of the exact name shape.
void PlaceDecoys(const fs::path& diagnostics) {
    PlaceFile(diagnostics / "notes.txt", "mine\n");
    PlaceFile(diagnostics / "diag-1-1.log.bak", "mine\n");
    PlaceFile(diagnostics / "diag-x-1.log", "mine\n");
    PlaceFile(diagnostics / "diag-1-1.txt", "mine\n");
    PlaceFile(diagnostics / "Diag-2-2.log", "mine\n");
    PlaceFile(diagnostics / "diag-2-2.LOG", "mine\n");
    PlaceFile(diagnostics / "diag--1.log", "mine\n");
    PlaceFile(diagnostics / "diag-1-.log", "mine\n");
    PlaceFile(diagnostics / "diag-1-1-1.log", "mine\n");
    PlaceFile(diagnostics / "diag-12345678901234-1.log", "mine\n");  // 14 digits: longer than the name that is made
    PlaceFile(diagnostics / "diag-1-12345678901.log", "mine\n");     // 11 digits: longer than the name that is made
    PlaceFile(diagnostics / "Diag-2-2.log.partial", "mine\n");
    fs::create_directory(diagnostics / "diag-7-7.log");
    PlaceFile(diagnostics / "diag-7-7.log" / "diag-8-8.log", "mine\n");
}

// Something that the folder holds, kept in memory so that a change shows: every path with its size, and the text of every file of it.
std::map<std::string, std::string> Contents(const fs::path& directory) {
    std::map<std::string, std::string> result;
    std::error_code error;
    for (fs::recursive_directory_iterator iterator(directory, error), end; !error && iterator != end; iterator.increment(error)) {
        const std::string relative = iterator->path().lexically_relative(directory).generic_string();
        std::error_code type_error;
        result[relative] = iterator->is_regular_file(type_error) ? ReadAll(iterator->path()) : std::string("<not a file>");
    }
    return result;
}

void TestRotationStopsAtTheCapAndRemovesNothing() {
    const Fixture fixture;
    fixture.MakeRoot();
    fs::create_directories(fixture.Diagnostics());
    PlaceFile(fixture.Diagnostics() / "diag-1-1.log", "old\n");
    PlaceDecoys(fixture.Diagnostics());
    const auto before = Contents(fixture.RootPath());
    DiagnosticLimits limits;
    limits.file_max_bytes = 600;
    limits.files_max = 3;
    limits.retry_after = std::chrono::milliseconds{0};
    DiagnosticCounts counts;
    {
        DiagnosticFile file(fixture.Root(), limits);
        for (int number = 1; number <= 60; ++number) (void)file.Append("capture_pair test=rotation seq=" + std::to_string(number), At(number));
        counts = file.Counts();
    }
    Check(counts.files_opened == 2, "the old file and two new ones are the 3 that may stand, and no more is made");
    Check(counts.refused == 0, "every line has a head on the list");
    Check(counts.written > 0 && counts.unwritten > 0, "some lines were written and the rest were dropped");
    Check(counts.written + counts.unwritten == 60, "every line is either written or counted as dropped");
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 3, "3 files of the name shape stand there, no more");
    // Nothing that was there is gone or changed.
    const auto after = Contents(fixture.RootPath());
    std::size_t changed = 0;
    for (const auto& [path, text] : before) {
        const auto found = after.find(path);
        if (found == after.end() || found->second != text) ++changed;
    }
    Check(changed == 0, "nothing that was in the folder is removed or changed");
    Check(after.size() == before.size() + 2, "two files were added and nothing else");
    Check(ReadAll(fixture.Diagnostics() / "diag-1-1.log") == "old\n", "the older file of the name shape is not changed");
    // The lines that were written are the first ones, in order, none missing between them.
    int last = 0;
    bool in_order = true;
    for (const auto& path : files) {
        if (path.filename() == "diag-1-1.log") continue;
        Check(fs::file_size(path) <= limits.file_max_bytes, "a file stays within its limit");
        const auto lines = ReadLines(path);
        Check(!lines.empty() && lines.front().find(" diagnostic_log opened=") != std::string::npos, "every new file starts with its header");
        Check(ReadAll(path).back() == '\n', "a file ends at the end of a line");
        for (const auto& line : lines) {
            const auto at = line.find("test=rotation seq=");
            if (at == std::string::npos) continue;
            const int number = std::stoi(line.substr(at + 18));
            if (number != last + 1) in_order = false;
            last = number;
        }
    }
    Check(in_order && last == static_cast<int>(counts.written), "the kept files hold the first lines in order and none is missing between them");
}

void TestFullFolderOpensNothingAndCountsTheDroppedLines() {
    const Fixture fixture;
    fixture.MakeRoot();
    fs::create_directories(fixture.Diagnostics());
    PlaceFile(fixture.Diagnostics() / "diag-1-1.log", "a\n");
    PlaceFile(fixture.Diagnostics() / "diag-2-2.log", "b\n");
    PlaceFile(fixture.Diagnostics() / "diag-3-3.log", "c\n");
    PlaceDecoys(fixture.Diagnostics());
    const auto before = Contents(fixture.RootPath());
    DiagnosticLimits limits;
    limits.files_max = 3;
    limits.retry_after = std::chrono::milliseconds{0};
    {
        DiagnosticFile file(fixture.Root(), limits);
        for (int number = 1; number <= 5; ++number) {
            bool written = true;
            Check(!Throws([&] { written = file.Append("capture_pair test=full seq=" + std::to_string(number), At(number)); }), "a full folder never throws");
            Check(!written, "a line is not written when the folder holds the most files it may hold");
        }
        auto counts = file.Counts();
        Check(counts.written == 0 && counts.files_opened == 0, "no file was opened and nothing was written");
        Check(counts.unwritten == 5 && counts.refused == 0, "the 5 dropped lines are counted");
        Check(Contents(fixture.RootPath()) == before, "no file was made, and none was removed, moved or changed");
        // A person makes room; the next line is written at once, and the dropped ones are not brought back.
        std::error_code ignored;
        fs::remove(fixture.Diagnostics() / "diag-2-2.log", ignored);
        Check(file.Append("capture_pair test=full seq=6", At(6)), "the next line is written when there is room");
        counts = file.Counts();
        Check(counts.written == 1 && counts.files_opened == 1 && counts.unwritten == 5, "one file was opened for it and the dropped lines stay dropped");
    }
    Check(OwnFiles(fixture.Diagnostics()).size() == 3, "3 files of the name shape stand there again");
    Check(ReadAll(fixture.Diagnostics() / "diag-1-1.log") == "a\n" && ReadAll(fixture.Diagnostics() / "diag-3-3.log") == "c\n",
        "the files that stood there are not changed");
}

void TestFullFolderWithTheSink() {
    const Fixture fixture;
    fixture.MakeRoot();
    fs::create_directories(fixture.Diagnostics());
    PlaceFile(fixture.Diagnostics() / "diag-1-1.log", "a\n");
    PlaceFile(fixture.Diagnostics() / "diag-2-2.log", "b\n");
    const auto before = Contents(fixture.RootPath());
    DiagnosticLimits limits;
    limits.files_max = 2;
    limits.retry_after = std::chrono::milliseconds{0};
    DiagnosticCounts counts;
    {
        DiagnosticLogSink sink(fixture.Root(), limits);
        for (int number = 1; number <= 10; ++number) sink.Submit("capture_pair test=fullsink seq=" + std::to_string(number));
        Check(sink.Flush(std::chrono::seconds(30)), "the queue is emptied when the folder is full");
        counts = sink.Counts();
    }
    Check(counts.written == 0 && counts.files_opened == 0 && counts.unwritten >= 10, "nothing is written and the dropped lines are counted");
    Check(Contents(fixture.RootPath()) == before, "the folder is as it was: no file made, none removed or changed");
}

void TestOnlyPlainFilesOfTheNameShapeInTheFolderAreCounted() {
    const Fixture fixture;
    fixture.MakeRoot();
    fs::create_directories(fixture.Diagnostics() / "nested");
    fs::create_directories(fixture.RootPath() / "holds");
    // The one file that counts.
    PlaceFile(fixture.Diagnostics() / "diag-1-1.log", "own\n");
    PlaceDecoys(fixture.Diagnostics());
    // Names of the shape in other places: a folder inside the diagnostic folder, the root, the holds folder.
    PlaceFile(fixture.Diagnostics() / "nested" / "diag-9-9.log", "mine\n");
    PlaceFile(fixture.RootPath() / "diag-5-5.log", "mine\n");
    PlaceFile(fixture.RootPath() / "holds" / "diag-4-4.log", "mine\n");
    PlaceFile(fixture.RootPath() / "holds" / "diag-4-5.log", "mine\n");
    const fs::path outside = fixture.Box().Child("outside");
    fs::create_directory(outside);
    // A junction of the name shape is a reparse point and not a plain file.
    ScopedDirectoryJunction junction(fixture.Diagnostics() / "diag-6-6.log", outside);
    const auto before = Contents(fixture.RootPath());
    DiagnosticLimits limits;
    limits.file_max_bytes = 256;
    limits.files_max = 3;
    limits.retry_after = std::chrono::milliseconds{0};
    DiagnosticCounts counts;
    {
        DiagnosticFile file(fixture.Root(), limits);
        for (int number = 1; number <= 60; ++number) (void)file.Append("capture_pair test=count seq=" + std::to_string(number), At(number));
        counts = file.Counts();
    }
    // Only diag-1-1.log counted, so two new files were made. If any decoy had counted, fewer would have been.
    Check(counts.files_opened == 2, "only the plain file of the exact name shape counted toward the 3");
    const auto after = Contents(fixture.RootPath());
    std::size_t changed = 0;
    for (const auto& [path, text] : before) {
        const auto found = after.find(path);
        if (found == after.end() || found->second != text) ++changed;
    }
    Check(changed == 0, "no file, folder or link that was there is removed or changed");
    Check(after.size() == before.size() + 2, "two files were added and nothing else");
    Check(fs::is_empty(outside), "nothing reached the target of the junction");
    Check(ReadAll(fixture.RootPath() / "diag-5-5.log") == "mine\n" && ReadAll(fixture.RootPath() / "holds" / "diag-4-4.log") == "mine\n" &&
              ReadAll(fixture.RootPath() / "holds" / "diag-4-5.log") == "mine\n",
        "files of the name shape in the root and in holds are not touched");
}

void TestLinesWhoseHeadIsNotOnTheListAreNotWritten() {
    const Fixture fixture;
    fixture.MakeRoot();
    const std::vector<std::string> unlisted{
        "result_preview_ms load_ms=1 level_ms=2", "log_line_withheld=1", "live_frame count=5", "CAM-A", "CAM-A CAM-B failure",
        "capture_pairs stage=a", "xcapture_pair stage=a", "a", "count=1 capture_pair"};
    {
        DiagnosticFile file(fixture.Root());
        for (const auto& line : unlisted) {
            Check(IsDiagnosticLine(line), "the line has the shape: " + line);
            Check(!file.Append(line, At()), "a line whose head is not on the list is not written: " + line);
        }
        Check(file.Counts().refused == unlisted.size() && file.Counts().written == 0, "they are only counted");
        Check(!Exists(fixture.Diagnostics()), "lines that are not kept make no folder and no file");
        Check(file.Append("capture_pair stage=request", At(1)), "a line of the list after them is written");
    }
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 1, "one file");
    if (files.size() != 1) return;
    const std::string text = ReadAll(files.front());
    for (const char* absent : {"result_preview_ms", "log_line_withheld", "live_frame", "capture_pairs", "xcapture_pair"})
        Check(text.find(absent) == std::string::npos, std::string("a line that is not kept left nothing in the file: ") + absent);
    {
        // The same at the entrance of the sink.
        DiagnosticLogSink sink(fixture.Root());
        for (const auto& line : unlisted) sink.Submit(line);
        Check(sink.Flush(std::chrono::seconds(30)), "flushed");
        Check(sink.Counts().refused == unlisted.size() && sink.Counts().written == 0, "the sink counts them and writes none");
    }
}

void TestLimitsOnlyTighten() {
    const Fixture fixture;
    fixture.MakeRoot();
    DiagnosticLimits limits;
    limits.file_max_bytes = 1;  // below the least, which is 256
    limits.files_max = 0;       // below the least, which is 1
    limits.retry_after = std::chrono::milliseconds{0};
    DiagnosticCounts counts;
    {
        DiagnosticFile file(fixture.Root(), limits);
        for (int number = 1; number <= 30; ++number) (void)file.Append("capture_pair test=tighten seq=" + std::to_string(number), At(number));
        counts = file.Counts();
    }
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 1, "one file may stand when none was asked for, and no second one is made");
    Check(counts.files_opened == 1 && counts.unwritten > 0, "the lines after the first file are dropped and counted");
    for (const auto& path : files) Check(fs::file_size(path) <= 256, "a file is at most 256 bytes when 1 was asked");
}

void TestNoRootNoFolderAndLossIsCounted() {
    const Fixture fixture;
    DiagnosticLimits limits;
    limits.retry_after = std::chrono::milliseconds{0};
    const fs::path root_path = fixture.RootPath();
    {
        DiagnosticFile file(fixture.Root(), limits);
        for (int number = 1; number <= 70; ++number) {
            bool written = true;
            Check(!Throws([&] { written = file.Append("capture_pair test=pending seq=" + std::to_string(number), At(number)); }), "an unwritable place never throws");
            Check(!written, "a line is not written when the root is not there");
        }
        Check(!Exists(root_path), "the root is never made by the diagnostic file");
        auto counts = file.Counts();
        Check(counts.written == 0 && counts.files_opened == 0, "nothing was written");
        Check(counts.unwritten == 6, "70 lines, 64 held: the 6 lost are counted");
        fixture.MakeRoot();
        Check(file.Append("capture_pair test=pending seq=71", At(71)), "the held lines are written when the root appears");
        counts = file.Counts();
        Check(counts.written == 64 && counts.unwritten == 7 && counts.files_opened == 1, "the newest 64 are written and the one more lost is counted");
    }
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 1, "one file");
    if (files.size() != 1) return;
    const auto lines = ReadLines(files.front());
    Check(lines.size() == 65, "header and 64 lines");
    if (lines.size() == 65) {
        Check(lines[1].find("capture_pair test=pending seq=8") != std::string::npos, "the oldest kept line is the 8th: " + lines[1]);
        Check(lines[64].find("capture_pair test=pending seq=71") != std::string::npos, "the newest is the 71st");
    }
}

void TestBlockedFolderIsNotFollowed() {
    {
        // A file where the folder should be.
        const Fixture fixture;
        fixture.MakeRoot();
        PlaceFile(fixture.Diagnostics(), "not a folder");
        DiagnosticLimits limits;
        limits.retry_after = std::chrono::milliseconds{0};
        DiagnosticFile file(fixture.Root(), limits);
        bool written = true;
        Check(!Throws([&] { written = file.Append("capture_pair test=blocked seq=1", At()); }), "a file in the place of the folder: no exception");
        Check(!written, "a file in the place of the folder: nothing is written");
        Check(ReadAll(fixture.Diagnostics()) == "not a folder", "the file in the place of the folder is not changed");
        Check(file.Counts().files_opened == 0, "no file was opened");
        std::error_code ignored;
        fs::remove(fixture.Diagnostics(), ignored);
        Check(file.Append("capture_pair test=blocked seq=2", At(1)), "the next try writes when the place is free");
        Check(file.Counts().written == 2, "the line held before is written with it");
    }
    {
        // A junction in the place of the folder: nothing is written through it.
        const Fixture fixture;
        fixture.MakeRoot();
        const fs::path outside = fixture.Box().Child("outside");
        fs::create_directory(outside);
        ScopedDirectoryJunction junction(fixture.Diagnostics(), outside);
        DiagnosticLimits limits;
        limits.retry_after = std::chrono::milliseconds{0};
        DiagnosticFile file(fixture.Root(), limits);
        bool written = true;
        Check(!Throws([&] { written = file.Append("capture_pair test=blocked seq=1", At()); }), "a junction in the place of the folder: no exception");
        Check(!written, "a junction in the place of the folder: nothing is written");
        Check(fs::is_empty(outside), "nothing reached the target of the junction");
        Check(file.Counts().files_opened == 0, "no file was opened through the junction");
    }
}

void TestOnlyTheDiagnosticFolderIsTouched() {
    const Fixture fixture;
    fixture.MakeRoot();
    fs::create_directories(fixture.RootPath() / "holds" / "cleared");
    PlaceFile(fixture.RootPath() / "holds" / "registration.json", "hold");
    PlaceFile(fixture.RootPath() / "approved-settings" / "approval-1.json", "approved");
    const auto before = Snapshot(fixture.RootPath(), "diagnostics");
    {
        DiagnosticFile file(fixture.Root());
        for (int number = 1; number <= 20; ++number) (void)file.Append("capture_pair test=touch seq=" + std::to_string(number), At(number));
    }
    Check(Snapshot(fixture.RootPath(), "diagnostics") == before, "nothing outside the diagnostic folder changed");
    Check(Exists(fixture.Diagnostics()), "the diagnostic folder is there");
}

void TestSinkWritesFromThreads() {
    const Fixture fixture;
    fixture.MakeRoot();
    DiagnosticCounts counts;
    {
        DiagnosticLogSink sink(fixture.Root());
        const std::vector<std::string> names{"alpha", "beta", "gamma", "delta"};
        std::vector<std::thread> threads;
        for (const auto& name : names) {
            threads.emplace_back([&sink, name] {
                for (int number = 1; number <= 50; ++number) {
                    sink.Submit("capture_pair test=sink thread=" + name + " seq=" + std::to_string(number));
                    if (number % 10 == 0) sink.Submit("capture_pair folder=C:\\Users\\x");
                }
            });
        }
        for (auto& thread : threads) thread.join();
        Check(sink.Flush(std::chrono::seconds(30)), "the queue is written within the time");
        counts = sink.Counts();
    }
    Check(counts.written == 200, "200 lines written");
    Check(counts.refused == 20, "20 refused lines counted");
    Check(counts.unwritten == 0, "none lost");
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 1, "one file");
    if (files.size() != 1) return;
    std::map<std::string, int> last;
    int seen = 0;
    bool noted = false;
    for (const auto& line : ReadLines(files.front())) {
        if (line.find("diagnostic_log refused=20 unwritten=0") != std::string::npos) noted = true;
        const auto at = line.find("test=sink thread=");
        if (at == std::string::npos) continue;
        const auto space = line.find(' ', at + 17);
        const std::string name = line.substr(at + 17, space - (at + 17));
        const int number = std::stoi(line.substr(line.find("seq=", space) + 4));
        Check(number == last[name] + 1, "the lines of one thread are in order: " + name);
        last[name] = number;
        ++seen;
    }
    Check(seen == 200, "200 lines in the file");
    Check(noted, "the count of the refused lines is noted when the sink ends");
    Check(ReadAll(files.front()).find("Users") == std::string::npos, "a refused line is not in the file");
}

void TestSinkWithoutAPlaceNeverBlocksOrThrows() {
    const Fixture fixture;  // no root
    DiagnosticLimits limits;
    limits.retry_after = std::chrono::milliseconds{0};
    DiagnosticLogSink sink(fixture.Root(), limits);
    const auto start = std::chrono::steady_clock::now();
    for (int number = 1; number <= 1000; ++number) Check(!Throws([&] { sink.Submit("capture_pair test=nowhere seq=" + std::to_string(number)); }), "Submit does not throw");
    const auto elapsed = std::chrono::steady_clock::now() - start;
    Check(elapsed < std::chrono::seconds(10), "Submit does not wait for the disk");
    Check(sink.Flush(std::chrono::seconds(30)), "the queue is emptied even when no file can be made");
    const auto counts = sink.Counts();
    Check(counts.written == 0 && counts.files_opened == 0, "nothing was written");
    Check(counts.unwritten > 0 && counts.unwritten <= 1000, "the lost lines are counted");
    Check(!Exists(fixture.RootPath()), "no root and no folder were made");
}

void TestForKnownFolder() {
    const Fixture fixture;
    fixture.MakeRoot();
    {
        auto sink = DiagnosticLogSink::ForKnownFolder();
        Check(sink != nullptr, "the sink is made on the known folder");
        if (sink) {
            sink->Submit("capture_pair test=known seq=1");
            Check(sink->Flush(std::chrono::seconds(30)), "flushed");
        }
    }
    Check(OwnFiles(fixture.Diagnostics()).size() == 1, "the file is under the root of the known folder");
    seam::SetDriveType(2);  // a removable drive: the root is refused
    std::unique_ptr<DiagnosticLogSink> refused;
    Check(!Throws([&] { refused = DiagnosticLogSink::ForKnownFolder(); }), "a root that cannot be made gives no exception");
    Check(refused == nullptr, "a root that cannot be made gives no sink");
    seam::SetDriveType(3);
}

// A reader as another process would be: it opens the file with the access and the sharing that it asks for, and gets the error that the
// system gives when the file's own sharing refuses it.
class ScopedHandle final {
public:
    ScopedHandle(const fs::path& path, DWORD access, DWORD share) {
        handle_ = CreateFileW(path.c_str(), access, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        error_ = handle_ == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    }
    ~ScopedHandle() {
        if (handle_ != INVALID_HANDLE_VALUE) (void)CloseHandle(handle_);
    }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
    [[nodiscard]] bool Opened() const noexcept { return handle_ != INVALID_HANDLE_VALUE; }
    [[nodiscard]] DWORD Error() const noexcept { return error_; }
    // What the file holds from the position of this handle to its end, and the position moves there.
    [[nodiscard]] std::string ReadToEnd() const {
        std::string text;
        char buffer[4096];
        DWORD got = 0;
        while (ReadFile(handle_, buffer, sizeof(buffer), &got, nullptr) && got > 0) text.append(buffer, got);
        return text;
    }

private:
    HANDLE handle_{INVALID_HANDLE_VALUE};
    DWORD error_{ERROR_SUCCESS};
};

constexpr DWORD kEveryShare = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

// While the file is written, another handle opens it for reading only and sees each line as soon as it is accepted; no other handle can
// open it for writing, appending or deleting, and the file cannot be deleted or moved from under the writer.
void TestOtherHandlesReadTheFileWhileItIsWritten() {
    const Fixture fixture;
    fixture.MakeRoot();
    DiagnosticFile file(fixture.Root());
    Check(file.Append("capture_pair stage=request outcome=accepted", At()), "a line is written");
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 1, "one file while the writer is open");
    if (files.size() != 1) return;
    const fs::path path = files.front();

    // A reader that asks for reading only, and shares writing as an ordinary reader does, is let in.
    const ScopedHandle reader(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE);
    Check(reader.Opened(), "a reader opens the file for reading while it is written (error " + std::to_string(reader.Error()) + ")");
    if (!reader.Opened()) return;
    const std::string first = reader.ReadToEnd();
    Check(first.find(" diagnostic_log opened=1\n") != std::string::npos, "the header can be read while the file is written");
    Check(first.find("2026-12-21T05:12:33.123Z capture_pair stage=request outcome=accepted\n") != std::string::npos, "the first line can be read at once");

    // A line appended later is there for the reader that is already open, with no flush asked for.
    Check(file.Append("capture_pair stage=finish outcome=failed reason=write_failed", At(1)), "a second line is written");
    const std::string second = reader.ReadToEnd();
    Check(second == "2026-12-21T05:12:34.123Z capture_pair stage=finish outcome=failed reason=write_failed\n", "the second line can be read at once: " + second);

    // A reader that opens later (as a person's tool would) reads all of it.
    {
        const ScopedHandle late(path, GENERIC_READ, kEveryShare);
        Check(late.Opened(), "a second reader opens the file for reading");
        if (late.Opened()) {
            const std::string all = late.ReadToEnd();
            Check(all.find("capture_pair stage=request outcome=accepted\n") != std::string::npos &&
                all.find("capture_pair stage=finish outcome=failed reason=write_failed\n") != std::string::npos, "a later reader reads every line");
        }
    }
    Check(ReadAll(path).find("capture_pair stage=finish outcome=failed reason=write_failed\n") != std::string::npos, "a stream reader reads it too");

    // Nothing else is let in.
    const std::uintmax_t size_before = fs::file_size(path);
    const ScopedHandle writer(path, GENERIC_WRITE, kEveryShare);
    Check(!writer.Opened() && writer.Error() == ERROR_SHARING_VIOLATION, "no other handle opens the file for writing");
    const ScopedHandle appender(path, FILE_APPEND_DATA, kEveryShare);
    Check(!appender.Opened() && appender.Error() == ERROR_SHARING_VIOLATION, "no other handle opens the file for appending");
    const ScopedHandle deleter(path, DELETE, kEveryShare);
    Check(!deleter.Opened() && deleter.Error() == ERROR_SHARING_VIOLATION, "no other handle opens the file for deleting");
    const ScopedHandle read_write(path, GENERIC_READ | GENERIC_WRITE, kEveryShare);
    Check(!read_write.Opened() && read_write.Error() == ERROR_SHARING_VIOLATION, "no other handle opens the file for reading and writing");
    Check(!DeleteFileW(path.c_str()) && GetLastError() == ERROR_SHARING_VIOLATION && Exists(path), "the file cannot be deleted while it is written");
    const fs::path moved = path.parent_path() / "moved.log";
    Check(!MoveFileW(path.c_str(), moved.c_str()) && GetLastError() == ERROR_SHARING_VIOLATION && Exists(path) && !Exists(moved),
        "the file cannot be moved while it is written");
    Check(fs::file_size(path) == size_before, "the refused opens changed nothing");

    // The writer goes on after all of that.
    Check(file.Append("capture_pair stage=hold outcome=kept", At(2)), "a third line is written after the refused opens");
    Check(reader.ReadToEnd() == "2026-12-21T05:12:35.123Z capture_pair stage=hold outcome=kept\n", "and the open reader reads it");
}

// The same through the sink that the camera agent uses: once Flush says that the queue has been given to the file, the lines can be read
// by another handle while the sink still runs.
void TestSinkFileCanBeReadWhileTheSinkRuns() {
    const Fixture fixture;
    fixture.MakeRoot();
    DiagnosticLogSink sink(fixture.Root());
    sink.Submit("capture_pair test=readable seq=1");
    Check(sink.Flush(std::chrono::seconds(30)), "the first line is given to the file");
    const auto files = OwnFiles(fixture.Diagnostics());
    Check(files.size() == 1, "one file while the sink runs");
    if (files.size() != 1) return;
    const ScopedHandle reader(files.front(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE);
    Check(reader.Opened(), "the file is opened for reading while the sink runs (error " + std::to_string(reader.Error()) + ")");
    if (!reader.Opened()) return;
    Check(reader.ReadToEnd().find(" capture_pair test=readable seq=1\n") != std::string::npos, "the first line is read while the sink runs");
    sink.Submit("capture_pair test=readable seq=2");
    Check(sink.Flush(std::chrono::seconds(30)), "the second line is given to the file");
    Check(reader.ReadToEnd().find(" capture_pair test=readable seq=2\n") != std::string::npos, "the second line is read without closing the sink");
    const ScopedHandle writer(files.front(), GENERIC_WRITE, kEveryShare);
    Check(!writer.Opened() && writer.Error() == ERROR_SHARING_VIOLATION, "the file of the sink cannot be opened for writing");
}

// #426 (ADR-0044): the lines of a capture that borrows the open Live View sessions, as read from the sources of the camera agent (read
// from them, not run: no agent was started). Each has the head `capture_pair` and the shape of a fixed line, so the diagnostic file keeps
// it: the wait for the hold with its time in milliseconds (0 to 999999), the way the capture took and why it took the way with closed
// sessions, the end of the loan, the mark that sends every later capture the closed way, what each channel read of the Live View state
// and the answer to a readiness question after the shutter, and what the host of the sessions did. The words are fixed words, the two
// aliases and counts: no identifier, path or measured value.
void TestLiveOpenCaptureLinesAreKept() {
    const std::vector<std::string> kept{
        // The stage 3 session: the hold, the way and the end of the loan.
        "capture_pair stage=live_hold outcome=requested",
        "capture_pair stage=live_hold outcome=held hold_ms=0",
        "capture_pair stage=live_hold outcome=held hold_ms=999999",
        "capture_pair stage=live_hold outcome=withdrawn hold_ms=120",
        "capture_pair stage=live_hold outcome=live_ended",
        "capture_pair stage=live_hold outcome=aborted",
        "capture_pair stage=live_loan way=borrowed hold_ms=120 d1a2_before=1",
        "capture_pair stage=live_loan way=closed_fallback reason=process_fallback",
        "capture_pair stage=live_loan way=closed_fallback reason=no_loan",
        "capture_pair stage=live_loan way=closed_fallback reason=hold_refused",
        "capture_pair stage=live_loan way=closed_fallback reason=not_lent hold_ms=120 d1a2_before=1",
        "capture_pair stage=live_loan way=closed_fallback reason=not_held hold_ms=3000",
        "capture_pair stage=live_loan outcome=closing reason=transaction_ended",
        "capture_pair stage=live_loan outcome=closing reason=worker_ended",
        "capture_pair stage=live_loan outcome=fallback_set reason=fault",
        "capture_pair stage=live_loan outcome=fallback_set reason=live_ended",
        "capture_pair stage=live_loan outcome=fallback_set reason=close_unconfirmed",
        "capture_pair stage=live_loan outcome=fallback_set reason=aborted",
        "capture_pair stage=live_close_after outcome=confirmed",
        "capture_pair stage=live_close_after outcome=live_ended",
        "capture_pair stage=live_close_after outcome=timeout",
        "capture_pair stage=live_close_after outcome=failed",
        "capture_pair stage=finish camera_side=complete result=composite close_unconfirmed=1",
        // The host of the sessions: the lend and the return.
        "capture_pair stage=live_loan outcome=lent",
        "capture_pair stage=live_loan outcome=not_lent",
        "capture_pair stage=live_loan outcome=returned",
        // The capture core, for a borrowed session only.
        "capture_pair stage=live_loan step=check camera=CAM-A live_seen=1 ready_a002=0",
        "capture_pair stage=live_loan step=check camera=CAM-B live_seen=0 ready_a002=0",
        "capture_pair stage=live_loan step=check camera=CAM-A live_seen=unread ready_a002=0",
        "capture_pair stage=live_loan step=check camera=CAM-B live_seen=other ready_a002=1",
        "capture_pair stage=live_loan step=recheck camera=CAM-A live_seen=1 ready_a002=1",
        "capture_pair stage=live_loan step=collect camera=CAM-A focus_answer=0",
        "capture_pair stage=live_loan step=collect camera=CAM-B focus_answer=1",
    };
    for (const auto& line : kept) {
        Check(IsDiagnosticLine(line), "a line of the capture with Live View open has the shape: " + line);
        Check(IsKeptDiagnosticLine(line), "a line of the capture with Live View open is kept: " + line);
    }
    // The lines of the stage 2 session about the hold are lines of the lanes, as its other lines are (their first word is `C`): they go to
    // the agent's own log and are not lines of the diagnostic file.
    for (const char* line : {"C agent_still_hold result=live_ending quality_accepted=0",
             "C agent_still_hold result=closed_path part=workers quality_accepted=0",
             "C agent_still_hold result=closed_path part=live_off quality_accepted=0"})
        Check(!IsKeptDiagnosticLine(line), std::string("a line of the lanes about the hold is not a line of the file: ") + line);
    // A time of the hold beyond its cap, a body named another way and a state that is not one of the fixed words are refused by the shape.
    for (const char* line : {"capture_pair stage=live_hold outcome=held hold_ms=1000000",
             "capture_pair stage=live_loan step=check camera=cam-a live_seen=1 ready_a002=0",
             "capture_pair stage=live_loan step=check camera=CAM-A live_seen=0x1 ready_a002=0",
             "capture_pair stage=live_loan way=borrowed hold_ms=-1 d1a2_before=1"})
        Check(!IsKeptDiagnosticLine(line), std::string("a line of another shape is not kept: ") + line);
    {
        // Written and read back through the file, in order, as the lines of one borrowed capture are.
        const Fixture fixture;
        fixture.MakeRoot();
        const std::vector<std::string> capture{
            "capture_pair stage=request outcome=accepted",
            "capture_pair stage=live_hold outcome=requested",
            "capture_pair stage=live_hold outcome=held hold_ms=85",
            "capture_pair stage=live_loan outcome=lent",
            "capture_pair stage=live_loan way=borrowed hold_ms=85 d1a2_before=1",
            "capture_pair stage=live_loan step=check camera=CAM-A live_seen=1 ready_a002=0",
            "capture_pair stage=live_loan step=check camera=CAM-B live_seen=1 ready_a002=0",
            "capture_pair stage=live_loan step=recheck camera=CAM-A live_seen=1 ready_a002=0",
            "capture_pair stage=live_loan step=recheck camera=CAM-B live_seen=1 ready_a002=0",
            "capture_pair stage=live_loan step=collect camera=CAM-A focus_answer=0",
            "capture_pair stage=live_loan step=collect camera=CAM-B focus_answer=0",
            "capture_pair stage=live_loan outcome=returned",
            "capture_pair stage=live_loan outcome=closing reason=transaction_ended",
            "capture_pair stage=live_close_after outcome=confirmed",
        };
        {
            DiagnosticFile file(fixture.Root());
            int second = 0;
            for (const auto& line : capture) Check(file.Append(line, At(second++)), "a line of a borrowed capture is written: " + line);
        }
        const auto files = OwnFiles(fixture.Diagnostics());
        Check(files.size() == 1, "the lines of a borrowed capture are in one file");
        if (files.size() != 1) return;
        const auto lines = ReadLines(files.front());
        std::size_t found = 0;
        for (const auto& line : lines) {
            if (found < capture.size() && line.ends_with(" " + capture[found])) ++found;
        }
        Check(found == capture.size(), "every line of a borrowed capture is read back, in its order");
    }
}

} // namespace

int main() {
    try {
        TestConstants();
        TestShapeAccepted();
        TestShapeRefused();
        TestKeptHeads();
        TestLiveOpenCaptureLinesAreKept();
        TestAppendWritesLines();
        TestRefusedLinesAreNotWritten();
        TestRotationStopsAtTheCapAndRemovesNothing();
        TestFullFolderOpensNothingAndCountsTheDroppedLines();
        TestFullFolderWithTheSink();
        TestOnlyPlainFilesOfTheNameShapeInTheFolderAreCounted();
        TestLinesWhoseHeadIsNotOnTheListAreNotWritten();
        TestLimitsOnlyTighten();
        TestNoRootNoFolderAndLossIsCounted();
        TestBlockedFolderIsNotFollowed();
        TestOnlyTheDiagnosticFolderIsTouched();
        TestSinkWritesFromThreads();
        TestSinkWithoutAPlaceNeverBlocksOrThrows();
        TestForKnownFolder();
        TestOtherHandlesReadTheFileWhileItIsWritten();
        TestSinkFileCanBeReadWhileTheSinkRuns();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: unexpected exception: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
