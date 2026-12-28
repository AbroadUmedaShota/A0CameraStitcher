// A camera-free measurement of how long the stage 3 Camera Agent keeps its host lock (WpdCameraAgentV3Dispatcher::host_mutex_), and of the work
// that is done under it. It is not a test: it has no pass or fail line, it prints numbers, and it is not registered with ctest.
//
// What is measured, with the real v3 dispatcher and the real v3 session in front of the made-up stage 2 of tests/agent_stage3_session_tests.cpp
// (FakeStage2, copied below because that one lives in an anonymous namespace of its own file):
//  1. State: one Handle call of the operation state, with a journal of the settings write (the file that the session reads under the lock to
//     see whether a write holds capture) of several sizes. The journal is a made-up file in a temporary folder; the boundary that reads it is
//     replaced by a reader below that does the same I/O and the same parsing as the product's ReadKnownSettingsWriteHold, because that function
//     takes no folder and reads the real one. Printed: the Handle time, how often the journal was read per state, and the bytes read.
//     The reading and the parsing are also timed apart.
//  2. CompositeFrame: one Handle call of the operation compositeFrame, with a made-up picture whose copies model the stage 2 session
//     (WpdCameraAgentV2Session::CompositeFrame: ShownPicture gives the picture by value, with its JPEG and its pixels, and the payload takes the
//     JPEG a second time). The same call is timed with the model of one JPEG copy and no pixel copy. The building of the answer (base64 and the
//     quoting) is timed apart, and so is a plain copy of the same number of bytes.
//  3. DismissResult: one Handle call of the press that puts a result away, which sends the kept start of Live View under the lock. The stage 2
//     of this bench is made up, so its Press returns at once: only the share of the v3 session itself is measured. The real stage 2 start (the
//     joins, the hand lane's drain, the condition read and the lanes' threads) is measured by tests/agent_lock_hold_bench_stage2.cpp.
//  4. Tick: one call of the dispatcher's Tick, which takes the same lock every 50 ms in the Agent.
//  5. Contention: the three callers together for a few seconds at the rates of the client (state every 100 ms, compositeFrame every 80 ms,
//     tick every 50 ms), each call timed from before the call to after it, so that a call that waited for the lock shows the wait.
//
// Sizes of the made-up data are assumptions, not measurements: the largest composite picture the pipe allows is 1024 x 1024 and 256 KiB of
// JPEG; the pixels of the picture are modelled as 4 bytes a pixel.
//
// Run it alone: it reads and writes files of a few tens of MiB in the temporary folder. It never touches the real settings folder, the real
// records or a camera. Build it in a release configuration: the parsing loops are several times slower in a debug one.
#include "a0/phase0/experimental/live_placement.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area_session.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_session.hpp"
#include "record_root_test_seam.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
using namespace a0::phase0::experimental;
using Code = WpdAgentV3PressCode;
using Press = WpdAgentV3Press;
using BenchClock = std::chrono::steady_clock;

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};
const std::string kRegistration(64, 'a');

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

volatile std::uint64_t g_sink = 0;

// ---------------------------------------------------------------------------------------------------------------------
// Storage: a folder of the bench's own, and the known-folder seam of the stage 3 tests.
// ---------------------------------------------------------------------------------------------------------------------
class Sandbox final {
public:
    Sandbox() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = parent_ / ("a0-lock-bench-root-" + std::to_string(stamp));
        Check(fs::create_directory(directory_), "bench storage is exclusive");
        records::test_seam::SetKnownFolderBase(directory_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }
    ~Sandbox() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-lock-bench-root-")) {
            std::error_code ignored;
            fs::remove_all(directory_, ignored);
        }
    }
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;

private:
    fs::path parent_;
    fs::path directory_;
};

// The folder of the made-up journals. Nothing outside it is written or removed.
class JournalFolder final {
public:
    JournalFolder() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = parent_ / ("a0-lock-bench-journal-" + std::to_string(stamp));
        Check(fs::create_directory(directory_), "bench journal folder is exclusive");
    }
    ~JournalFolder() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-lock-bench-journal-")) {
            std::error_code ignored;
            fs::remove_all(directory_, ignored);
        }
    }
    JournalFolder(const JournalFolder&) = delete;
    JournalFolder& operator=(const JournalFolder&) = delete;
    const fs::path& Path() const { return directory_; }

private:
    fs::path parent_;
    fs::path directory_;
};

