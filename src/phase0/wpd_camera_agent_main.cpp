// Entry of the WPD Camera Agent (production, Nikon SDK free).
//
// The entry checks the arguments, the parent process and the absence of the Nikon
// SDK modules, takes COM and the process lease, and then serves the pipe until the
// parent ends. The stage 3 pipe agreement (a0.camera-agent.wpd-dual.v3) wraps the
// stage 2 live session. Starting live and capturing stills each require their own
// press over the pipe. The build fixes which agreement the process serves.
//
// Order of the entry (each step ends the process with its own exit code):
//   1. arguments   exactly the three options below, in this order, nothing else
//   2. parent      process id + creation time + image name, handle kept to the end
//   3. SDK         none of the Nikon SDK modules may be loaded in this process
//   4. COM         multithreaded apartment
//   5. lease       the camera-control lease (production name, no waiting)
//   6. serve       the pipe, until the parent or its session ends (see wpd_camera_agent_v3_dispatcher.hpp).
//                  The session is stopped and closed before the lease is released. When it cannot be
//                  confirmed closed, the process ends at once with the lease still held (exit code 7 or 10).
//
// This file is compiled with /utf-8 (the Live worker's sentences are Japanese).
//
// Nothing is read from the environment and no path or option is accepted from
// the command line: the Agent has no other way to be configured.

#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/agent_stage2_composite.hpp"
#include "a0/phase0/experimental/agent_stage2_hand.hpp"
#include "a0/phase0/experimental/agent_stage2_jpeg.hpp"
#include "a0/phase0/experimental/agent_stage2_level.hpp"
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
// The estimate of the live C: read by this file only, which gives its entrance to the stage 2 session (ProductBoundaries).
#include "a0/phase0/experimental/live_registration_estimate.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/wpd_agent_log_line.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"
#include "a0/phase0/experimental/wpd_agent_recording_destination.hpp"
#include "a0/phase0/experimental/wpd_agent_settings_write.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_capture_registration_digest.hpp"
#include "a0/phase0/experimental/wpd_live_pair.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/transport_error.hpp"
#include "a0/phase0/wpd_identity.hpp"
// The focus press: the build puts one of two folders on the include path (A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS). The standard build's
// header is empty; the other reads the focus turn and the session's focus entrance.
#include "a0/phase0/agent_live_focus/wpd_agent_live_focus_scope.hpp"

#include <Windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <concepts>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr int kExitInternal = 1;
constexpr int kExitRefusedArguments = 2;
constexpr int kExitRefusedParent = 3;
constexpr int kExitSdkModulePresent = 4;
constexpr int kExitComFailed = 5;
constexpr int kExitLeaseFailed = 6;
constexpr int kExitServeFailed = 7;
constexpr int kExitPipeCut = 8;
constexpr int kExitSessionFault = 9;
constexpr int kExitSessionNotClosed = 10;

constexpr std::wstring_view kPipeNameOption = L"--pipe-name";
constexpr std::wstring_view kParentProcessIdOption = L"--parent-process-id";
constexpr std::wstring_view kParentCreationTimeOption = L"--parent-creation-time";

// File name of the operator application that starts this Agent.
constexpr std::wstring_view kParentImageName = L"A0CameraStitcher.M3.OperatorShell.exe";

// File names of the Nikon SDK modules (the same four names the build looks for).
constexpr std::array<const wchar_t*, 4> kSdkModuleFileNames{
    L"Type0014.md3", L"NkdPTP.dll", L"NkRoyalmile.dll", L"dnssd.dll"};