// ---------------------------------------------------------------------------------------------------------------------
// The made-up stage 2 of tests/agent_stage3_session_tests.cpp (copied), with a composite picture added.
// ---------------------------------------------------------------------------------------------------------------------
struct FakeFocusCamera {
    explicit FakeFocusCamera(std::string name) : alias(std::move(name)) {}
    std::string alias;
    std::mutex mutex;
    std::uint64_t frames{};
    DWORD focus_mode{};
    WpdProductLiveGate gate;
    ProductLiveFocusTurn turn{gate};
    ProductLiveFocusTurn& FocusTurn() { return turn; }
    void Decoded() {
        {
            std::lock_guard lock(mutex);
            ++frames;
        }
        Check(turn.BeginFrame(), "the worker takes the turn for a frame");
        turn.EndFrame(ProductLiveFocusTurn::Clock::now());
    }
    std::optional<ProductLiveAfAreaFrame> af_newest;
    ProductLiveAfAreaRecord af_record;
    static D810AfHeader AfHeader(unsigned width, unsigned height) {
        D810AfHeader header;
        header.image_width = static_cast<int>(width * 2U);
        header.image_height = static_cast<int>(height * 2U);
        header.frame_width = 160;
        header.frame_height = 120;
        header.center_x = static_cast<int>(width);
        header.center_y = static_cast<int>(height);
        return header;
    }
    void DecodedWithHeader(unsigned width = 640, unsigned height = 426) {
        Decoded();
        std::lock_guard lock(mutex);
        af_newest = ProductLiveAfAreaFrame{frames, width, height, AfHeader(width, height), LiveAfClock::now()};
    }
    ProductLiveAfAreaKept AfAreaView() {
        std::lock_guard lock(mutex);
        ProductLiveAfAreaKept kept;
        kept.newest = af_newest;
        if (af_newest) {
            kept.frame = af_newest->header;
            kept.frame_at = af_newest->at;
        }
        kept.request = af_record.request;
        kept.result = af_record.result;
        kept.end = af_record.end;
        kept.notice = af_record.notice;
        kept.notice_at = af_record.notice_at;
        return kept;
    }
    ProductLiveAfAreaMarked AfAreaMark(const LiveAfPoint& point, LiveAfClock::time_point now) {
        std::lock_guard lock(mutex);
        return af_record.Mark(point, now);
    }
    void AfAreaUnmark(const ProductLiveAfAreaMarked& marked) {
        std::lock_guard lock(mutex);
        af_record.Unmark(marked);
    }
    void AfAreaNotice(const std::wstring& text, bool forget_request) {
        std::lock_guard lock(mutex);
        af_record.Notice(text, forget_request);
    }
};

// The picture that the made-up stage 2 shows: the JPEG, and the pixels it was made from (stage 2 keeps both in its picture).
struct FakePicture {
    std::vector<std::uint8_t> jpeg;
    std::vector<std::uint8_t> pixels;
    std::uint32_t width{};
    std::uint32_t height{};
};

FakePicture MakePicture(std::uint32_t width, std::uint32_t height, std::size_t jpeg_bytes, std::size_t pixel_bytes) {
    FakePicture picture;
    picture.width = width;
    picture.height = height;
    picture.jpeg.assign(jpeg_bytes, 0x5A);
    picture.jpeg[0] = 0xFF;
    picture.jpeg[1] = 0xD8;
    picture.jpeg[jpeg_bytes - 2U] = 0xFF;
    picture.jpeg[jpeg_bytes - 1U] = 0xD9;
    picture.pixels.assign(pixel_bytes, 0x33);
    return picture;
}

struct FakeLive {
    std::vector<FakeFocusCamera*> focus_cameras;
    bool focus_visible_when_stopped{};
    WpdAgentCameraState camera{WpdAgentCameraState::Stopped};
    WpdAgentV2Placement placement;
    bool start_allowed{true};
    std::optional<std::uint32_t> frame_age_ms;
    std::uint32_t returned_serial{};
    bool capture_transitions{};
    bool finish_live_close{};
    unsigned stop_count{}, start_count{};
    bool estimate_frames_held{};
    unsigned estimate_hold_calls{};
    bool stage1_blocked{};
    bool stage1_working{};
    // The bench's own: the picture, and which copy model the made-up CompositeFrame follows.
    FakePicture picture;
    bool picture_ready{};
    bool model_current{true};
    std::uint32_t frame_number{};
};