// One line per event on standard error; the application that starts the Agent reads this stream and keeps it. The Agent's own lines
// are fixed words and numbers. Lines that come from the Live worker, the session and the dispatcher pass through AgentLogLine first:
// the text of an exception is never written (it is replaced by a failure code, or by the step and result of a failed call), and a
// line that holds a non-ASCII character, a backslash or a slash is replaced by one fixed line. The same lines are also given to the
// diagnostic file (below), which keeps only the ones that have the shape of a fixed line and a head on its list of kept heads.
//
// The diagnostic file (a0::phase0::record_store::DiagnosticLogSink, agent_records.hpp "Diagnostic lines"). The operator application keeps the
// standard error of this process in memory only, so the lines are gone when it closes and the later ones are dropped once its 200 lines are
// full. The sink is made after the parent has been verified (a process that the operator application did not start writes nothing), from
// the same known folder as the capture records, and is never destroyed: it ends with the process, and FlushDiagnosticFile waits (a short
// time) for the lines that are queued. Submit never waits for the disk and never throws, and without a sink nothing changes.
std::atomic<a0::phase0::record_store::DiagnosticLogSink*> g_diagnostic_sink{nullptr};

void LogOneLine(std::string_view line) {
    // One write per line: the tick thread and the pipe thread both log.
    static std::mutex log_mutex;
    const std::string shown = a0::phase0::experimental::AgentLogLine(line);
    if (auto* const sink = g_diagnostic_sink.load(std::memory_order_acquire)) sink->Submit(shown);
    std::string text = "wpd_camera_agent ";
    text.append(shown);
    text.push_back('\n');
    const std::lock_guard<std::mutex> lock(log_mutex);
    std::fwrite(text.data(), 1, text.size(), stderr);
    std::fflush(stderr);
}

void Log(std::string_view line) {
    // The job line of the live estimate is too long for one line once it has numbers: it is written as several (AgentEstimateJobLines,
    // #467). Every other line, and a job line that is not of the strict shape, is written as before. Each line still goes through
    // AgentLogLine in LogOneLine.
    const auto parts = a0::phase0::experimental::AgentEstimateJobLines(line);
    if (parts.empty()) {
        LogOneLine(line);
        return;
    }
    for (const auto& part : parts) LogOneLine(part);
}

void StartDiagnosticFile() noexcept {
    g_diagnostic_sink.store(a0::phase0::record_store::DiagnosticLogSink::ForKnownFolder().release(), std::memory_order_release);
}

void FlushDiagnosticFile() noexcept {
    if (auto* const sink = g_diagnostic_sink.load(std::memory_order_acquire)) (void)sink->Flush(std::chrono::milliseconds(500));
}

// Starts the diagnostic file when it is made, and waits for the queued lines when the scope ends (every way out of wmain after it).
class DiagnosticFileScope final {
  public:
    DiagnosticFileScope() noexcept { StartDiagnosticFile(); }
    ~DiagnosticFileScope() { FlushDiagnosticFile(); }
    DiagnosticFileScope(const DiagnosticFileScope&) = delete;
    DiagnosticFileScope& operator=(const DiagnosticFileScope&) = delete;
};

// Same rule as the pipe server's own name check. Applied here so that a bad
// name ends the process before the parent, COM or the lease are touched.
bool IsSafePipeName(std::string_view value) noexcept {
    if (value.empty() || value.size() > 120) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) != 0 || character == '.' || character == '-' || character == '_';
    });
}

struct AgentArguments final {
    std::string pipe_name;
    DWORD parent_process_id{};
    std::uint64_t parent_creation_time{};
};