class FakeStage2 final {
public:
    explicit FakeStage2(FakeLive& live) : live_(live) {}
    std::vector<std::string> RegisteredAliases() { return kAliases; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() {
        return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}, {WpdAgentV2StepSize::Pixel, "1 px"}};
    }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        WpdAgentV2StatePayload state;
        for (const auto& alias : kAliases) {
            WpdAgentCameraStatus camera;
            camera.alias = alias;
            camera.state = live_.camera;
            if (live_.frame_age_ms) {
                camera.frame_count = 1;
                camera.frame_age_ms = live_.frame_age_ms;
            }
            state.cameras.push_back(camera);
            state.level.push_back({alias, "カメラ", WpdAgentV2LevelMark::None, "水準器"});
        }
        const bool running = live_.camera == WpdAgentCameraState::Live;
        state.presses = {{WpdAgentV2Press::StartLive, live_.start_allowed, live_.start_allowed ? "" : "ライブを開始できません"},
            {WpdAgentV2Press::StopLive, running, running ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, running, running ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.placement = live_.placement;
        state.step_cameras = {{"CAM-B", "右の映像"}};
        return state;
    }
    bool LiveBlocked() const { return live_.stage1_blocked; }
    bool LiveWorkersIdle() const { return !live_.stage1_working; }
    bool Press(const WpdAgentV2Request& request) {
        if (!live_.capture_transitions) return false;
        if (live_.stage1_blocked) return false;
        if (request.press == WpdAgentV2Press::StopLive && live_.camera == WpdAgentCameraState::Live) {
            ++live_.stop_count;
            live_.camera = WpdAgentCameraState::Stopping;
            live_.start_allowed = false;
            return true;
        }
        if (request.press == WpdAgentV2Press::StartLive && live_.start_allowed) {
            ++live_.start_count;
            live_.camera = WpdAgentCameraState::Live;
            live_.start_allowed = false;
            return true;
        }
        return false;
    }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string&) {
        return WpdAgentV2Rejection::LiveViewFrameUnavailable;
    }
    // Follows the copies of WpdCameraAgentV2Session::CompositeFrame: the picture is taken by value (its JPEG and its pixels), and the payload
    // takes the JPEG a second time. The other model takes the JPEG once and not the pixels.
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() {
        if (!live_.picture_ready) return WpdAgentV2Rejection::CompositeFrameUnavailable;
        WpdAgentV2CompositeFramePayload payload;
        payload.frame_number = ++live_.frame_number;
        payload.placement_serial = 0;
        payload.width = live_.picture.width;
        payload.height = live_.picture.height;
        payload.seam_column = live_.picture.width / 2U;
        if (live_.model_current) {
            const FakePicture shown = live_.picture;
            g_sink = g_sink + shown.pixels[shown.pixels.size() / 2U] + shown.pixels.back() + shown.jpeg.back();
            payload.jpeg = shown.jpeg;
        } else {
            payload.jpeg = live_.picture.jpeg;
        }
        return payload;
    }
    void Tick() {
        if (live_.finish_live_close && live_.camera == WpdAgentCameraState::Stopping) {
            live_.camera = WpdAgentCameraState::Stopped;
            live_.start_allowed = true;
        }
    }
    void RequestStop() {}
    void StopAndClose() {}
    template<class Visit>
    bool VisitRunningCameras(Visit&& visit) {
        if (live_.camera != WpdAgentCameraState::Live && !live_.focus_visible_when_stopped) return false;
        for (std::size_t index = 0; index < live_.focus_cameras.size(); ++index) visit(index, *live_.focus_cameras[index]);
        return true;
    }
    template<class Visit>
    bool VisitPresentCameras(Visit&& visit) {
        for (std::size_t index = 0; index < live_.focus_cameras.size(); ++index) visit(index, *live_.focus_cameras[index]);
        return !live_.focus_cameras.empty();
    }

    FakeLive& live_;
};

using Session = WpdCameraAgentV3Session<FakeStage2>;
using Dispatcher = WpdCameraAgentV3Dispatcher<Session>;

// ---------------------------------------------------------------------------------------------------------------------
// The journal of the settings write: made-up, written to the bench's own folder, read the way the product reads it.
// ---------------------------------------------------------------------------------------------------------------------
std::atomic<std::uint64_t> g_journal_reads{0};
std::atomic<std::uint64_t> g_journal_bytes{0};