// Canonical unsigned decimal: digits only, no sign, no leading zero, at most
// `max_digits` digits, 1 or more.
std::optional<std::uint64_t> ParseCanonicalDecimal(std::wstring_view text, std::size_t max_digits) {
    if (text.empty() || text.size() > max_digits) return std::nullopt;
    if (text.front() == L'0') return std::nullopt;
    std::uint64_t value = 0;
    for (const wchar_t character : text) {
        if (character < L'0' || character > L'9') return std::nullopt;
        const std::uint64_t digit = static_cast<std::uint64_t>(character - L'0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10U) return std::nullopt;
        value = value * 10U + digit;
    }
    return value;
}

std::optional<std::string> NarrowSafePipeName(std::wstring_view text) {
    std::string narrow;
    narrow.reserve(text.size());
    for (const wchar_t character : text) {
        if (character < 0x20 || character > 0x7E) return std::nullopt;
        narrow.push_back(static_cast<char>(character));
    }
    if (!IsSafePipeName(narrow)) return std::nullopt;
    return narrow;
}

// Exactly: --pipe-name V --parent-process-id V --parent-creation-time V
// A missing value, a repeated or unknown option, another order and any extra
// token are all refused. A value may not start with "--".
std::optional<AgentArguments> ParseArguments(int argc, wchar_t** argv) {
    if (argc != 7) return std::nullopt;
    const std::array<std::wstring_view, 3> expected{kPipeNameOption, kParentProcessIdOption, kParentCreationTimeOption};
    std::array<std::wstring_view, 3> values{};
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const std::wstring_view name = argv[1 + 2 * index];
        const std::wstring_view value = argv[2 + 2 * index];
        if (name != expected[index]) return std::nullopt;
        if (value.empty() || value.starts_with(L"--")) return std::nullopt;
        values[index] = value;
    }

    AgentArguments arguments;
    auto pipe_name = NarrowSafePipeName(values[0]);
    if (!pipe_name) return std::nullopt;
    arguments.pipe_name = std::move(*pipe_name);

    const auto process_id = ParseCanonicalDecimal(values[1], 10);
    if (!process_id || *process_id > std::numeric_limits<DWORD>::max() || *process_id == GetCurrentProcessId()) {
        return std::nullopt;
    }
    arguments.parent_process_id = static_cast<DWORD>(*process_id);

    const auto creation_time = ParseCanonicalDecimal(values[2], 20);
    if (!creation_time) return std::nullopt;
    arguments.parent_creation_time = *creation_time;
    return arguments;
}

class ScopedHandle final {
  public:
    ScopedHandle() noexcept = default;
    explicit ScopedHandle(HANDLE handle) noexcept : handle_(handle) {}
    ~ScopedHandle() {
        if (handle_ != nullptr) CloseHandle(handle_);
    }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
    ScopedHandle(ScopedHandle&& other) noexcept : handle_(other.handle_) { other.handle_ = nullptr; }
    ScopedHandle& operator=(ScopedHandle&& other) noexcept {
        if (this != &other) {
            if (handle_ != nullptr) CloseHandle(handle_);
            handle_ = other.handle_;
            other.handle_ = nullptr;
        }
        return *this;
    }
    [[nodiscard]] HANDLE Get() const noexcept { return handle_; }

  private:
    HANDLE handle_{nullptr};
};

bool EqualsIgnoreCase(std::wstring_view left, std::wstring_view right) noexcept {
    return CompareStringOrdinal(left.data(), static_cast<int>(left.size()), right.data(),
                                static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}

// Opens the parent and checks it is the process the operator application
// started: same creation time as given, still running, image file name equal to
// the operator application's. The handle is returned and must be kept until the
// Agent ends, so the process id cannot be reused for another process meanwhile.
std::optional<ScopedHandle> OpenVerifiedParent(const AgentArguments& arguments) {
    ScopedHandle parent(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, arguments.parent_process_id));
    if (parent.Get() == nullptr) return std::nullopt;

    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(parent.Get(), &created, &exited, &kernel, &user)) return std::nullopt;
    ULARGE_INTEGER creation_ticks{};
    creation_ticks.LowPart = created.dwLowDateTime;
    creation_ticks.HighPart = created.dwHighDateTime;
    if (creation_ticks.QuadPart != arguments.parent_creation_time) return std::nullopt;

    if (WaitForSingleObject(parent.Get(), 0) != WAIT_TIMEOUT) return std::nullopt;

    std::vector<wchar_t> image(32768);
    DWORD image_size = static_cast<DWORD>(image.size());
    if (!QueryFullProcessImageNameW(parent.Get(), 0, image.data(), &image_size) || image_size == 0) return std::nullopt;
    const std::wstring_view image_path(image.data(), image_size);
    const std::size_t separator = image_path.find_last_of(L'\\');
    const std::wstring_view image_name =
        separator == std::wstring_view::npos ? image_path : image_path.substr(separator + 1);
    if (!EqualsIgnoreCase(image_name, kParentImageName)) return std::nullopt;
    return parent;
}

bool SdkModuleLoaded() noexcept {
    for (const wchar_t* name : kSdkModuleFileNames) {
        if (GetModuleHandleW(name) != nullptr) return true;
    }
    return false;
}

class ComScope final {
  public:
    ComScope() : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope() {
        if (SUCCEEDED(result_)) CoUninitialize();
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
    [[nodiscard]] bool Ready() const noexcept { return SUCCEEDED(result_); }

  private:
    HRESULT result_;
};

// Only characters of a code constant reach the log.
std::string SafeCategory(const std::string& category) {
    std::string safe;
    for (const char character : category) {
        if (safe.size() >= 48) break;
        const unsigned char byte = static_cast<unsigned char>(character);
        safe.push_back((std::isalnum(byte) != 0 || character == '_') ? character : '_');
    }
    return safe;
}

// The Live worker (common core), the product camera, the stage 1 session and the stage 2 session on it. They are read here, after the entry's
// own checks above, and use the host's Log. The session opens no body until a StartLive press arrives; it never starts by itself.
using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;
#include "a0/phase0/experimental/wpd_live_camera_core.hpp"
// The product camera: wpd_product_live_camera.hpp in the standard build, the same camera with its focus turn in the build with the focus press.
#include "a0/phase0/agent_live_focus/wpd_agent_live_focus_camera.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_session.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_session.hpp"
// The capture with Live View open (#426, ADR-0044): an empty function unless the build has A0_BUILD_WPD_CAMERA_AGENT_LIVE_OPEN_CAPTURE.
#include "a0/phase0/agent_live_capture/wpd_agent_live_open_capture.hpp"

static_assert(WpdAgentStage2Camera<ProductLiveCamera>, "the product camera gives the stage 2 session its pixels and its level");

using ProductLiveSession = WpdCameraAgentV2Session<ProductLiveCamera, ProductAgentBackend>;
using ProductSession = WpdCameraAgentV3Session<ProductLiveSession>;
// The stage 3 session reads these two of the stage 2 session only when it has them (#457). The product's has both: without them stage 3
// would judge "closed" by the row of the start of Live View, which now also waits for the session before.
static_assert(requires(ProductLiveSession& s) { s.LiveSessionsClosed(); s.LiveStartWaitsForSessionEnd(); },
    "the product's stage 2 session tells stage 3 that its sessions are closed and that a start of Live View would wait");

// What the stage 2 session is given by the product: the settings folder of the condition, the Agent's own JPEG encoder (COM of the lane's
// thread is started once, at its first picture), the entrance of the estimate of the live C (the development preview's, with its draft design:
// the button "自動調整" and the estimate at the start of Live, #437) and the priority of the worker that runs it. Nothing else: the S of the build
// (the values of this build folder, or the nominal S), the hash of the condition reader, the period of C and the rest are the session's own.
WpdAgentStage2Boundaries ProductBoundaries() {
    WpdAgentStage2Boundaries boundaries;
    boundaries.settings_folder = AgentSettingsFolder();
    boundaries.encoder = [](const LiveFramePixels& frame) { return AgentCompositeJpegOnLaneThread(frame); };
    boundaries.live_estimate = ConnectedLiveEstimatorEntrance();
    boundaries.live_worker_run = MakeWpdAgentLiveWorkerRun();
    return boundaries;
}

// The session could not be confirmed closed: a starter or a Live worker that was given up on may still hold a body. The lease is
// not released before the process ends, so the process ends here with its exit code and no destructor runs. The operating system
// ends every thread first and then marks the lease mutex as abandoned. The next Agent that takes the lease sees that mark in wmain and ends
// the same way, without serving and without releasing the lease.
[[noreturn]] void EndWithoutReleasingLease(int exit_code) noexcept {
    try {
        Log("lease=kept_until_exit");
        FlushDiagnosticFile();
    } catch (...) {
    }
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(exit_code));
    std::abort();
}