// The same I/O as ReadKnownSettingsWriteHold (wpd_camera_agent_v3_session.hpp), from the file given: CreateFileW without following a reparse
// point, the 16 MiB cap, one ReadFile into a string, then the same decision from the same parser. Only the directory walk is left out.
std::optional<std::string> ReadJournalBytes(const fs::path& file, bool& readable) {
    readable = true;
    const HANDLE opened = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (opened == INVALID_HANDLE_VALUE) {
        readable = GetLastError() == ERROR_FILE_NOT_FOUND;
        return std::nullopt;
    }
    const std::unique_ptr<void, decltype(&CloseHandle)> handle(opened, ::CloseHandle);
    BY_HANDLE_FILE_INFORMATION information{};
    constexpr DWORD maximum_bytes = 16U * 1024U * 1024U;
    if (GetFileType(handle.get()) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle.get(), &information) ||
        (information.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || information.nFileSizeHigh != 0 ||
        information.nFileSizeLow > maximum_bytes) {
        readable = false;
        return std::nullopt;
    }
    std::string bytes(information.nFileSizeLow, '\0');
    DWORD read = 0;
    if (!bytes.empty() && (!ReadFile(handle.get(), bytes.data(), information.nFileSizeLow, &read, nullptr) || read != information.nFileSizeLow)) {
        readable = false;
        return std::nullopt;
    }
    return bytes;
}

D810CaptureHoldDecision ReadJournalLike(const fs::path& file) {
    ++g_journal_reads;
    bool readable = true;
    const auto bytes = ReadJournalBytes(file, readable);
    if (bytes) g_journal_bytes += bytes->size();
    return SettingsWriteHoldsCapture(bytes ? std::optional<std::string_view>(*bytes) : std::nullopt, readable);
}

// A journal of well-formed operations (plan, one step, its result and its end), closed by a matching reread line, so that it holds nothing.
// Every operation has its own id. At least one operation is written; the size is the target or a little under it.
void WriteJournal(const fs::path& file, std::size_t target_bytes) {
    const std::string closing = "a0sw1 ev=reread t=2000-01-01T00:00:02Z verdict=match\n";
    std::string text;
    text.reserve(target_bytes + 512U);
    std::uint64_t operation = 1;
    do {
        char id[17];
        std::snprintf(id, sizeof id, "%016llx", static_cast<unsigned long long>(operation++));
        const std::string op = std::string("a0sw1 op=") + id;
        text += op + " ev=plan t=2000-01-01T00:00:00Z source=copy steps=1\n";
        text += op + " ev=step i=0 alias=CAM-B item=iso code=0x500f before=0x0064 value=0x0040\n";
        text += op + " ev=result i=0 readback=0x0040 verdict=match\n";
        text += op + " ev=end t=2000-01-01T00:00:01Z verdict=match sent=1 reason=ok\n";
    } while (text.size() + 330U + closing.size() <= target_bytes);
    text += closing;
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    Check(static_cast<bool>(out), "the made-up journal is written");
}

// ---------------------------------------------------------------------------------------------------------------------
// Numbers.
// ---------------------------------------------------------------------------------------------------------------------
template<class Work>
double TimeMs(Work&& work) {
    const auto begin = BenchClock::now();
    work();
    return std::chrono::duration<double, std::milli>(BenchClock::now() - begin).count();
}

struct Summary {
    std::size_t count{};
    double min{}, median{}, p95{}, max{};
};

Summary Summarize(std::vector<double> values) {
    Summary summary;
    if (values.empty()) return summary;
    std::sort(values.begin(), values.end());
    summary.count = values.size();
    summary.min = values.front();
    summary.max = values.back();
    summary.median = values[values.size() / 2U];
    const auto rank = static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(values.size())));
    summary.p95 = values[std::min(values.size(), std::max<std::size_t>(rank, 1U)) - 1U];
    return summary;
}

void Print(const std::string& label, const std::vector<double>& values, const std::string& extra = {}) {
    const auto summary = Summarize(values);
    std::printf("%-46s n=%-4zu min=%9.3f med=%9.3f p95=%9.3f max=%9.3f ms%s%s\n", label.c_str(), summary.count, summary.min, summary.median,
        summary.p95, summary.max, extra.empty() ? "" : "  ", extra.c_str());
}

std::string MiB(std::size_t bytes) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2fMiB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return text;
}

// ---------------------------------------------------------------------------------------------------------------------
// The rig: the real v3 dispatcher and session on the made-up stage 2, with a pair capture that ends at once and keeps the start of Live View
// for the person who puts the result away (hold_live_for_result), as agent_stage3_fixture_agreement_tests.cpp does.
// ---------------------------------------------------------------------------------------------------------------------
WpdAgentStillCaptureCompletion PairCompletionOf(const std::string& run) {
    WpdAgentStillCaptureCompletion completion;
    completion.result.run_id = run;
    completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
    completion.result.camera_side = WpdAgentV3CameraSide::Complete;
    completion.result.choices = {WpdAgentV3Choice::Retake};
    completion.result.rows = {{"result", "原画像を保存しました"}};
    completion.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
        {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
    completion.may_restart = true;
    return completion;
}

std::string PressId(unsigned sequence) {
    const auto id = std::to_string(sequence);
    return std::string(32 - id.size(), '0') + id;
}

class BenchRig {
    Sandbox sandbox_;
    records::TrustedRecordRoot root_;

public:
    BenchRig(std::function<D810CaptureHoldDecision()> journal, bool hold_live) : root_(records::TrustedRecordRoot::ForKnownFolder()) {
        live.capture_transitions = true;
        WpdAgentStage3Boundaries<FakeStage2> boundaries{root_, [] { return kRegistration; }};
        boundaries.settings_write_hold = [reader = std::move(journal)] { return reader(); };
        boundaries.capture_ready = [](FakeStage2&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.freeze_capture = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
                                        WpdAgentStillClock::time_point, std::uint32_t) { return std::optional{Job(id)}; };
        boundaries.before_capture_restart = [] {};
        boundaries.hold_live_for_result = hold_live;
        session.emplace(boundaries, live);
        dispatcher.emplace(*session, 1, [] { return true; });
        const auto initial = StateOf(StateWire());
        Check(!initial.holds.empty(), "the new root has its first hold");
        WpdAgentV3Request release;
        release.request_id = "bench-release";
        release.operation = WpdAgentV3Operation::Press;
        release.press = Press::ReleaseCameraHold;
        release.press_id = PressId(++sequence);
        release.seen_hold_serial = initial.holds.front().hold_serial;
        const auto wire = dispatcher->Handle(BuildWpdAgentV3Request(release));
        const auto received = ParseWpdAgentV3Response(wire, WpdAgentV3ResponseExpectation::ForPress(release.request_id, WpdAgentV3PressPayloadOf(release)));
        Check(received.ok && received.response.success, "the synthetic root is acknowledged");
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
    }
    BenchRig(const BenchRig&) = delete;
    BenchRig& operator=(const BenchRig&) = delete;

    static std::string StateWire() {
        WpdAgentV3Request request;
        request.request_id = "bench-state";
        request.operation = WpdAgentV3Operation::State;
        return BuildWpdAgentV3Request(request);
    }
    static std::string CompositeWire() {
        WpdAgentV3Request request;
        request.request_id = "bench-composite";
        request.operation = WpdAgentV3Operation::CompositeFrame;
        return BuildWpdAgentV3Request(request);
    }
    WpdAgentV3StatePayload StateOf(const std::string& wire) {
        const auto response = ParseWpdAgentV3Response(dispatcher->Handle(wire), WpdAgentV3ResponseExpectation::ForState("bench-state", kAliases));
        Check(response.ok && response.response.success, "the dispatcher answers a valid state");
        return std::get<WpdAgentV3StatePayload>(response.response.payload);
    }

    // One capture of the pair to its result, then the press that puts the result away. Returns the time of that press, or nothing and the reason.
    std::optional<double> DismissOnce(std::string& reason) {
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        live.finish_live_close = false;
        WpdAgentV3Request capture;
        capture.request_id = "bench-press";
        capture.operation = WpdAgentV3Operation::Press;
        capture.press = Press::CapturePair;
        capture.press_id = PressId(++sequence);
        capture.seen_serial = 0;
        const auto taken = ParseWpdAgentV3Response(dispatcher->Handle(BuildWpdAgentV3Request(capture)),
            WpdAgentV3ResponseExpectation::ForPress(capture.request_id, WpdAgentV3PressPayloadOf(capture)));
        if (!taken.ok || !taken.response.success) {
            reason = "the pair capture press was refused";
            return std::nullopt;
        }
        live.finish_live_close = true;
        std::optional<std::string> run;
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{3}; WpdAgentStillClock::now() < end;) {
            dispatcher->Tick();
            const auto state = StateOf(StateWire());
            if (state.capture.status == WpdAgentV3CaptureStatus::Ended) {
                if (state.capture.result) run = state.capture.result->run_id;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        if (!run) {
            reason = "the capture did not end with a result";
            return std::nullopt;
        }
        WpdAgentV3Request dismiss;
        dismiss.request_id = "bench-dismiss";
        dismiss.operation = WpdAgentV3Operation::Press;
        dismiss.press = Press::DismissResult;
        dismiss.press_id = PressId(++sequence);
        dismiss.dismiss_run_id = *run;
        const auto wire = BuildWpdAgentV3Request(dismiss);
        std::string answer;
        const double ms = TimeMs([&] { answer = dispatcher->Handle(wire); });
        g_sink = g_sink + answer.size();
        return ms;
    }

    FakeLive live;
    std::optional<Session> session;
    std::optional<Dispatcher> dispatcher;
    unsigned sequence{100};

private:
    WpdAgentStillCaptureJob Job(const records::RunId& id) {
        WpdAgentStillCaptureJob job;
        job.run = [run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) { return PairCompletionOf(run); };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return job;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// The scenes.
// ---------------------------------------------------------------------------------------------------------------------
struct JournalSize {
    const char* name;
    std::size_t bytes; // 0: no file
    std::size_t rounds;
};
constexpr std::array<JournalSize, 5> kJournalSizes{{{"none", 0, 60}, {"4KiB", 4U * 1024U, 60}, {"1MiB", 1U * 1024U * 1024U, 30},
    {"4MiB", 4U * 1024U * 1024U, 15}, {"16MiB", 16U * 1024U * 1024U - 4096U, 10}}};

// 1. State, with the journal read the way the product reads it.
void SceneState(const JournalFolder& folder) {
    std::puts("\n== 1. state: one Handle call (the lock is held for all of it) ==");
    fs::path journal = folder.Path() / "journal-none.txt";
    BenchRig rig([&] { return ReadJournalLike(journal); }, false);
    const auto wire = BenchRig::StateWire();
    for (const bool running : {true, false}) {
        rig.live.camera = running ? WpdAgentCameraState::Live : WpdAgentCameraState::Stopped;
        rig.live.start_allowed = !running;
        for (const auto& size : kJournalSizes) {
            if (size.bytes != 0) {
                journal = folder.Path() / (std::string("journal-") + size.name + ".txt");
                WriteJournal(journal, size.bytes);
            } else {
                journal = folder.Path() / "journal-none.txt";
            }
            for (int warm = 0; warm < 2; ++warm) g_sink = g_sink + rig.dispatcher->Handle(wire).size();
            const auto reads_before = g_journal_reads.load();
            const auto bytes_before = g_journal_bytes.load();
            std::vector<double> times;
            for (std::size_t round = 0; round < size.rounds; ++round) times.push_back(TimeMs([&] { g_sink = g_sink + rig.dispatcher->Handle(wire).size(); }));
            const auto reads = g_journal_reads.load() - reads_before;
            const auto bytes = g_journal_bytes.load() - bytes_before;
            char extra[160];
            std::snprintf(extra, sizeof extra, "journal=%s reads/state=%.2f bytes/state=%s", size.name,
                static_cast<double>(reads) / static_cast<double>(size.rounds), MiB(static_cast<std::size_t>(bytes / size.rounds)).c_str());
            Print(std::string("state live=") + (running ? "on " : "off"), times, extra);
        }
    }

    std::puts("   the journal read and the parse, apart (one pass each):");
    for (const auto& size : kJournalSizes) {
        if (size.bytes == 0) continue;
        const auto file = folder.Path() / (std::string("journal-") + size.name + ".txt");
        bool readable = true;
        std::optional<std::string> text;
        std::vector<double> reads, parses;
        for (std::size_t round = 0; round < size.rounds; ++round) reads.push_back(TimeMs([&] { text = ReadJournalBytes(file, readable); }));
        Check(text.has_value(), "the made-up journal is read");
        D810CaptureBlock block = D810CaptureBlock::Unreadable;
        for (std::size_t round = 0; round < size.rounds; ++round) {
            parses.push_back(TimeMs([&] { block = SettingsWriteHoldsCapture(std::optional<std::string_view>(*text), true).block; }));
        }
        char extra[96];
        std::snprintf(extra, sizeof extra, "file=%s block=%d (0 means none)", MiB(text->size()).c_str(), static_cast<int>(block));
        Print(std::string("journal read only   ") + size.name, reads, extra);
        Print(std::string("journal parse only  ") + size.name, parses, extra);
    }
}

// 2. CompositeFrame, with the copies of the stage 2 session.
struct PictureSize {
    const char* name;
    std::uint32_t width, height;
    std::size_t jpeg_bytes, pixel_bytes;
};
constexpr std::array<PictureSize, 3> kPictures{{{"mid  1024x426 jpeg  64KiB", 1024, 426, 64U * 1024U, 1024U * 426U * 4U},
    {"max  1024x1024 jpeg 192KiB", 1024, 1024, 192U * 1024U, 1024U * 1024U * 4U},
    {"cap  1024x1024 jpeg 256KiB", 1024, 1024, 256U * 1024U, 1024U * 1024U * 4U}}};

void SceneComposite(const JournalFolder&) {
    std::puts("\n== 2. compositeFrame: one Handle call (the lock is held for all of it) ==");
    BenchRig rig([] { return SettingsWriteHoldsCapture(std::nullopt, true); }, false);
    const auto wire = BenchRig::CompositeWire();
    for (const auto& picture : kPictures) {
        rig.live.picture = MakePicture(picture.width, picture.height, picture.jpeg_bytes, picture.pixel_bytes);
        rig.live.picture_ready = true;
        for (const bool current : {true, false}) {
            rig.live.model_current = current;
            std::size_t answer_bytes = 0;
            for (int warm = 0; warm < 3; ++warm) answer_bytes = rig.dispatcher->Handle(wire).size();
            std::vector<double> times;
            for (int round = 0; round < 100; ++round) times.push_back(TimeMs([&] { answer_bytes = rig.dispatcher->Handle(wire).size(); }));
            char extra[160];
            std::snprintf(extra, sizeof extra, "model=%s answer=%s", current ? "now(jpeg x2 + pixels)" : "one jpeg copy", MiB(answer_bytes).c_str());
            Print(std::string("composite ") + picture.name, times, extra);
        }
        // The parts: the building of the answer from a span (no copy of the JPEG), and plain copies of the same bytes.
        std::vector<double> built, jpeg_copy, pixel_copy;
        for (int round = 0; round < 100; ++round) {
            built.push_back(TimeMs([&] {
                const auto text = BuildWpdAgentV3CompositeFrameResponse("bench-composite", 1, 0, rig.live.picture.width, rig.live.picture.height,
                    rig.live.picture.width / 2U, rig.live.picture.jpeg);
                g_sink = g_sink + text.size();
            }));
            jpeg_copy.push_back(TimeMs([&] {
                const std::vector<std::uint8_t> copy = rig.live.picture.jpeg;
                g_sink = g_sink + copy.back();
            }));
            pixel_copy.push_back(TimeMs([&] {
                const std::vector<std::uint8_t> copy = rig.live.picture.pixels;
                g_sink = g_sink + copy.back();
            }));
        }
        Print("  build answer only (base64 + quote)", built, std::string("jpeg=") + MiB(picture.jpeg_bytes));
        Print("  one jpeg copy", jpeg_copy);
        Print("  one pixel copy", pixel_copy, std::string("pixels=") + MiB(picture.pixel_bytes));
    }
}

// 3. DismissResult, the share of the v3 session (the made-up stage 2 starts at once).
void SceneDismiss(const JournalFolder& folder) {
    std::puts("\n== 3. dismissResult: one Handle call, the made-up stage 2 starts at once (the v3 session's own share only) ==");
    for (const auto& size : {kJournalSizes[1], kJournalSizes[3]}) {
        fs::path journal = folder.Path() / "journal-none.txt";
        if (size.bytes != 0) {
            journal = folder.Path() / (std::string("journal-dismiss-") + size.name + ".txt");
            WriteJournal(journal, size.bytes);
        }
        try {
            BenchRig rig([&] { return ReadJournalLike(journal); }, true);
            std::vector<double> times;
            std::string reason;
            const auto reads_before = g_journal_reads.load();
            for (int round = 0; round < 10; ++round) {
                const auto ms = rig.DismissOnce(reason);
                if (!ms) break;
                times.push_back(*ms);
            }
            char extra[160];
            std::snprintf(extra, sizeof extra, "journal=%s starts sent=%u journal reads over the cycles=%llu%s%s", size.name, rig.live.start_count,
                static_cast<unsigned long long>(g_journal_reads.load() - reads_before), reason.empty() ? "" : " stopped: ", reason.c_str());
            Print("dismissResult", times, extra);
        } catch (const std::exception& error) {
            std::printf("dismissResult journal=%s: the rig could not be driven: %s\n", size.name, error.what());
        }
    }
}

// 4. Tick.
void SceneTick(const JournalFolder& folder) {
    std::puts("\n== 4. tick: one call (the tick thread of the Agent calls it every 50 ms under the same lock) ==");
    fs::path journal = folder.Path() / "journal-4MiB.txt";
    BenchRig rig([&] { return ReadJournalLike(journal); }, false);
    for (const bool running : {true, false}) {
        rig.live.camera = running ? WpdAgentCameraState::Live : WpdAgentCameraState::Stopped;
        rig.live.start_allowed = !running;
        const auto reads_before = g_journal_reads.load();
        std::vector<double> times;
        for (int round = 0; round < 200; ++round) times.push_back(TimeMs([&] { rig.dispatcher->Tick(); }));
        char extra[96];
        std::snprintf(extra, sizeof extra, "journal=4MiB reads/tick=%.2f",
            static_cast<double>(g_journal_reads.load() - reads_before) / 200.0);
        Print(std::string("tick live=") + (running ? "on " : "off"), times, extra);
    }
}

// 5. The three callers together, at the rates of the client. The time of a call is taken from before it to after it: a call that waited for the
// lock shows the wait.
void SceneContention(const JournalFolder& folder) {
    std::puts("\n== 5. contention: state every 100 ms, compositeFrame every 80 ms, tick every 50 ms, together, for 5 seconds ==");
    const auto& picture = kPictures[2];
    const auto journal = folder.Path() / "journal-4MiB.txt";
    for (const bool current : {true, false}) {
        BenchRig rig([&] { return ReadJournalLike(journal); }, false);
        rig.live.picture = MakePicture(picture.width, picture.height, picture.jpeg_bytes, picture.pixel_bytes);
        rig.live.picture_ready = true;
        rig.live.model_current = current;
        const auto state_wire = BenchRig::StateWire();
        const auto composite_wire = BenchRig::CompositeWire();
        std::vector<double> state_times, composite_times, tick_times;
        std::atomic<bool> stop{false};
        const auto loop = [&](std::chrono::milliseconds period, std::vector<double>& times, const std::function<void()>& call) {
            auto next = BenchClock::now();
            while (!stop.load()) {
                times.push_back(TimeMs(call));
                next += period;
                std::this_thread::sleep_until(next);
            }
        };
        const auto started = BenchClock::now();
        std::thread state_thread([&] { loop(std::chrono::milliseconds{100}, state_times, [&] { g_sink = g_sink + rig.dispatcher->Handle(state_wire).size(); }); });
        std::thread composite_thread([&] { loop(std::chrono::milliseconds{80}, composite_times, [&] { g_sink = g_sink + rig.dispatcher->Handle(composite_wire).size(); }); });
        std::thread tick_thread([&] { loop(std::chrono::milliseconds{50}, tick_times, [&] { rig.dispatcher->Tick(); }); });
        std::this_thread::sleep_for(std::chrono::seconds{5});
        stop = true;
        state_thread.join();
        composite_thread.join();
        tick_thread.join();
        const double elapsed = std::chrono::duration<double, std::milli>(BenchClock::now() - started).count();
        double busy = 0;
        for (const auto* times : {&state_times, &composite_times, &tick_times}) {
            for (const double value : *times) busy += value;
        }
        const std::string model = current ? "model=now " : "model=one-copy ";
        Print(model + "state     (journal 4MiB)", state_times);
        Print(model + "composite (jpeg 256KiB)", composite_times);
        Print(model + "tick", tick_times);
        std::printf("   %ssum of call times / elapsed = %.1f%% (a call that waits is counted with its wait)\n", model.c_str(), 100.0 * busy / elapsed);
    }
}

} // namespace

int main(int argc, char* argv[]) {
    std::string only = argc > 1 ? argv[1] : "";
    int failed = 0;
    try {
        JournalFolder folder;
        for (const auto& size : kJournalSizes) {
            if (size.bytes != 0) WriteJournal(folder.Path() / (std::string("journal-") + size.name + ".txt"), size.bytes);
        }
        const std::array<std::pair<const char*, void (*)(const JournalFolder&)>, 5> scenes{{{"state", SceneState}, {"composite", SceneComposite},
            {"dismiss", SceneDismiss}, {"tick", SceneTick}, {"contention", SceneContention}}};
        for (const auto& [name, scene] : scenes) {
            if (!only.empty() && only != name) continue;
            try {
                scene(folder);
            } catch (const std::exception& error) {
                ++failed;
                std::printf("scene %s stopped: %s\n", name, error.what());
            }
        }
    } catch (const std::exception& error) {
        std::printf("the bench could not start: %s\n", error.what());
        return 1;
    }
    std::printf("\ndone (%d scenes stopped early); sink=%llu\n", failed, static_cast<unsigned long long>(g_sink));
    return 0;
}