// Serves the pipe with the lease held. The session is stopped and closed before this
// returns, so the caller releases the lease only after that. When it was not confirmed
// closed, this function does not return: the process ends with the lease still held.
int Serve(const AgentArguments& arguments, HANDLE parent, const HardwareProcessLease& lease) {
    const auto start = std::chrono::floor<std::chrono::milliseconds>(WpdAgentStillClock::now());
    const auto budget = std::chrono::duration_cast<std::chrono::milliseconds>(kWpdAgentServeLifetime);
    AgentHostLifetime lifetime(budget, start);
    const auto parent_alive = [parent] { return WaitForSingleObject(parent, 0) == WAIT_TIMEOUT; };
    const auto root = record_store::TrustedRecordRoot::ForKnownFolder();
    const auto read_identity = [](IPortableDevice* device) { return Identity(device); };
    auto boundaries = MakeWpdAgentProductStillBoundaries<ProductLiveSession>(
        root,
        {lease, start + budget, parent_alive, read_identity,
            [](std::string_view line) { Log(line); }},
        ReadCaptureRegistrationSnapshot);
    // The JPEG of a crop of the preview of a remake (#446): the encoder of the live composite picture, with COM started once on the worker's
    // thread. Without it the operation resultPreview is not offered.
    boundaries.result_preview_encoder = [](const WpdAgentPreviewCropPixels& frame) { return AgentCompositeJpegOnLaneThread(frame); };
    boundaries.prepare_recording_destination = MakeWpdAgentRecordingDestinationPreparation(
        lease, start + budget, parent_alive, read_identity, [root](std::string_view digest) -> std::optional<std::array<std::string, 2>> {
            try {
                const auto registration = ReadCaptureRegistrationSnapshot();
                if (!registration || registration->map_sha256 != digest) return std::nullopt;
                CameraHoldSession hold_session;
                const auto holds = ReadCameraHolds(hold_session, record_store::HoldsLocation::From(root), {"CAM-A", "CAM-B"}, digest);
                if (!holds.holds_readable || !holds.holds.empty() || wpd_agent_v3_session_detail::ReadKnownSettingsWriteHold().BlocksCapture())
                    return std::nullopt;
                return registration->identities;
            } catch (...) {
                return std::nullopt;
            }
        });
    // The camera settings write (an empty boundary in the standard build, and for a lease taken over from an abandoned owner). The
    // registered identities are read again at each use, so the boundary never keeps a copy of them.
    boundaries.settings_write = MakeWpdAgentSettingsWrite(
        lease, start + budget, parent_alive, read_identity,
        []() -> std::optional<std::array<std::string, 2>> {
            try {
                const auto registration = ReadCaptureRegistrationSnapshot();
                if (!registration) return std::nullopt;
                return registration->identities;
            } catch (...) {
                return std::nullopt;
            }
        },
        [](std::string_view line) { Log(line); });
    // The one-button recalibration (an empty boundary in the standard build, and for a lease this process does not hold): the operation
    // `calibration` and the press `Recalibration` exist only when it is there. The compose of the drawing's pair is the capture's: the main
    // gives it, so that the calibration's parts do not read the capture's code (and with it the capture gate and the send port). It is the
    // one named function of the capture header that the tests of the desk give too (ComposeDecidedCalibrationPair).
    boundaries.recalibration = MakeWpdAgentRecalibration(
        lease, root, start + budget, parent_alive, [](std::string_view line) { Log(line); }, ComposeDecidedCalibrationPair);
    // The focus entrance (nothing in the standard build). The settings write of the development window runs only under the lease this
    // process holds for its whole life; wmain does not reach Serve with a lease taken over from an abandoned owner, so this is true here
    // (the invariant of HeldByThisProcess, not a lookup at the time of the press).
    InstallAgentLiveFocus(boundaries, [&lease] { return lease.HeldByThisProcess(); });
    // The capture with Live View open (nothing without its option): the boundaries with which a capture asks the stage 2 session for the
    // hold of its Live View sessions and ends it. Without them the session stops and closes Live View before every capture.
    InstallAgentLiveOpenCapture(boundaries);
    // The placement of the two cameras (#463): the reader and the writer of its record and the maker of the condition of a placement that is not
    // the condition's own come with the boundary of the calibration, which holds the settings root (nothing in the standard build: no record is
    // read or written there, and only the condition's own placement is drawn). The stage 2 session writes the record only when a person
    // presses the swap; the start and a refused press write nothing.
    auto live_boundaries = ProductBoundaries();
    InstallAgentRigLayout(live_boundaries, boundaries.recalibration.rig_layout);
    ProductSession session(std::move(boundaries), std::move(live_boundaries));
    WpdCameraAgentV3Dispatcher<ProductSession> dispatcher(
        session, arguments.parent_process_id, parent_alive, [](std::string_view line) { Log(line); });
    WpdAgentServeResult result;
    try {
        result = RunWpdCameraAgentNamedPipeServer(arguments.pipe_name, dispatcher, lifetime);
    } catch (...) {
        Log("failed=serve");
        if (!dispatcher.Shutdown()) EndWithoutReleasingLease(kExitServeFailed);
        return kExitServeFailed;
    }
    switch (result.end) {
    case WpdAgentServeEnd::ParentEnded: Log("serve_end=parent_ended"); break;
    case WpdAgentServeEnd::LifetimeEnded: Log("serve_end=lifetime_ended"); break;
    case WpdAgentServeEnd::PipeCut: Log("serve_end=pipe_cut"); break;
    case WpdAgentServeEnd::SessionFaulted: Log("serve_end=session_fault"); break;
    }
    if (!result.session_closed) EndWithoutReleasingLease(kExitSessionNotClosed);
    switch (result.end) {
    case WpdAgentServeEnd::PipeCut: return kExitPipeCut;
    case WpdAgentServeEnd::SessionFaulted: return kExitSessionFault;
    default: return 0;
    }
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        const auto arguments = ParseArguments(argc, argv);
        if (!arguments) {
            Log("refused=arguments");
            return kExitRefusedArguments;
        }

        const auto parent = OpenVerifiedParent(*arguments);
        if (!parent) {
            Log("refused=parent");
            return kExitRefusedParent;
        }

        if (SdkModuleLoaded()) {
            Log("refused=sdk_module_loaded");
            return kExitSdkModulePresent;
        }

        // From here on the process is the operator application's agent: its lines go to the diagnostic file too.
        const DiagnosticFileScope diagnostic_file;
        const ComScope com;
        if (!com.Ready()) {
            Log("failed=com");
            return kExitComFailed;
        }

        std::optional<a0::phase0::HardwareProcessLease> lease;
        try {
            lease.emplace();
        } catch (const a0::phase0::TransportError& error) {
            Log("failed=lease category=" + SafeCategory(error.Category()));
            return kExitLeaseFailed;
        }
        // The previous owner ended while it held the lease, so the operating system handed the mutex over as abandoned. Its camera session
        // may not have been closed, so nothing is served: the process ends without releasing the lease, which keeps the mark for the next start.
        if (lease->RecoveredAbandonedOwner()) {
            Log("failed=lease category=abandoned");
            EndWithoutReleasingLease(kExitLeaseFailed);
        }
        Log("lease=acquired");
        return Serve(*arguments, parent->Get(), *lease);
    } catch (...) {
        Log("failed=internal");
        return kExitInternal;
    }
}
