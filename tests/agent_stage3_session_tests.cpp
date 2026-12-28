#include "a0/phase0/experimental/live_placement.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_rig_layout.hpp"
#include "rig_turn_cases.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area_session.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_session.hpp"
#include "record_root_test_seam.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>
#include <variant>

namespace {
namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
using namespace a0::phase0::experimental;
using Code = WpdAgentV3PressCode;
using Press = WpdAgentV3Press;
using Expect = WpdAgentV3ResponseExpectation;

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};
const std::string kRegistration(64, 'a');
const std::string kNewRegistration(64, 'b');

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// The message of a check that is made of the name of a case and of what it checks.
void Check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

class Sandbox final {
public:
    Sandbox() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = parent_ / ("a0-agent-v3-" + std::to_string(stamp));
        Check(fs::create_directory(directory_), "test storage is exclusive");
        records::test_seam::SetKnownFolderBase(directory_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }

    ~Sandbox() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-agent-v3-")) {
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

// A camera of the running Live session as the focus entrance sees it: its alias, its lock, its frame count, the focus mode it read and its
// turn (the product camera's, with its own gate). No body: the turn is never run here (wpd_product_live_focus_camera_tests.cpp runs it).
struct FakeFocusCamera {
    explicit FakeFocusCamera(std::string name) : alias(std::move(name)) {}
    std::string alias;
    std::mutex mutex;
    std::uint64_t frames{};
    DWORD focus_mode{};
    WpdProductLiveGate gate;
    ProductLiveFocusTurn turn{gate};
    ProductLiveFocusTurn& FocusTurn() { return turn; }
    // The worker decoded a frame: the count, and the turn given back with the time of the frame.
    void Decoded() {
        {
            std::lock_guard lock(mutex);
            ++frames;
        }
        Check(turn.BeginFrame(), "the worker takes the turn for a frame");
        turn.EndFrame(ProductLiveFocusTurn::Clock::now());
    }

    // The move of the AF frame (wpd_product_live_af_area_session.hpp reads this surface): the newest frame stored with the header of its
    // frame, and the record of the last click. The header is in a space twice the size of the picture, with the AF frame 160 x 120 in the
    // middle of it.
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
    // A decoded frame whose header is usable: the turn and the camera's record of the frame.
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

struct FakeLive {
    // The cameras that VisitRunningCameras gives while Live runs (or, for a test of what is left behind, while it is stopped).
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
    // What the stage 3 session told a stage 2 that can hold the frames of the estimate (FakeStage2WithView): the last word and how often.
    bool estimate_frames_held{};
    unsigned estimate_hold_calls{};
    // What the stage 1 session says (#451): its Live session was not confirmed closed (it then refuses StartLive and StopLive for good),
    // and a Live start, worker or close is under way.
    bool stage1_blocked{};
    bool stage1_working{};
    // Stage 2 still ends the session before (its hand check or its lanes, #457): it refuses StartLive although stage 1 allows it.
    bool session_ending{};
    // The cameras that the search of the running session did not find (#460). Only FakeStage2Absent says them; FakeStage2 never does.
    std::vector<std::string> absent;
    // The placement of the cameras that FakeStage2Rig says (#463), the changes the stage 3 session asked of it and the presses that reached
    // its Press (a Live start or stop; the placement never does).
    a0::m2::experimental::RigPlacement rig_placement;
    std::uint64_t rig_serial{1};
    std::vector<a0::m2::experimental::RigPlacement> rig_changes;
    bool rig_saved{true};
    // The record of the placement could not be read when the stage 2 session started (#464 M-2), and a check of a hand step runs (the
    // scene of the estimate, #464 M-7). FakeStage2Rig says them; the other fakes never do.
    bool rig_record_unreadable{false};
    bool rig_hand_busy{false};
    // Hand steps wait in the queue or are not drawn yet while no check runs (#304): they stay until the next start of Live. HandBusy says
    // them, the end of the session before does not.
    bool rig_hand_waits{false};
    unsigned stage2_presses{};
    // The full State of FakeStage2Rig was built this often (#465 Q1: the answer to rigLayout builds none).
    unsigned stage2_state_reads{};
    // Whether the view of the placement says it calibrated, and what the condition files say (#465 Q2): the view keeps its copy until the stage 3
    // session tells FakeStage2Rig to forget it (ForgetRigCondition, counted), as the product's stage 2 keeps the condition it read.
    bool rig_calibrated{true};
    bool rig_files_calibrated{true};
    // The placement that the condition of the settings folder was calibrated for (#463). When set, FakeStage2Rig says the view as the
    // product's stage 2 session does: calibrated at that placement; at any other one not calibrated and either uncovered (no condition can be
    // made for it) or, with rig_other_placement_drawable, drawn with a provisional condition (not uncovered). Unset: the view is
    // rig_calibrated and never uncovered, as before.
    std::optional<a0::m2::experimental::RigPlacement> rig_condition_placement;
    bool rig_other_placement_drawable{false};
    unsigned rig_forgets{};
    // The view of the position machine that FakeStage2RigWithView says (#465 Q3). Empty: no runtime.
    std::optional<LivePlacementView> rig_placement_view;
};

class FakeStage2 {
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
            // A failed camera carries its sentence (the state of the pipe requires one).
            if (live_.camera == WpdAgentCameraState::Failed) camera.failure_text = "ライブを続けられませんでした";
            if (live_.frame_age_ms) {
                camera.frame_count = 1;
                camera.frame_age_ms = live_.frame_age_ms;
            }
            state.cameras.push_back(camera);
            state.level.push_back({alias, "カメラ", WpdAgentV2LevelMark::None, "水準器"});
        }
        const bool running = live_.camera == WpdAgentCameraState::Live;
        const bool start = live_.start_allowed && !live_.session_ending;
        const char* start_reason = live_.start_allowed ? "ライブを停止しています。終わるまでお待ちください" : "ライブを開始できません";
        state.presses = {{WpdAgentV2Press::StartLive, start, start ? "" : start_reason},
            {WpdAgentV2Press::StopLive, running, running ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, running, running ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.placement = live_.placement;
        state.step_cameras = {{"CAM-B", "右の映像"}};
        return state;
    }
    // The stage 1 session's block and workers (LiveBlocked and LiveWorkersIdle): the session offers readSendsEnded because of them.
    bool LiveBlocked() const { return live_.stage1_blocked; }
    bool LiveWorkersIdle() const { return !live_.stage1_working; }
    bool Press(const WpdAgentV2Request& request) {
        if (!live_.capture_transitions) return false;
        // The stage 1 session that was not confirmed closed refuses StartLive and StopLive.
        if (live_.stage1_blocked) return false;
        if (request.press == WpdAgentV2Press::StopLive && live_.camera == WpdAgentCameraState::Live) {
            ++live_.stop_count;
            live_.camera = WpdAgentCameraState::Stopping;
            live_.start_allowed = false;
            return true;
        }
        if (request.press == WpdAgentV2Press::StartLive && live_.start_allowed && !live_.session_ending) {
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
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() {
        return WpdAgentV2Rejection::CompositeFrameUnavailable;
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
    // The cameras of the present session, also after they stopped (until the end is acknowledged).
    template<class Visit>
    bool VisitPresentCameras(Visit&& visit) {
        for (std::size_t index = 0; index < live_.focus_cameras.size(); ++index) visit(index, *live_.focus_cameras[index]);
        return !live_.focus_cameras.empty();
    }

    FakeLive& live_;
};

// A stage 2 that says what the stage 2 session says (#457): whether the camera sessions are closed (stage 1's own judgment, whatever stage 2 waits for)
// apart from whether StartLive may be pressed (the row, which also holds the wait). FakeStage2 has neither word, as a stage 2 that cannot say.
class FakeStage2Ending : public FakeStage2 {
public:
    using FakeStage2::FakeStage2;
    bool LiveSessionsClosed() { return live_.start_allowed; }
    bool LiveStartWaitsForSessionEnd() const { return live_.session_ending; }
};

// A stage 2 that says which cameras the search did not find (#460), as the product's stage 2 session does: those cameras are stopped with no
// frame, their level row says that they were not found, the position steps are refused with the sentence of one camera and the composite
// says why it is not made. With no camera in `live.absent` it is FakeStage2 exactly.
class FakeStage2Absent : public FakeStage2 {
public:
    using FakeStage2::FakeStage2;
    std::vector<std::string> AbsentAliases() { return live_.absent; }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        auto base = FakeStage2::State();
        auto* payload = std::get_if<WpdAgentV2StatePayload>(&base);
        if (payload == nullptr || live_.absent.empty()) return base;
        for (auto& camera : payload->cameras) {
            if (std::ranges::find(live_.absent, camera.alias) == live_.absent.end()) continue;
            camera.state = WpdAgentCameraState::Stopped;
            camera.frame_count = 0;
            camera.frame_age_ms.reset();
        }
        for (auto& level : payload->level) {
            if (std::ranges::find(live_.absent, level.alias) != live_.absent.end()) level.text = std::string(capture_stage_text::kCameraNotFoundText);
        }
        for (auto& press : payload->presses) {
            if (press.press != WpdAgentV2Press::StepPosition) continue;
            press.allowed = false;
            press.reason = std::string(capture_stage_text::kOneCameraPressReasonText);
        }
        payload->composite.rows.push_back({"status", std::string(capture_stage_text::kOneCameraCompositeStatusText)});
        return base;
    }
};

// What the stage 3 session reads of the placement of the cameras (#463): the view and the answer of a change. Only the members it reads.
struct FakeRigView {
    a0::m2::experimental::RigPlacement placement;
    bool calibrated{true};
    bool uncovered{false};
    bool record_unreadable{false};
    std::uint64_t serial{1};
};
struct FakeRigChange {
    bool saved{true};
    std::uint32_t number{0};
    std::uint64_t serial{0};
};

// A stage 2 that has the placement of the cameras, over the placement kept in FakeLive. It counts the changes it was asked for and the presses
// that reached it, so that a test tells a press that was taken from one that was refused, and a press that sent nothing from one that did.
class FakeStage2Rig : public FakeStage2 {
public:
    using FakeStage2::FakeStage2;
    FakeRigView RigView() {
        if (live_.rig_condition_placement) {
            const bool own = live_.rig_placement == *live_.rig_condition_placement;
            return {live_.rig_placement, own, !own && !live_.rig_other_placement_drawable, live_.rig_record_unreadable, live_.rig_serial};
        }
        return {live_.rig_placement, live_.rig_calibrated, false, live_.rig_record_unreadable, live_.rig_serial};
    }
    bool HandBusy() const { return live_.rig_hand_busy || live_.rig_hand_waits; }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        ++live_.stage2_state_reads;
        return FakeStage2::State();
    }
    // The states of the cameras alone, as the product's stage 2 session gives them (the cameras of State, without the rest).
    std::vector<WpdAgentCameraState> LiveCameraStates() { return {live_.camera, live_.camera}; }
    void ForgetRigCondition() {
        ++live_.rig_forgets;
        live_.rig_calibrated = live_.rig_files_calibrated;
    }
    FakeRigChange ChangeRigLayout(const a0::m2::experimental::RigPlacement& placement) {
        live_.rig_changes.push_back(placement);
        live_.rig_placement = placement;
        ++live_.rig_serial;
        return {live_.rig_saved, live_.rig_saved ? static_cast<std::uint32_t>(live_.rig_changes.size()) : 0U, live_.rig_serial};
    }
    bool Press(const WpdAgentV2Request& request) {
        ++live_.stage2_presses;
        return FakeStage2::Press(request);
    }
};

// FakeStage2Rig with the view of the position machine and the two words of the end of a session (#465 Q3): whether the camera sessions are
// closed (stage 1's own judgment) and whether the session before still ends, as FakeStage2Ending says them.
class FakeStage2RigWithView : public FakeStage2Rig {
public:
    using FakeStage2Rig::FakeStage2Rig;
    [[nodiscard]] std::optional<LivePlacementView> PlacementView() const { return live_.rig_placement_view; }
    bool LiveSessionsClosed() { return live_.start_allowed; }
    // As the product's stage 2 says it: a check of a hand step that runs holds the start of Live like the session that ends.
    bool LiveStartWaitsForSessionEnd() const { return live_.session_ending || live_.rig_hand_busy; }
};

using Session = WpdCameraAgentV3Session<FakeStage2>;
using Dispatcher = WpdCameraAgentV3Dispatcher<Session>;
using SessionEnding = WpdCameraAgentV3Session<FakeStage2Ending>;
using DispatcherEnding = WpdCameraAgentV3Dispatcher<SessionEnding>;

template<class AnyDispatcher>
WpdAgentV3StatePayload State(AnyDispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-state";
    request.operation = WpdAgentV3Operation::State;
    const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForState(request.request_id, kAliases));
    Check(response.ok && response.response.success, "dispatcher returned a valid state");
    return std::get<WpdAgentV3StatePayload>(response.response.payload);
}

template<class AnyDispatcher>
WpdAgentV3Response SendPress(AnyDispatcher& dispatcher, Press press, std::uint32_t serial, unsigned sequence, std::string alias = {}) {
    WpdAgentV3Request request;
    request.request_id = "test-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press = press;
    const auto id = std::to_string(sequence);
    request.press_id = std::string(32 - id.size(), '0') + id;
    request.camera_alias = std::move(alias);
    if (press == Press::ReleaseCameraHold) request.seen_hold_serial = serial;
    else if (press == Press::ApproveCaptureSettings) request.seen_settings_serial = serial;
    else if (press == Press::CapturePair || press == Press::ReturnToAutomatic || press == Press::StepPosition || press == Press::AutoAdjust ||
        press == Press::CaptureOne)
        request.seen_serial = serial;
    const auto wire = dispatcher.Handle(BuildWpdAgentV3Request(request));
    Check(wire.find("do-not-return-this-path") == std::string::npos, "callback error does not enter the pipe");
    Check(wire.find(kRegistration) == std::string::npos && wire.find(kNewRegistration) == std::string::npos,
        "registration digest does not enter the pipe");
    const auto received = ParseWpdAgentV3Response(wire, Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
    Check(received.ok, "dispatcher returned a valid press answer");
    return received.response;
}

void Refused(const WpdAgentV3Response& response, Code code) {
    const auto* refusal = std::get_if<WpdAgentV3RefusalPayload>(&response.payload);
    Check(!response.success && refusal && refusal->code == code, "press has the specified refusal");
}

template<class AnyDispatcher>
WpdAgentV3RecordingDestinationPreparation Preparation(AnyDispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "preparation-state";
    request.operation = WpdAgentV3Operation::RecordingDestinationPreparation;
    const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForRecordingDestinationPreparation(request.request_id, kAliases));
    Check(response.ok && response.response.success, "dispatcher returned the preparation state");
    return std::get<WpdAgentV3RecordingDestinationPreparation>(response.response.payload);
}

void TestRecordingDestinationPreparation() {
    using Status = WpdAgentV3RecordingDestinationPreparationStatus;
    using Result = RecordingDestinationPreparationStatus;
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    bool journal_blocked = false;
    std::mutex mutex;
    std::condition_variable_any worker_gate;
    bool finish_worker = false;
    std::atomic<unsigned> calls{0};
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [&] {
        return SettingsWriteHoldsCapture(journal_blocked ? std::optional<std::string_view>("incomplete") : std::nullopt, true);
    };
    Session standard(boundaries, live);
    Check(!standard.SupportsRecordingDestinationPreparation(), "the standard session has no recording destination worker");
    boundaries.prepare_recording_destination = [&](std::string_view digest, std::stop_token stop, WpdAgentStillClock::time_point deadline) {
        Check(digest == kRegistration && deadline > WpdAgentStillClock::now(), "the worker receives a pinned digest and expires");
        ++calls;
        std::unique_lock lock(mutex);
        Check(worker_gate.wait_for(lock, stop, std::chrono::seconds{3}, [&] { return finish_worker; }),
            "this worker completes only when released by the test");
        return RecordingDestinationPreparationPairResult{
            RecordingDestinationPreparationResult{Result::PreparedCameraMemory},
            RecordingDestinationPreparationResult{Result::AlreadyCameraMemory}};
    };
    // The focus entrance is connected, with no camera of a running Live session: the preparation is judged as without it.
    InstallProductLiveFocus(boundaries, [] { return true; });
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Check(!Preparation(dispatcher).allowed, "an unacknowledged hold disables preparation");
    Refused(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 1), Code::CameraHold);
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, State(dispatcher).holds.front().hold_serial, 2).success,
        "the operator acknowledges the test root before enabling preparation");
    live.start_allowed = false;
    Refused(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 3), Code::LiveRunning);
    live.start_allowed = true;
    journal_blocked = true;
    Refused(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 4), Code::SettingsWriteHold);
    journal_blocked = false;
    Check(calls.load() == 0 && Preparation(dispatcher).allowed, "only two fully closed and unheld cameras can prepare");
    Check(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 5).success &&
        Preparation(dispatcher).status == Status::Running, "an accepted press starts exactly one asynchronous job");
    Check(std::ranges::none_of(State(dispatcher).presses, &WpdAgentV3PressStatus::allowed),
        "all regular controls are disabled while a preparation may hold a connection");
    {
        const auto preparing = State(dispatcher);
        Check(preparing.presses.size() == kWpdAgentV3Presses.size() && preparing.focus.size() == kAliases.size() &&
            std::ranges::all_of(preparing.focus, [](const WpdAgentV3FocusRow& row) {
                return !row.auto_focus.allowed && !row.focus_near.allowed && !row.focus_far.allowed &&
                    row.auto_focus.reason == "2台の記録先を準備しています。" && row.focus_near.reason == row.auto_focus.reason &&
                    row.focus_far.reason == row.auto_focus.reason;
            }), "while the recording destination is prepared, the three focus actions of every camera are refused with its reason");
        Check(SendPress(dispatcher, Press::AutoFocus, 0, 9, "CAM-B").result_code == "AgentFailure",
            "a focus press cannot interrupt the preparation");
        const auto auto_adjust = std::ranges::find(preparing.presses, Press::AutoAdjust, &WpdAgentV3PressStatus::press);
        Check(auto_adjust != preparing.presses.end() && !auto_adjust->allowed && auto_adjust->reason == "2台の記録先を準備しています。",
            "while the recording destination is prepared, the button \"自動調整\" is refused with its reason");
        Check(SendPress(dispatcher, Press::AutoAdjust, 0, 10).result_code == "AgentFailure",
            "the button \"自動調整\" cannot interrupt the preparation");
    }
    Check(SendPress(dispatcher, Press::StartLive, 0, 6).result_code == "AgentFailure" &&
        SendPress(dispatcher, Press::CapturePair, 0, 7).result_code == "AgentFailure" &&
        SendPress(dispatcher, Press::ApproveCaptureSettings, 1, 8).result_code == "AgentFailure",
        "regular controls cannot interrupt the job");
    Refused(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 20), Code::CaptureRunning);
    {
        std::lock_guard lock(mutex);
        finish_worker = true;
    }
    worker_gate.notify_all();
    const auto finish_by = WpdAgentStillClock::now() + std::chrono::seconds{2};
    auto prepared = Preparation(dispatcher);
    while (prepared.status == Status::Running && WpdAgentStillClock::now() < finish_by) {
        dispatcher.Tick();
        prepared = Preparation(dispatcher);
        std::this_thread::yield();
    }
    Check(prepared.status == Status::Finished && !prepared.allowed && calls.load() == 1 && prepared.rows.size() == 2 &&
        prepared.rows[0].alias == "CAM-A" && prepared.rows[1].alias == "CAM-B" && !prepared.rows[0].text.empty() &&
        !prepared.rows[1].text.empty() && live.start_count == 0, "only the completed result is shown and Live View does not restart");
    Check(!SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 21).success,
        "even a new press id cannot prepare a second time in one agent run");
    Check(SendPress(dispatcher, Press::StartLive, 0, 22).success && live.start_count == 1,
        "confirmed close allows a normal Live View start after preparation");
}

void TestRecordingDestinationShutdown() {
    using Status = WpdAgentV3RecordingDestinationPreparationStatus;
    using Result = RecordingDestinationPreparationStatus;
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    std::atomic<bool> stop_seen{false};
    std::mutex mutex;
    std::condition_variable_any worker_gate;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.prepare_recording_destination = [&](std::string_view, std::stop_token stop, WpdAgentStillClock::time_point) {
        std::unique_lock lock(mutex);
        worker_gate.wait_for(lock, stop, std::chrono::seconds{2}, [] { return false; });
        stop_seen.store(stop.stop_requested());
        return RecordingDestinationPreparationPairResult{std::nullopt,
            RecordingDestinationPreparationResult{Result::CloseUnconfirmed}};
    };
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, State(dispatcher).holds.front().hold_serial, 1).success,
        "the synthetic root is acknowledged before shutdown testing");
    Check(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 2).success,
        "the worker may own a connection before shutdown");
    Check(!dispatcher.Shutdown() && dispatcher.SessionFaulted() && stop_seen.load(),
        "shutdown requests stop and waits, but an unconfirmed close cannot release the process lease");
    const auto prepared = session.RecordingDestinationPreparation();
    Check(prepared.status == Status::Finished && !prepared.allowed &&
        prepared.rows[0].text == "未実施です。" && prepared.rows[1].text == "カメラとの接続が閉じたことを確認できませんでした。",
        "the unconfirmed close and the untouched other camera remain visible by alias");
    const auto state = std::get<WpdAgentV3StatePayload>(session.State());
    Check(std::ranges::none_of(state.presses, &WpdAgentV3PressStatus::allowed),
        "no regular control can be re-enabled by an unconfirmed close");
}

WpdAgentCaptureSettingsValues KnownSettings() {
    // All data is synthetic. The fixed-order arrays include each PTP property's actual encoded length.
    return {{{0}, {2}, {10, '7', 0, '3', 0, '6', 0, '0', 0, 'x', 0, '4', 0, '9', 0, '1', 0, '2', 0, 0, 0}, {1},
        {1, 0}, {0}, {100, 0}, {125, 0, 0, 0}, {32, 3}, {2, 0}, {2, 0}}};
}

void TestFocusSession() {
    const Sandbox sandbox;
    FakeLive live;
    bool writing = false, reserved = false;
    unsigned reserves = 0;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [&] {
        return SettingsWriteHoldsCapture(writing ? std::optional<std::string_view>("incomplete synthetic record") : std::nullopt, true);
    };
    boundaries.focus_busy = [&](FakeStage2&) { return reserved; };
    boundaries.focus_view = [&](FakeStage2&, const std::string& alias) {
        WpdAgentV3FocusRow row;
        row.alias = alias;
        const bool running = alias == kAliases.back() && reserved;
        const bool allowed = alias == kAliases.back() && !running;
        const std::string why = allowed ? "" : "前の操作が終わるまで待ってください";
        row.auto_focus = {Press::AutoFocus, allowed, why};
        row.focus_near = {Press::FocusNear, allowed, why};
        row.focus_far = {Press::FocusFar, allowed, why};
        row.status = running ? WpdAgentV3FocusStatus::Running : WpdAgentV3FocusStatus::Idle;
        return row;
    };
    boundaries.reserve_focus = [&](FakeStage2&, const std::string& alias, Press press) {
        Check(alias == kAliases.back() && press == Press::FocusFar && !reserved, "one pending drive for the selected body");
        ++reserves;
        return reserved = true;
    };
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Refused(SendPress(dispatcher, Press::FocusFar, 0, 1, kAliases.back()), Code::LiveNotRunning);
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    live.frame_age_ms = 2000;
    Refused(SendPress(dispatcher, Press::FocusFar, 0, 2, kAliases.back()), Code::FocusUnavailable);
    live.frame_age_ms = 12;
    writing = true;
    Refused(SendPress(dispatcher, Press::FocusFar, 0, 3, kAliases.back()), Code::SettingsWriteHold);
    writing = false;
    const auto state = State(dispatcher);
    Check(state.focus.size() == kAliases.size() && !state.focus.front().focus_far.allowed && state.focus.back().focus_far.allowed,
        "a focus button describes its own body");
    Refused(SendPress(dispatcher, Press::FocusFar, 0, 4, kAliases.front()), Code::FocusUnavailable);
    Check(reserves == 0, "startup and rejected presses drive neither body");
    Check(SendPress(dispatcher, Press::FocusFar, 0, 5, kAliases.back()).success, "target press accepted");
    Check(!SendPress(dispatcher, Press::FocusFar, 0, 5, kAliases.back()).success, "same press not repeated");
    Refused(SendPress(dispatcher, Press::AutoFocus, 0, 6, kAliases.back()), Code::FocusUnavailable);
    Check(reserves == 1 && !State(dispatcher).focus.back().auto_focus.allowed, "busy body has no queue");
}

// The focus entrance of the product Agent (InstallProductLiveFocus) on cameras without a body: the row of each camera, the one reservation
// of a press on the chosen camera, and what a press refuses.
void TestProductFocusEntrance() {
    using Status = WpdAgentV3FocusStatus;
    const Sandbox sandbox;
    FakeLive live;
    FakeFocusCamera camera_a("CAM-A"), camera_b("CAM-B");
    live.focus_cameras = {&camera_a, &camera_b};
    bool lease = true;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    InstallProductLiveFocus(boundaries, [&] { return lease; });
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    const auto allowed = [](const WpdAgentV3FocusRow& row) {
        return static_cast<int>(row.auto_focus.allowed) + static_cast<int>(row.focus_near.allowed) + static_cast<int>(row.focus_far.allowed);
    };
    unsigned sequence = 0;
    const auto refused_everywhere = [&](const char* what) {
        for (const auto press : {Press::AutoFocus, Press::FocusNear, Press::FocusFar})
            Refused(SendPress(dispatcher, press, 0, ++sequence, "CAM-B"), Code::FocusUnavailable);
        Check(!camera_a.turn.Busy() && !camera_b.turn.Busy(), what);
    };
    // The test root starts with a hold; with it up the capture would be refused for the hold first (cameraHold), before the focus.
    const auto initial = State(dispatcher);
    if (!initial.holds.empty()) {
        Check(SendPress(dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, 900).success,
            "the operator acknowledges the test root before the Live view");
    }
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    live.frame_age_ms = 12;

    auto state = State(dispatcher);
    Check(allowed(state.focus[0]) == 0 && allowed(state.focus[1]) == 0 &&
        state.focus[1].auto_focus.reason == kProductLiveFocusWaitingForFrame, "no focus before the turn has a decoded frame");
    refused_everywhere("a start drives nothing: no press is reserved before the first frame");
    camera_a.Decoded();
    camera_b.Decoded();
    state = State(dispatcher);
    Check(allowed(state.focus[0]) == 3 && allowed(state.focus[1]) == 3, "AF-S: AF, near and far on each camera");

    camera_b.focus_mode = 2;
    state = State(dispatcher);
    Check(state.focus[1].auto_focus.allowed && !state.focus[1].focus_near.allowed && !state.focus[1].focus_far.allowed &&
        state.focus[1].focus_near.reason == ProductLiveFocusSentence(LiveFocusText(LiveFocusAction::Near, {LiveFocusResult::NeedsAfS})),
        "AF-F: AF only, the fine drive asks for AF-S");
    Refused(SendPress(dispatcher, Press::FocusNear, 0, ++sequence, "CAM-B"), Code::FocusUnavailable);
    Check(!camera_b.turn.Busy(), "AF-F reserves no fine drive");
    for (const DWORD mode : {3U, 4U, 99U, 0xffffffffU}) {
        camera_b.focus_mode = mode;
        camera_a.Decoded();
        camera_b.Decoded();
        state = State(dispatcher);
        Check(allowed(state.focus[1]) == 0 && allowed(state.focus[0]) == 3, "MF, an unknown and an unread mode drive nothing on that camera only");
        refused_everywhere("MF, an unknown and an unread mode reserve nothing");
    }
    camera_b.focus_mode = 0;

    Check(camera_b.turn.BeginFrame(), "the worker of CAM-B holds the turn for a frame transfer");
    Check(SendPress(dispatcher, Press::FocusNear, 0, ++sequence, "CAM-B").success && camera_b.turn.Busy() && !camera_a.turn.Busy(),
        "a press during a frame transfer is taken at once and waits for the end of that frame");
    Refused(SendPress(dispatcher, Press::AutoFocus, 0, ++sequence, "CAM-B"), Code::FocusUnavailable);
    state = State(dispatcher);
    Check(state.focus[1].status == Status::Running && allowed(state.focus[1]) == 0 && !state.capture.allowed.allowed &&
        state.capture.allowed.reason == ProductLiveFocusSentence(LiveFocusRunningText(LiveFocusAction::Near)),
        "while it waits the camera is busy, a second press is refused, and so is the capture");
    // The capture pressed while the focus press waits is refused (CapturePair has no code of its own for a focus press), and the press
    // that waits is left as it was.
    Refused(SendPress(dispatcher, Press::CapturePair, 0, ++sequence), Code::CompositeNotReady);
    Check(camera_b.turn.Busy() && !camera_a.turn.Busy(), "a refused capture leaves the press that waits as it was");
    camera_b.turn.EndFrame(std::nullopt);
    Check(!camera_b.turn.Busy(), "a failed transfer drops the press that waited: nothing is sent");
    // A press needs a frame younger than two seconds: the worker decodes frames all the time.
    camera_a.Decoded();
    camera_b.Decoded();

    lease = false;
    state = State(dispatcher);
    Check(allowed(state.focus[0]) == 0 && allowed(state.focus[1]) == 0 && state.focus[1].auto_focus.reason == kProductLiveFocusWriterUnknown,
        "without the camera-control lease a settings write cannot be ruled out: no focus");
    refused_everywhere("without the lease nothing is reserved");
    lease = true;

    camera_a.Decoded();
    camera_b.Decoded();
    const auto pressed = ++sequence;
    Check(SendPress(dispatcher, Press::FocusFar, 0, pressed, "CAM-B").success && camera_b.turn.Busy() && !camera_a.turn.Busy(),
        "one press reserves the chosen camera only");
    Check(!SendPress(dispatcher, Press::FocusFar, 0, pressed, "CAM-B").success, "the same press id is not taken twice");
    Refused(SendPress(dispatcher, Press::AutoFocus, 0, ++sequence, "CAM-B"), Code::FocusUnavailable);
    state = State(dispatcher);
    Check(state.focus[1].status == Status::Running && allowed(state.focus[1]) == 0 && allowed(state.focus[0]) == 3,
        "the busy camera says it runs and takes nothing more; the other camera stays free");
    const auto running_sentence = ProductLiveFocusSentence(LiveFocusRunningText(LiveFocusAction::Far));
    Check(!state.capture.allowed.allowed && state.capture.allowed.code == Code::CompositeNotReady &&
        state.capture.allowed.reason == running_sentence && state.focus[1].text == running_sentence,
        "while a press owns a camera the capture is refused with the sentence of the press that runs");
    camera_b.turn.Retire();
    state = State(dispatcher);
    Check(state.focus[1].status == Status::Uncertain && allowed(state.focus[1]) == 0, "a retired turn says the result is not known");
    // After the cameras stopped, only a press whose result is not known keeps its row (ProductLiveFocusUncertainView, run on a real camera
    // in wpd_product_live_focus_camera_tests.cpp); a turn that the stop retired says nothing of the kind.
    live.camera = WpdAgentCameraState::Stopped;
    live.start_allowed = true;
    state = State(dispatcher);
    Check(state.focus[1].status != Status::Uncertain && allowed(state.focus[1]) == 0,
        "after the stop a turn retired without an unknown result does not say that the result is unknown");
}

// A press that still owns a camera keeps the recording destination preparation away (liveRunning), and only that.
void TestPreparationWaitsForFocus() {
    const Sandbox sandbox;
    FakeLive live;
    FakeFocusCamera camera_b("CAM-B");
    std::atomic<unsigned> calls{0};
    WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.prepare_recording_destination = [&](std::string_view, std::stop_token, WpdAgentStillClock::time_point) {
        ++calls;
        return RecordingDestinationPreparationPairResult{};
    };
    InstallProductLiveFocus(boundaries, [] { return true; });
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, State(dispatcher).holds.front().hold_serial, 1).success,
        "the operator acknowledges the test root before preparing");
    Check(Preparation(dispatcher).allowed, "two closed cameras without a press can prepare");
    camera_b.Decoded();
    Check(camera_b.turn.Reserve(LiveFocusAction::AutoFocus, false, false, ProductLiveFocusTurn::Clock::now()), "a press owns CAM-B");
    live.focus_cameras = {&camera_b};
    live.focus_visible_when_stopped = true;
    Check(!Preparation(dispatcher).allowed, "the preparation is not offered while a press owns a camera");
    Refused(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 2), Code::LiveRunning);
    Check(calls.load() == 0, "the preparation worker did not start");
    live.focus_cameras.clear();
    Check(Preparation(dispatcher).allowed, "once no press owns a camera the preparation is offered again");
}

void TestSession() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    auto map = kRegistration;
    FakeLive live;
    bool journal_blocked = false;
    bool throw_from_callback = false;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [&] { return map; },
        [&] { return SettingsWriteHoldsCapture(journal_blocked
            ? std::optional<std::string_view>("incomplete synthetic record") : std::nullopt, true); },
        [&](FakeStage2& stage2, std::uint32_t serial) {
            if (throw_from_callback) throw std::runtime_error("C:/do-not-return-this-path");
            stage2.live_.returned_serial = serial;
            if (serial == stage2.live_.placement.serial)
                stage2.live_.placement = {WpdAgentV2PlacementSource::FixedCondition, serial + 1};
            return true;
        }};
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Check(dispatcher.PeerAllowed(1) && !dispatcher.PeerAllowed(2), "only the named parent is a peer");

    WpdAgentV3Request hello;
    hello.request_id = "first-hello";
    const auto greeting = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(hello)), Expect::ForFirstHello(hello.request_id));
    Check(greeting.ok && greeting.response.success, "hello is a valid stage 3 hello");

    auto state = State(dispatcher);
    Check(state.holds.size() == 1 && state.holds.front().kind == WpdAgentV3HoldKind::RecordsMissing,
        "new roots require the operator's first hold acknowledgement");
    Check(state.settings.status == WpdAgentV3SettingsStatus::Unread && state.settings.settings_serial == 0 &&
        state.capture.status == WpdAgentV3CaptureStatus::None && !state.capture.allowed.allowed, "stage 3 is dormant");
    Check(state.level.front().photo_tilt.state == WpdAgentV3PhotoTiltState::None, "photo tilt remains dormant");
    const auto serial = state.holds.front().hold_serial;
    const auto wrong = serial == kWpdAgentV3MaxCounter ? serial - 1 : serial + 1;
    Refused(SendPress(dispatcher, Press::ReleaseCameraHold, wrong, 1), Code::HoldChanged);
    Refused(SendPress(dispatcher, Press::CapturePair, 0, 2), Code::CameraHold);
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    Refused(SendPress(dispatcher, Press::ReleaseCameraHold, serial, 3), Code::LiveRunning);
    live.camera = WpdAgentCameraState::Stopping;
    Refused(SendPress(dispatcher, Press::ReleaseCameraHold, serial, 4), Code::LiveRunning);
    live.camera = WpdAgentCameraState::Stopped;
    Refused(SendPress(dispatcher, Press::ReleaseCameraHold, serial, 5), Code::LiveRunning);
    live.start_allowed = true;
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, serial, 6).success, "confirmed hold with both sessions closed is released");
    Check(State(dispatcher).holds.empty(), "hold is re-read after release");

    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    journal_blocked = true;
    Check(State(dispatcher).capture.allowed.code == Code::SettingsWriteHold, "settings write hold is visible without a capture");
    Refused(SendPress(dispatcher, Press::CapturePair, 0, 7), Code::SettingsWriteHold);
    journal_blocked = false;
    Refused(SendPress(dispatcher, Press::CapturePair, 0, 8), Code::CompositeNotReady);

    auto first = KnownSettings();
    auto changed = first;
    changed[6] = {200, 0};
    auto required_changed = first;
    required_changed[4] = {2, 0};
    session.ObservePreflightSettings(map, first, required_changed);
    state = State(dispatcher);
    Check(state.settings.status == WpdAgentV3SettingsStatus::Mismatch, "a differing required value is shown as a blocking mismatch");
    Refused(SendPress(dispatcher, Press::ApproveCaptureSettings, state.settings.settings_serial, 9), Code::SettingsMismatch);
    session.ObservePreflightSettings(map, first, first);
    state = State(dispatcher);
    Check(state.settings.status == WpdAgentV3SettingsStatus::NotApproved, "matching readings alone are not an approval");
    const auto settings_serial = state.settings.settings_serial;
    session.ObservePreflightSettings(map, first, first);
    Refused(SendPress(dispatcher, Press::ApproveCaptureSettings, settings_serial, 10), Code::SettingsSerialChanged);
    Check(SendPress(dispatcher, Press::ApproveCaptureSettings, State(dispatcher).settings.settings_serial, 11).success,
        "fresh confirmation writes and verifies an approval");
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::Approved, "matching latest approval is shown");
    session.ObservePreflightSettings(map, changed, changed);
    Check(SendPress(dispatcher, Press::ApproveCaptureSettings, State(dispatcher).settings.settings_serial, 12).success,
        "changed matching settings are approved as a new version");
    session.ObservePreflightSettings(map, first, first);
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::NotApproved, "superseded approvals are not used");
    map = kNewRegistration;
    session.ObservePreflightSettings(map, changed, changed);
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::NotApproved, "a new map cannot reuse the old approval");

    live.placement = {WpdAgentV2PlacementSource::Manual, 42};
    throw_from_callback = true;
    Check(SendPress(dispatcher, Press::ReturnToAutomatic, 42, 13).result_code == "AgentFailure",
        "callback error is reduced to a fixed refusal");
    throw_from_callback = false;
    Check(SendPress(dispatcher, Press::ReturnToAutomatic, 41, 14).success && live.returned_serial == 41 &&
        State(dispatcher).placement.source == WpdAgentV3PlacementSource::Manual, "stale return is left to the Stage 2 position lane");
    Check(SendPress(dispatcher, Press::ReturnToAutomatic, 42, 15).success &&
        State(dispatcher).placement.source == WpdAgentV3PlacementSource::FixedCondition, "return calls the same Stage 2 lane with the seen serial");

    // When the button can be pressed: a hand-set position and every camera live. Otherwise the state refuses it with a reason that the screen shows, and a
    // press that comes anyway is refused with the matching code.
    const auto return_row = [&] {
        const auto shown = State(dispatcher);
        for (const auto& press : shown.presses) if (press.press == Press::ReturnToAutomatic) return press;
        throw std::runtime_error("the state has no row for the return press");
    };
    live.placement = {WpdAgentV2PlacementSource::Manual, 43};
    Check(return_row().allowed && return_row().reason.empty(), "the button is allowed for a hand-set position while every camera is live");
    live.placement = {WpdAgentV2PlacementSource::FixedCondition, 43};
    Check(!return_row().allowed && !return_row().reason.empty(), "the button is refused with a reason when no position was set by hand");
    Refused(SendPress(dispatcher, Press::ReturnToAutomatic, 43, 16), Code::NoManualPosition);
    live.placement = {WpdAgentV2PlacementSource::Manual, 43};
    live.camera = WpdAgentCameraState::Stopped;
    Check(!return_row().allowed && !return_row().reason.empty(), "the button is refused with a reason while Live is not running");
    Refused(SendPress(dispatcher, Press::ReturnToAutomatic, 43, 17), Code::LiveNotRunning);
    live.camera = WpdAgentCameraState::Live;

    // A session whose host gave no "自動調整" (the boundaries are empty, as a stage 2 build's): the row and the press say that no estimate can
    // be asked for, while every camera is live.
    const auto shown = State(dispatcher);
    const auto auto_adjust = std::ranges::find(shown.presses, Press::AutoAdjust, &WpdAgentV3PressStatus::press);
    Check(shown.presses.size() == kWpdAgentV3Presses.size() && auto_adjust != shown.presses.end() && !auto_adjust->allowed &&
        auto_adjust->reason == wpd_agent_v3_session_detail::RefusalText(Code::AutoAdjustUnavailable) && !auto_adjust->reason.empty(),
        "without the boundaries of the estimate the button \"自動調整\" is refused as unavailable");
    Refused(SendPress(dispatcher, Press::AutoAdjust, 43, 18), Code::AutoAdjustUnavailable);
}

// The row liveIdle of capture.rows (#453): a state with both cameras stopped, no capture and StartLive allowed says it, after every other
// row. The tests below expect capture.rows as it is, with this row at its end.
bool IsLiveIdleRow(const WpdAgentV3Row& row) {
    return row.kind == "liveIdle" && row.text == capture_stage_text::kLiveIdleRowText;
}

void TestSettingsPairApproval() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    const auto left = KnownSettings();
    auto right = left;
    right[6] = {200, 0};
    right[7] = {250, 0, 0, 0};
    right[8] = {88, 2};
    right[9] = {4, 0};
    right[10] = {3, 0};

    const auto legacy = WpdAgentCaptureApprovalRecord(kRegistration, left);
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(legacy.begin(), legacy.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    session.ObservePreflightSettings(kRegistration, left, left);
    auto state = State(dispatcher);
    Check(state.settings.status == WpdAgentV3SettingsStatus::Approved && state.settings.rows.size() == 2 &&
        state.capture.rows.size() == 1 && IsLiveIdleRow(state.capture.rows[0]),
        "a legacy equal pair retains its old approval, display, and lack of warning (capture.rows is the row liveIdle alone)");

    session.ObservePreflightSettings(kRegistration, left, right);
    state = State(dispatcher);
    Check(state.settings.status == WpdAgentV3SettingsStatus::NotApproved && state.settings.rows.size() == 4,
        "an allowed distinct pair needs approval for this pair");
    const std::string left_text = "左（ISO 100・シャッター 1/80・絞り f/8・ホワイトバランス Automatic・測光 Center-weighted）";
    const std::string right_text = "右（ISO 200・シャッター 1/40・絞り f/6・ホワイトバランス Daylight・測光 Multi-pattern）";
    Check(state.settings.rows[0].text == left_text && state.settings.rows[1].text == right_text &&
        state.settings.confirm.text.find(left_text) != std::string::npos &&
        state.settings.confirm.text.find(right_text) != std::string::npos,
        "settings rows and the existing approval prompt show both complete summaries in camera order");
    const auto& warning = state.settings.rows[2];
    Check(warning.kind == "settingsWarning" && warning.text.find("ISO・シャッター・絞り・ホワイトバランス・測光") != std::string::npos &&
        state.capture.rows.size() == 2 && state.capture.rows[0].kind == "settingsWarning" && state.capture.rows[0].text == warning.text &&
        IsLiveIdleRow(state.capture.rows[1]),
        "all five differences are visible as one warning in the settings and capture panels (capture.rows: the warning, then liveIdle)");
    Check(SendPress(dispatcher, Press::ApproveCaptureSettings, state.settings.settings_serial, 1).success,
        "the existing confirmation accepts the observed distinct pair");
    session.ObservePreflightSettings(kRegistration, left, right);
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::Approved,
        "the same distinct pair keeps its approval across observations");
    session.ObservePreflightSettings(kRegistration, right, left);
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::NotApproved,
        "swapping the sides of distinct settings requires a new approval");
}

void TestImmutableRecords() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    (void)records::EnsureRootFolders(root);
    Check(!records::ReadApprovedSettings(root), "no approval before any confirmation");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    const std::vector<unsigned char> first{'a'};
    const std::vector<unsigned char> second{'b'};
    records::WriteApprovedSettingsExclusive(root, first, deadline);
    records::WriteApprovedSettingsExclusive(root, second, deadline);
    Check(records::ReadApprovedSettings(root) == second, "latest immutable version is read");
    const auto directory = root.Path() / "approved-settings";
    Check(fs::exists(directory / "approval-1.json") && fs::exists(directory / "approval-2.json"), "both versions were retained");
    {
        std::ofstream partial(directory / "approval-3.json.partial", std::ios::binary);
        partial << "incomplete";
    }
    bool refused = false;
    try {
        (void)records::ReadApprovedSettings(root);
    } catch (const records::RecordStoreError&) {
        refused = true;
    }
    Check(refused, "incomplete latest publish does not fall back");
    records::WriteApprovedSettingsExclusive(root, second, deadline);
    Check(records::ReadApprovedSettings(root) == second && fs::exists(directory / "approval-3.json.partial") &&
        fs::exists(directory / "approval-4.json"), "a new immutable approval does not overwrite a previous partial");
}

void TestCaptureDispatch() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    bool frozen{}, finished{}, close_unconfirmed{};
    unsigned restart_log{};
    std::atomic<unsigned> workers{};
    std::vector<std::string> diagnostics;
    const auto left = KnownSettings();
    auto right = left;
    right[9] = {4, 0};
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.capture_log = [&](std::string_view line) { diagnostics.emplace_back(line); };
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.capture_ready = [](FakeStage2&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.freeze_capture = [&](FakeStage2&, const records::RunId& id, const std::vector<std::string>& aliases,
        std::string_view digest, WpdAgentStillClock::time_point deadline, std::uint32_t serial) {
        Check(!frozen && aliases == kAliases && digest == kRegistration && serial == 0 &&
            deadline > WpdAgentStillClock::now(), "capture freezes the accepted view and registered pair");
        frozen = true;
        WpdAgentStillCaptureJob job;
        job.run = [&, run=id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl& control) {
            ++workers;
            control.close_unconfirmed.store(close_unconfirmed);
            WpdAgentStillCaptureCompletion result;
            result.result.run_id = run;
            result.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
            result.result.camera_side = WpdAgentV3CameraSide::Complete;
            result.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
            result.result.rows = {{"result", "原画像を保存しました"}};
            result.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
            result.settings = WpdAgentStillSettingsObservation{kRegistration, {left, right}};
            result.may_restart = true;
            return result;
        };
        job.finish = [&](const WpdAgentStillCaptureCompletion&) { finished = true; };
        return std::optional{std::move(job)};
    };
    boundaries.before_capture_restart = [&] {
        Check(finished && live.start_count == 0, "the frozen view ends before the only logged restart");
        ++restart_log;
    };
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    const auto approved = WpdAgentCaptureApprovalRecord(kRegistration, left, right);
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approved.begin(), approved.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    const auto initial = State(dispatcher);
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, 1).success,
        "the synthetic root is acknowledged before capture");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    Check(State(dispatcher).capture.allowed.allowed, "the current view allows one capture");
    Refused(SendPress(dispatcher, Press::CapturePair, 9, 2), Code::SeenSerialChanged);
    Check(SendPress(dispatcher, Press::CapturePair, 0, 3).success && frozen && live.stop_count == 1 &&
        State(dispatcher).capture.status == WpdAgentV3CaptureStatus::StoppingLive, "press accepts before camera work");
    dispatcher.Tick();
    Check(workers.load() == 0, "capture waits for verified closure");
    Check(diagnostics.size() == 3 &&
        diagnostics[1] == "capture_pair stage=request outcome=accepted" &&
        diagnostics.back() == "capture_pair stage=live_stop outcome=requested",
        "the refusal, request and live stop are logged once while closure is pending");
    Refused(SendPress(dispatcher, Press::CapturePair, 0, 4), Code::CaptureRunning);
    Refused(SendPress(dispatcher, Press::FocusNear, 0, 100, kAliases.front()), Code::CaptureRunning);
    {
        // "自動調整" during a capture: the row says the capture runs and the press is refused with captureRunning (nothing is asked).
        const auto capturing = State(dispatcher);
        const auto row = std::ranges::find(capturing.presses, Press::AutoAdjust, &WpdAgentV3PressStatus::press);
        Check(row != capturing.presses.end() && !row->allowed &&
            row->reason == wpd_agent_v3_session_detail::RefusalText(Code::CaptureRunning),
            "during a capture the button \"自動調整\" is refused with the sentence of a running capture");
        Refused(SendPress(dispatcher, Press::AutoAdjust, 0, 101), Code::CaptureRunning);
        // #466: the release of a hold is refused while a capture runs, whatever the state of the cameras.
        const auto release = std::ranges::find(capturing.presses, Press::ReleaseCameraHold, &WpdAgentV3PressStatus::press);
        Check(release != capturing.presses.end() && !release->allowed &&
            release->reason == wpd_agent_v3_session_detail::RefusalText(Code::CaptureRunning),
            "during a capture the release of a hold is refused with the sentence of a running capture");
        Refused(SendPress(dispatcher, Press::ReleaseCameraHold, 1, 103), Code::CaptureRunning);
    }
    live.finish_live_close = true;
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; !finished && WpdAgentStillClock::now() < end;) {
        dispatcher.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    const auto result = State(dispatcher).capture;
    Check(finished && workers.load() == 1 && restart_log == 1 && live.start_count == 1 &&
        result.status == WpdAgentV3CaptureStatus::Ended && result.result && result.result->images.size() == 2,
        "worker runs once, publishes its terminal result, and restarts once after finishing");
    Check(result.result->rows.size() == 2 && result.result->rows.back().kind == "settingsWarning" &&
        result.result->rows.back().text.find("ホワイトバランス") != std::string::npos,
        "the result retains an approved settings warning even when the approved pair was first read during this capture");
    Check(diagnostics.size() == 5 && diagnostics[3] == "capture_pair stage=live_close outcome=confirmed" &&
        diagnostics.back().starts_with("capture_pair stage=finish camera_side="),
        "confirmed close and the terminal result are logged once");

    frozen = finished = false;
    live.finish_live_close = false;
    Check(SendPress(dispatcher, Press::CapturePair, 0, 5).success, "a second press can freeze after restart");
    Check(SendPress(dispatcher, Press::StopLive, 0, 6).success, "operator can stop before the shutters");
    dispatcher.Tick();
    Check(!finished && State(dispatcher).capture.status == WpdAgentV3CaptureStatus::StoppingLive && workers.load() == 1,
        "early cancellation preserves the waiting live close");
    live.finish_live_close = true;
    dispatcher.Tick();
    const auto stopped = State(dispatcher).capture;
    Check(finished && stopped.status == WpdAgentV3CaptureStatus::Ended &&
        stopped.result && stopped.result->camera_side == WpdAgentV3CameraSide::NotSent && workers.load() == 1,
        "cancellation completes only after closure proof and never starts the still worker");
    Check(diagnostics.size() == 10 &&
        diagnostics[8] == "capture_pair stage=worker outcome=skipped reason=stop_or_deadline",
        "a stopped capture logs why the still worker did not start");

    Check(SendPress(dispatcher, Press::StartLive, 0, 7).success, "a verified close permits an explicit return to live");
    frozen = finished = false;
    close_unconfirmed = true;
    Check(SendPress(dispatcher, Press::CapturePair, 0, 8).success, "synthetic unconfirmed still close begins");
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; !finished && WpdAgentStillClock::now() < end;) {
        dispatcher.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    // A close that was not confirmed: "自動調整" is refused as when Live does not run, even if the cameras say otherwise.
    live.camera = WpdAgentCameraState::Live;
    Refused(SendPress(dispatcher, Press::AutoAdjust, 0, 102), Code::LiveNotRunning);
    live.camera = WpdAgentCameraState::Stopped;
    {
        // #466: a close that was not confirmed is never released. The release row says the sentence of the StartLive row, in the same bytes,
        // and the press is refused with liveRunning; nothing is sent to a camera.
        const auto unconfirmed = State(dispatcher);
        const auto release = std::ranges::find(unconfirmed.presses, Press::ReleaseCameraHold, &WpdAgentV3PressStatus::press);
        const auto start = std::ranges::find(unconfirmed.presses, Press::StartLive, &WpdAgentV3PressStatus::press);
        Check(release != unconfirmed.presses.end() && start != unconfirmed.presses.end() && !release->allowed && !start->allowed &&
            release->reason == "カメラが閉じたことを確認できませんでした。撮影用のアプリを閉じてください" && release->reason == start->reason,
            "after an unconfirmed close the release row says to close the app, as the StartLive row does");
        Refused(SendPress(dispatcher, Press::ReleaseCameraHold, 1, 104), Code::LiveRunning);
        live.camera = WpdAgentCameraState::Failed;
        Refused(SendPress(dispatcher, Press::ReleaseCameraHold, 1, 105), Code::LiveRunning);
        live.camera = WpdAgentCameraState::Stopped;
    }
    Check(finished && workers.load() == 2 && live.start_count == 2 && restart_log == 1 &&
        SendPress(dispatcher, Press::StartLive, 0, 9).result_code == "AgentFailure" &&
        !dispatcher.Shutdown(), "an unconfirmed still close refuses automatic and explicit reopen and reports unsafe shutdown");
}

// ---- #458: the approval of the settings is a warning, not a stop (the session's half) ----

using MakeCompletion = std::function<WpdAgentStillCaptureCompletion(const std::string& run)>;

// A complete pair capture with two saved originals, as the worker of TestCaptureDispatch ends it, and the rows given.
WpdAgentStillCaptureCompletion SavedPairCompletion(const std::string& run, std::vector<WpdAgentV3Row> rows) {
    WpdAgentStillCaptureCompletion result;
    result.result.run_id = run;
    result.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
    result.result.camera_side = WpdAgentV3CameraSide::Complete;
    result.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
    result.result.rows = std::move(rows);
    result.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
        {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
    return result;
}

// One pair capture of a session whose worker ends with what `make` builds for the run (no camera is used: the worker is the test's). The
// approval record is written first when `approved` holds one. Live is not started again after it. The state after the result is returned.
WpdAgentV3StatePayload StateAfterOneCapture(const MakeCompletion& make, const std::optional<std::string>& approved = std::nullopt) {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    bool finished{};
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.capture_ready = [](FakeStage2&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.freeze_capture = [&](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) {
        WpdAgentStillCaptureJob job;
        job.run = [&make, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) { return make(run); };
        job.finish = [&finished](const WpdAgentStillCaptureCompletion&) { finished = true; };
        return std::optional{std::move(job)};
    };
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    if (approved) {
        records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approved->begin(), approved->end()),
            WpdAgentStillClock::now() + std::chrono::seconds{5});
    }
    const auto initial = State(dispatcher);
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, 1).success,
        "the synthetic root is acknowledged before the capture");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    Check(SendPress(dispatcher, Press::CapturePair, 0, 2).success, "the capture is taken");
    live.finish_live_close = true;
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; !finished && WpdAgentStillClock::now() < end;) {
        dispatcher.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    Check(finished, "the capture ended");
    const auto state = State(dispatcher);
    Check(state.capture.status == WpdAgentV3CaptureStatus::Ended && state.capture.result.has_value(), "the capture shows its result");
    return state;
}

std::size_t RowsOfKind(const std::vector<WpdAgentV3Row>& rows, std::string_view kind) {
    return static_cast<std::size_t>(std::ranges::count_if(rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; }));
}

std::ptrdiff_t PlaceOfKind(const std::vector<WpdAgentV3Row>& rows, std::string_view kind) {
    const auto found = std::ranges::find_if(rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; });
    return found == rows.end() ? -1 : std::distance(rows.begin(), found);
}

// A pair capture whose shutters were sent while the approval record did not match keeps its warning row: once, right after the result row,
// with the one sentence of capture_stage_text. A full list gives up its last row that may be dropped, never the notice of the hold. A capture
// that matched the approval has no such row and keeps its rows as they were.
void TestUnapprovedRowSurvivesTheRowLimit() {
    const auto unapproved = capture_stage_text::kSettingsUnapprovedRowKind;
    const auto fillers = [](std::size_t count) {
        std::vector<WpdAgentV3Row> rows{{"result", "原画像を保存しました"}};
        for (std::size_t index = 0; index < count; ++index)
            rows.push_back({"reason", "補足の行です（" + std::to_string(index + 1) + "）"});
        rows.push_back({"holdNotice", "撮影の後、カメラの知らせを最後まで読めませんでした。"});
        return rows;
    };

    // A full list: the result, 14 rows that may be dropped and the notice of the hold.
    const auto full = fillers(kWpdAgentV3MaxRows - 2);
    Check(full.size() == kWpdAgentV3MaxRows, "the list of rows of the case is full");
    const auto full_state = StateAfterOneCapture([&](const std::string& run) {
        auto completion = SavedPairCompletion(run, full);
        completion.shot_without_approval = true;
        return completion;
    });
    const auto& kept = full_state.capture.result->rows;
    Check(kept.size() == kWpdAgentV3MaxRows, "a full list stays at the limit of the rows");
    Check(kept[0].kind == "result" && kept[1].kind == unapproved && kept[1].text == capture_stage_text::kSettingsUnapprovedRowText,
        "the warning of unapproved settings is the row right after the result row, with its one sentence");
    Check(RowsOfKind(kept, unapproved) == 1U, "the warning of unapproved settings stands once");
    Check(RowsOfKind(kept, "holdNotice") == 1U && kept.back().kind == "holdNotice", "the notice of the hold is never dropped for the warning");
    Check(RowsOfKind(kept, "reason") == kWpdAgentV3MaxRows - 3 &&
        std::ranges::none_of(kept, [](const WpdAgentV3Row& row) { return row.text == "補足の行です（14）"; }),
        "the last row that may be dropped gives way, and only it");

    // A short list: the warning goes after the result row and before every other row.
    const auto short_state = StateAfterOneCapture([&](const std::string& run) {
        auto completion = SavedPairCompletion(run, fillers(1));
        completion.shot_without_approval = true;
        return completion;
    });
    const auto& short_rows = short_state.capture.result->rows;
    Check(short_rows.size() >= 4U && short_rows[0].kind == "result" && short_rows[1].kind == unapproved &&
        short_rows[2].kind == "reason" && short_rows[3].kind == "holdNotice" && RowsOfKind(short_rows, unapproved) == 1U,
        "with room the warning is added after the result row and nothing is dropped");

    // The approval matched: no warning, and the full list is as the worker gave it.
    const auto matched_state = StateAfterOneCapture([&](const std::string& run) { return SavedPairCompletion(run, full); });
    const auto& matched = matched_state.capture.result->rows;
    Check(RowsOfKind(matched, unapproved) == 0U && matched.size() == kWpdAgentV3MaxRows &&
        std::ranges::equal(matched, full, [](const WpdAgentV3Row& a, const WpdAgentV3Row& b) { return a.kind == b.kind && a.text == b.text; }),
        "a capture that matched the approval has no warning and keeps its rows");

    // The helper of the session alone: a list whose every row may not be dropped gets no warning (nothing gives way), and a second call
    // adds nothing.
    WpdAgentV3Result kept_only;
    kept_only.rows.assign(kWpdAgentV3MaxRows, WpdAgentV3Row{"calibration", "校正の行"});
    kept_only.rows[0] = {"result", "原画像を保存しました"};
    kept_only.rows.back() = {"holdNotice", "知らせ"};
    auto before = kept_only.rows;
    wpd_agent_v3_session_detail::AddSettingsUnapprovedRow(kept_only);
    Check(kept_only.rows.size() == before.size() && RowsOfKind(kept_only.rows, unapproved) == 0U,
        "a list with nothing that may be dropped gets no warning and loses nothing");
    WpdAgentV3Result twice;
    twice.rows = {{"result", "原画像を保存しました"}};
    wpd_agent_v3_session_detail::AddSettingsUnapprovedRow(twice);
    wpd_agent_v3_session_detail::AddSettingsUnapprovedRow(twice);
    Check(twice.rows.size() == 2U && RowsOfKind(twice.rows, unapproved) == 1U, "the warning is added once");
}

// A pair whose settings differ within the five allowed items, with no approval: the capture is taken and its result says both the warning
// of unapproved settings and the left/right warning. The same pair approved says the left/right warning only.
void TestDifferingPairWarnsWithoutApproval() {
    const auto left = KnownSettings();
    auto right = left;
    right[9] = {4, 0};
    const auto unapproved = capture_stage_text::kSettingsUnapprovedRowKind;
    const auto make = [&](bool without_approval) {
        return [&left, &right, without_approval](const std::string& run) {
            auto completion = SavedPairCompletion(run, {{"result", "原画像を保存しました"}});
            completion.settings = WpdAgentStillSettingsObservation{kRegistration, {left, right}};
            completion.shot_without_approval = without_approval;
            return completion;
        };
    };

    const auto not_approved = StateAfterOneCapture(make(true));
    const auto& rows = not_approved.capture.result->rows;
    Check(not_approved.capture.result->camera_side == WpdAgentV3CameraSide::Complete && not_approved.capture.result->images.size() == 2U,
        "the capture with unapproved differing settings is complete with both originals");
    Check(rows.size() >= 3U && rows[0].kind == "result" && rows[1].kind == unapproved && RowsOfKind(rows, unapproved) == 1U,
        "the warning of unapproved settings follows the result row");
    const auto warning = PlaceOfKind(rows, "settingsWarning");
    Check(warning > 1 && rows[static_cast<std::size_t>(warning)].text.find("ホワイトバランス") != std::string::npos,
        "the left/right warning names the item that differs, after the warning of unapproved settings");
    Check(not_approved.settings.status == WpdAgentV3SettingsStatus::NotApproved, "the settings read by the capture are not approved");
    Check(RowsOfKind(not_approved.capture.rows, "settingsWarning") == 1U, "the capture panel says the left/right warning");

    const auto record = WpdAgentCaptureApprovalRecord(kRegistration, left, right);
    const auto approved = StateAfterOneCapture(make(false), std::string(record.begin(), record.end()));
    const auto& approved_rows = approved.capture.result->rows;
    Check(RowsOfKind(approved_rows, unapproved) == 0U && RowsOfKind(approved_rows, "settingsWarning") == 1U,
        "the approved pair says the left/right warning only");
    Check(approved.settings.status == WpdAgentV3SettingsStatus::Approved, "the settings read by the capture are approved");
}

void TestSourceBoundaries(const fs::path& source) {
    const fs::path headers = source / "src/phase0/include/a0/phase0/experimental";
    for (const char* name : {"wpd_camera_agent_v3_session.hpp", "wpd_camera_agent_v3_dispatcher.hpp"}) {
        std::ifstream file(headers / name, std::ios::binary);
        Check(file.good(), "could inspect the v3 source");
        const std::string body{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        for (const char* fragment : {".Path(", "->Path(", "PersistOutcome", ".what(", "->what("}) {
            Check(body.find(fragment) == std::string::npos, "v3 state, dispatcher and logs cannot take a path or exception message");
        }
    }
    std::ifstream main(source / "src/phase0/wpd_camera_agent_main.cpp", std::ios::binary);
    Check(main.good(), "could inspect the product Agent main");
    const std::string body{std::istreambuf_iterator<char>(main), std::istreambuf_iterator<char>()};
    Check(body.find("WpdCameraAgentV3Dispatcher<ProductSession>") != std::string::npos &&
        body.find("MakeWpdAgentProductStillBoundaries<ProductLiveSession>") != std::string::npos &&
        body.find("ReadCaptureRegistrationSnapshot") != std::string::npos,
        "the product entry binds v3 to the verified registration and still port");
    Check(body.find("WpdCameraAgentV2Dispatcher<") == std::string::npos,
        "the product entry has a single active dispatcher");

    // The product's boundaries give the button "back to automatic" to the stage 2 session, with the serial that the press carries. Without it the press is
    // always refused as having no hand position (the session reports the press as not allowed when its boundary is empty).
    std::ifstream product(headers / "wpd_agent_product_still.hpp", std::ios::binary);
    Check(product.good(), "could inspect the product boundaries");
    const std::string product_body{std::istreambuf_iterator<char>(product), std::istreambuf_iterator<char>()};
    Check(product_body.find("boundaries.return_to_automatic = [](Stage2Session& stage, std::uint32_t seen_serial) { return stage.ReturnToAutomatic(seen_serial); };") !=
        std::string::npos, "the product boundary hands the return press and its seen serial to the stage 2 session");
    // The room on the disk (#469): the product asks the store for the free room of the disk that holds the capture records. Without this line
    // the session asks nothing, says nothing and takes every press, also with a full disk.
    // The line is looked for from its first column on, so that a line that was turned into a comment is not taken for it.
    Check(product_body.find("\n    boundaries.capture_room = [root] { return record_store::RecordVolumeFreeBytes(root); };") != std::string::npos,
        "the product boundary asks the store for the free room of the capture records' disk");
    // "自動調整" the same way: the stage 2 session's button with the serial the press carries, judged by the stage 2 session's own word on whether an
    // estimate can be asked for; and the capture's rows name the button exactly when the stage 2 session has the entrance of the estimate.
    Check(product_body.find("boundaries.auto_adjust = [](Stage2Session& stage, std::uint32_t seen_serial) { return stage.AskEstimate(seen_serial); };") !=
            std::string::npos &&
        product_body.find("boundaries.auto_adjust_available = [](Stage2Session& stage) { return stage.EstimateAvailable(); };") != std::string::npos &&
        product_body.find("setup.estimate_button = stage.EstimateConnected();") != std::string::npos,
        "the product boundary hands \"自動調整\" and its seen serial to the stage 2 session");
}

// A stage 2 with the view of the position machine, as the product's stage 2 session has (PlacementView). Its v2 placement says what the
// product's says of a position that came after a capture: none, serial 0 (the v2 placement has no word for it).
class FakeStage2WithView final {
public:
    FakeStage2WithView(FakeLive& live, std::optional<LivePlacementView>& view) : base_(live), view_(view) {}
    std::vector<std::string> RegisteredAliases() { return base_.RegisteredAliases(); }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return base_.StepSizes(); }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        auto state = base_.State();
        if (auto* payload = std::get_if<WpdAgentV2StatePayload>(&state)) {
            payload->composite.status = WpdAgentV2CompositeStatus::Drawn;
            payload->composite.frame_number = 1;
        }
        return state;
    }
    bool Press(const WpdAgentV2Request& request) { return base_.Press(request); }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string& alias) { return base_.Frame(alias); }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() { return base_.CompositeFrame(); }
    void Tick() { base_.Tick(); }
    void RequestStop() { base_.RequestStop(); }
    void StopAndClose() { base_.StopAndClose(); }
    template<class Visit>
    bool VisitRunningCameras(Visit&& visit) { return base_.VisitRunningCameras(std::forward<Visit>(visit)); }
    template<class Visit>
    bool VisitPresentCameras(Visit&& visit) { return base_.VisitPresentCameras(std::forward<Visit>(visit)); }
    [[nodiscard]] std::optional<LivePlacementView> PlacementView() const { return view_; }
    // As the product's stage 2 session: the stage 3 session holds the frames of the estimate while a focus press owns a camera.
    void HoldEstimateFrames(bool held) {
        base_.live_.estimate_frames_held = held;
        ++base_.live_.estimate_hold_calls;
    }

private:
    FakeStage2 base_;
    std::optional<LivePlacementView>& view_;
};

// The stage 3 state and presses read P from the machine's view: the source after-capture (a position corrected from the photos that was
// drawn) is said with its serial, a capture is judged against that serial, and "back to automatic" is not offered for it. auto-start and
// auto-button (estimated from the Live View) are said the same way; the serial is capped at the pipe's counter.
void TestAfterCapturePlacement() {
    using ViewSession = WpdCameraAgentV3Session<FakeStage2WithView>;
    using ViewDispatcher = WpdCameraAgentV3Dispatcher<ViewSession>;
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    std::optional<LivePlacementView> view;
    std::optional<std::uint32_t> frozen_serial;
    unsigned returns = 0;
    WpdAgentStage3Boundaries<FakeStage2WithView> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.return_to_automatic = [&](FakeStage2WithView&, std::uint32_t) { ++returns; return true; };
    boundaries.capture_ready = [](FakeStage2WithView&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.freeze_capture = [&](FakeStage2WithView&, const records::RunId&, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t serial) -> std::optional<WpdAgentStillCaptureJob> {
        frozen_serial = serial;
        return std::nullopt;
    };
    ViewSession session(boundaries, live, view);
    ViewDispatcher dispatcher(session, 1, [] { return true; });
    WpdAgentV3Request hello;
    hello.request_id = "first-hello";
    Check(ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(hello)), Expect::ForFirstHello(hello.request_id)).ok,
        "hello is a valid stage 3 hello");
    const auto state_of = [&] {
        WpdAgentV3Request request;
        request.request_id = "test-state";
        request.operation = WpdAgentV3Operation::State;
        const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
            Expect::ForState(request.request_id, kAliases));
        Check(response.ok && response.response.success, "dispatcher returned a valid state");
        return std::get<WpdAgentV3StatePayload>(response.response.payload);
    };
    unsigned sequence = 0;
    const auto press = [&](Press kind, std::uint32_t serial) {
        WpdAgentV3Request request;
        request.request_id = "test-press";
        request.operation = WpdAgentV3Operation::Press;
        request.press = kind;
        const auto id = std::to_string(++sequence);
        request.press_id = std::string(32 - id.size(), '0') + id;
        if (kind == Press::ReleaseCameraHold) request.seen_hold_serial = serial;
        else request.seen_serial = serial;
        const auto received = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
            Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
        Check(received.ok, "dispatcher returned a valid press answer");
        return received.response;
    };

    // No view (no runtime): none, as before.
    auto state = state_of();
    Check(state.placement.source == WpdAgentV3PlacementSource::None && state.placement.serial == 0, "no view says no position");
    Check(press(Press::ReleaseCameraHold, state.holds.front().hold_serial).success, "the synthetic root is acknowledged");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;

    view.emplace();
    view->source = LivePlacementSource::after_capture;
    view->serial = 7;
    state = state_of();
    Check(state.placement.source == WpdAgentV3PlacementSource::AfterCapture && state.placement.serial == 7,
        "a position drawn after a capture is said as after-capture with its serial");
    Check(state.capture.allowed.allowed, "a capture is allowed against the serial of the position after the capture");
    const auto return_press = std::ranges::find(state.presses, Press::ReturnToAutomatic, &WpdAgentV3PressStatus::press);
    Check(return_press != state.presses.end() && !return_press->allowed, "back to automatic is not offered for a position after a capture");
    Refused(press(Press::CapturePair, 0), Code::SeenSerialChanged);
    Check(!frozen_serial, "a capture against the v2 placement's serial is refused before anything is frozen");
    Refused(press(Press::CapturePair, 7), Code::CompositeNotReady);
    Check(frozen_serial == std::optional<std::uint32_t>(7), "the capture is frozen with the serial of the position after the capture");
    Refused(press(Press::ReturnToAutomatic, 7), Code::NoManualPosition);
    Check(returns == 0, "back to automatic is not called for a position after a capture");

    view->source = LivePlacementSource::manual;
    view->serial = 8;
    state = state_of();
    Check(state.placement.source == WpdAgentV3PlacementSource::Manual && state.placement.serial == 8, "a hand position is said as manual");
    Check(press(Press::ReturnToAutomatic, 8).success && returns == 1, "back to automatic is taken for a hand position of the view");

    // A position estimated from the Live View (#437): said with its source and serial, and a capture against that serial is frozen with it.
    // Said as none (serial 0), the picture's serial on the pipe would refuse every capture as seenSerialChanged.
    std::uint32_t estimated_serial = 9;
    for (const auto [source, said] : {std::pair{LivePlacementSource::auto_start, WpdAgentV3PlacementSource::AutoStart},
             std::pair{LivePlacementSource::auto_button, WpdAgentV3PlacementSource::AutoButton}}) {
        view->source = source;
        view->serial = estimated_serial;
        state = state_of();
        Check(state.placement.source == said && state.placement.serial == estimated_serial,
            "a position estimated from the Live View is said with its source and serial");
        Check(state.capture.allowed.allowed, "a capture is allowed against the serial of an estimated position");
        frozen_serial.reset();
        Refused(press(Press::CapturePair, 0), Code::SeenSerialChanged);
        Check(!frozen_serial, "a capture against serial 0 is refused before anything is frozen");
        Refused(press(Press::CapturePair, estimated_serial), Code::CompositeNotReady);
        Check(frozen_serial == std::optional<std::uint32_t>(estimated_serial), "the capture is frozen with the serial of the estimated position");
        Refused(press(Press::ReturnToAutomatic, estimated_serial), Code::NoManualPosition);
        ++estimated_serial;
    }
    Check(returns == 1, "back to automatic is not called for an estimated position");
    view->source = LivePlacementSource::after_capture;
    view->serial = static_cast<std::uint64_t>(kWpdAgentV3MaxCounter) + 5U;
    state = state_of();
    Check(state.placement.source == WpdAgentV3PlacementSource::AfterCapture && state.placement.serial == kWpdAgentV3MaxCounter,
        "the serial is capped at the pipe's counter");
    view.reset();
    state = state_of();
    Check(state.placement.source == WpdAgentV3PlacementSource::None && state.placement.serial == 0, "a view that goes says no position");
}

// The seam view (optional, #351, #418) through the dispatcher: a session that has it and says so answers the operation with what it holds;
// a session that says it does not, and a session with no such members at all (the product session today), answer UnsupportedOperation, and
// a view that breaks the rules of the answer is an Agent failure. The fake sessions hold no camera and no record: only what the dispatcher
// asks.
template<class Session>
concept HasSeamView = requires(Session& session) {
    { session.SupportsSeamView() } -> std::same_as<bool>;
    { session.SeamView() } -> std::same_as<WpdAgentV3SeamView>;
};

template<bool kHasSeamView>
class SeamViewFakeSession final {
public:
    SeamViewFakeSession(bool offered, WpdAgentV3SeamView view) : offered_(offered), view_(std::move(view)) {}
    std::vector<std::string> RegisteredAliases() { return kAliases; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return {}; }
    std::variant<WpdAgentV3StatePayload, WpdAgentV3Rejection> State() { return WpdAgentV3Rejection::AgentFailure; }
    std::optional<WpdAgentV3PressCode> Press(const WpdAgentV3Request&) { return std::nullopt; }
    std::variant<WpdAgentFramePayload, WpdAgentV3Rejection> Frame(const std::string&) {
        return WpdAgentV3Rejection::LiveViewFrameUnavailable;
    }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV3Rejection> CompositeFrame() {
        return WpdAgentV3Rejection::CompositeFrameUnavailable;
    }
    void Tick() {}
    void RequestStop() {}
    void StopAndClose() {}
    bool SupportsSeamView() const requires kHasSeamView { return offered_; }
    WpdAgentV3SeamView SeamView() const requires kHasSeamView {
        ++asked_;
        return view_;
    }
    [[nodiscard]] unsigned Asked() const { return asked_; }

private:
    bool offered_;
    WpdAgentV3SeamView view_;
    mutable unsigned asked_{0};
};

WpdAgentV3SeamView MadeUpSeamView() {
    WpdAgentV3SeamView view;
    view.present = true;
    view.run_id = "run-111-1";
    view.jpeg_sha256 = std::string(64, 'a');
    view.width = 2400;
    view.height = 1800;
    view.seam.available = true;
    view.seam.column = 1203;
    view.seam.point = {WpdAgentV3Measure{"1203.5"}, WpdAgentV3Measure{"900.0"}};
    const std::array<std::uint32_t, 3> tops{0, 580, 1160};
    for (std::size_t index = 0; index < tops.size(); ++index) {
        view.seam.crops.push_back({static_cast<WpdAgentV3SeamCropSlot>(index), 963, tops[index], 481, 640, 240, "crop"});
    }
    view.cell = {481, 640, 8};
    view.title = "title";
    view.help = {"help"};
    view.summary = {capture_stage_text::AgentUnconfirmedRowText(), "summary"};
    view.lines = {"line", ""};
    view.labels = {"open", "fit", "actual", "twice", "to seam", "show", "hide", "crops", "back"};
    view.notices = {"initial", "shown", "hidden", "crops shown", "crops back", "unavailable"};
    return view;
}

WpdAgentV3Response AskSeamView(const std::function<std::string(const std::string&)>& handle) {
    WpdAgentV3Request request;
    request.request_id = "seam-view-ask";
    request.operation = WpdAgentV3Operation::SeamView;
    const auto answer = ParseWpdAgentV3Response(handle(BuildWpdAgentV3Request(request)), Expect::ForSeamView(request.request_id));
    Check(answer.ok, "the dispatcher answered the seam view with an answer the reader reads");
    return answer.response;
}

void TestSeamViewDispatch() {
    using Offering = SeamViewFakeSession<true>;
    using Plain = SeamViewFakeSession<false>;
    static_assert(HasSeamView<Offering> && !HasSeamView<Plain>, "the two fake sessions are the two shapes the dispatcher tells apart");
    const auto refused = [](const WpdAgentV3Response& response, WpdAgentV3Rejection refusal) {
        return !response.success && response.result_code == WpdAgentV3RejectionCode(refusal);
    };

    Offering offering(true, MadeUpSeamView());
    WpdCameraAgentV3Dispatcher<Offering> with(offering, 1, [] { return true; });
    const auto answered = AskSeamView([&](const std::string& request) { return with.Handle(request); });
    const auto* view = std::get_if<WpdAgentV3SeamView>(&answered.payload);
    Check(answered.success && view != nullptr && view->present && view->width == 2400U && view->seam.crops.size() == 3U &&
        view->lines.size() == 2U && view->lines[1].empty() && offering.Asked() == 1U,
        "a session with the seam view answers with what it holds, once");
    // The operation takes nothing and gives no press: another operation does not ask the session for the view.
    WpdAgentV3Request hello;
    hello.request_id = "seam-view-hello";
    (void)with.Handle(BuildWpdAgentV3Request(hello));
    Check(offering.Asked() == 1U, "only the seam view operation asks the session for the view");

    Offering declining(false, MadeUpSeamView());
    WpdCameraAgentV3Dispatcher<Offering> without(declining, 1, [] { return true; });
    Check(refused(AskSeamView([&](const std::string& request) { return without.Handle(request); }), WpdAgentV3Rejection::UnsupportedOperation) &&
        declining.Asked() == 0U, "a session that does not offer the seam view refuses it as an operation it does not know");

    Plain plain(true, MadeUpSeamView());
    WpdCameraAgentV3Dispatcher<Plain> bare(plain, 1, [] { return true; });
    Check(refused(AskSeamView([&](const std::string& request) { return bare.Handle(request); }), WpdAgentV3Rejection::UnsupportedOperation),
        "a session with no seam view at all refuses it as an operation it does not know");

    auto broken_view = MadeUpSeamView();
    broken_view.seam.crops.pop_back();
    Offering broken(true, broken_view);
    WpdCameraAgentV3Dispatcher<Offering> faulty(broken, 1, [] { return true; });
    Check(refused(AskSeamView([&](const std::string& request) { return faulty.Handle(request); }), WpdAgentV3Rejection::AgentFailure),
        "a view that breaks the rules is an Agent failure, never an answer the client must refuse");
}

// The seam view of the real session (#351, #418): the answer that a capture made with its result is the answer to seamView until the next
// capture begins. Before any capture, while one runs, and after one that made no answer, there is nothing to see. Asking changes nothing: no log
// line, no press, no state of the session, no camera (the fake stage 2 counts its stops and starts).
void TestSeamViewOfTheSession() {
    static_assert(HasSeamView<Session>, "the session of the product has the seam view operation");
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    bool finished{}, with_view{true}, wrong_run{};
    std::vector<std::string> diagnostics;
    const auto left = KnownSettings();
    auto right = left;
    right[9] = {4, 0};
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.capture_log = [&](std::string_view line) { diagnostics.emplace_back(line); };
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.capture_ready = [](FakeStage2&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.freeze_capture = [&](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) {
        WpdAgentStillCaptureJob job;
        job.run = [&, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            WpdAgentStillCaptureCompletion completion;
            completion.result.run_id = run;
            completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
            completion.result.camera_side = WpdAgentV3CameraSide::Complete;
            completion.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
            completion.result.rows = {{"result", "原画像を保存しました"}};
            completion.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
            completion.settings = WpdAgentStillSettingsObservation{kRegistration, {left, right}};
            completion.may_restart = true;
            if (with_view) {
                auto view = MadeUpSeamView();
                // An answer made for another run than the result it is held with (a stale answer).
                view.run_id = wrong_run ? "run-999-9" : run;
                completion.seam_view = std::move(view);
            }
            return completion;
        };
        job.finish = [&](const WpdAgentStillCaptureCompletion&) { finished = true; };
        return std::optional{std::move(job)};
    };
    boundaries.before_capture_restart = [] {};
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    const auto approved = WpdAgentCaptureApprovalRecord(kRegistration, left, right);
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approved.begin(), approved.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    const auto initial = State(dispatcher);
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, 1).success,
        "the synthetic root is acknowledged before capture");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    const auto ask = [&] {
        const auto answered = AskSeamView([&](const std::string& request) { return dispatcher.Handle(request); });
        const auto* view = std::get_if<WpdAgentV3SeamView>(&answered.payload);
        Check(answered.success && view != nullptr, "the session answers the seam view operation");
        return *view;
    };
    const auto wait_for_the_capture = [&] {
        live.finish_live_close = true;
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; !finished && WpdAgentStillClock::now() < end;) {
            dispatcher.Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        Check(finished && State(dispatcher).capture.status == WpdAgentV3CaptureStatus::Ended, "the capture ended");
    };

    Check(!ask().present, "before any capture there is nothing to see");
    Check(SendPress(dispatcher, Press::CapturePair, 0, 2).success, "the first capture begins");
    Check(!ask().present, "while a capture runs there is nothing to see");
    wait_for_the_capture();
    const auto result = State(dispatcher).capture.result;
    Check(result.has_value(), "the first capture has its result");
    const auto logged = diagnostics.size();
    const auto stops = live.stop_count, starts = live.start_count;
    const auto first = ask();
    const auto again = ask();
    Check(first.present && first.run_id == result->run_id && first.jpeg_sha256 == std::string(64, 'a') && first.width == 2400U &&
        first.seam.column == 1203U && first.lines == again.lines && again.present && again.run_id == first.run_id,
        "the answer of the capture is the answer to seamView, the same each time it is asked");
    const auto after_asking = State(dispatcher).capture;
    Check(diagnostics.size() == logged && live.stop_count == stops && live.start_count == starts &&
        after_asking.status == WpdAgentV3CaptureStatus::Ended && after_asking.result && after_asking.result->run_id == result->run_id,
        "asking for the seam view logs nothing and changes neither the capture, nor the Live View, nor the result");

    finished = false;
    with_view = false;
    live.finish_live_close = false;
    Check(SendPress(dispatcher, Press::CapturePair, 0, 3).success, "a second capture begins");
    Check(!ask().present, "a capture that has begun: the answer of the last one is gone");
    wait_for_the_capture();
    Check(!ask().present, "a capture that made no answer: nothing to see");

    // An answer whose run id is not the run id of the result is never shown for that result; the next capture's right answer is shown.
    finished = false;
    with_view = true;
    wrong_run = true;
    live.finish_live_close = false;
    Check(SendPress(dispatcher, Press::CapturePair, 0, 4).success, "a third capture begins");
    wait_for_the_capture();
    Check(State(dispatcher).capture.result.has_value() && !ask().present,
        "an answer made for another run is not the answer for this result: nothing to see");
    finished = false;
    wrong_run = false;
    live.finish_live_close = false;
    Check(SendPress(dispatcher, Press::CapturePair, 0, 5).success, "a fourth capture begins");
    wait_for_the_capture();
    const auto fourth = State(dispatcher).capture.result;
    Check(fourth && ask().present && ask().run_id == fourth->run_id, "the answer of the run of the result is shown again");
}

// The button "自動調整" (#437) through the real dispatcher and session, on a stage 2 with the view of the position machine: the row and the
// press are judged alike (Live, then an estimate that can be asked for); a taken press reaches the stage 2 button with the serial it carries,
// also while an estimate runs (the stage 2 button decides what a stale serial or a second press does); the position it gives is said with
// its source and serial, and a capture is judged against that serial. With the focus entrance the two do not overlap: while an estimate is
// asked for or runs the focus rows refuse with the sentence of a busy camera and a focus press reserves nothing; while a focus press owns a
// camera the frames of the estimate are held, and a tick gives them back once it ends. Without the focus entrance nothing is held and the
// focus rows stay the standard build's.
void TestAutoAdjust() {
    using ViewSession = WpdCameraAgentV3Session<FakeStage2WithView>;
    using ViewDispatcher = WpdCameraAgentV3Dispatcher<ViewSession>;
    using Activity = LivePlacementActivity;
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    const auto row_of = [](const WpdAgentV3StatePayload& state) {
        const auto row = std::ranges::find(state.presses, Press::AutoAdjust, &WpdAgentV3PressStatus::press);
        Check(state.presses.size() == kWpdAgentV3Presses.size() && row != state.presses.end() && row == state.presses.end() - 1,
            "the press table has the row of \"自動調整\" last");
        return *row;
    };
    const auto refused_row = [&](const WpdAgentV3StatePayload& state, Code code) {
        const auto row = row_of(state);
        return !row.allowed && row.reason == wpd_agent_v3_session_detail::RefusalText(code) && !row.reason.empty();
    };
    const auto busy = std::string(capture_stage_text::DescribeFocusReason(capture_stage_text::FocusReason::EstimateRunning));
    Check(busy == kProductLiveFocusBusy, "the focus rows say the sentence of a busy camera while an estimate is asked for or runs");

    for (const bool focus_entrance : {true, false}) {
        FakeLive live;
        std::optional<LivePlacementView> view;
        bool available = false, taken = true, reserved = false;
        std::vector<std::uint32_t> asked;
        unsigned reserves = 0;
        std::optional<std::uint32_t> frozen_serial;
        WpdAgentStage3Boundaries<FakeStage2WithView> boundaries{root, [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.auto_adjust_available = [&](FakeStage2WithView&) { return available; };
        boundaries.auto_adjust = [&](FakeStage2WithView&, std::uint32_t serial) {
            asked.push_back(serial);
            return taken;
        };
        boundaries.capture_ready = [](FakeStage2WithView&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.freeze_capture = [&](FakeStage2WithView&, const records::RunId&, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t serial) -> std::optional<WpdAgentStillCaptureJob> {
            frozen_serial = serial;
            return std::nullopt;
        };
        if (focus_entrance) {
            boundaries.focus_busy = [&](FakeStage2WithView&) { return reserved; };
            boundaries.focus_view = [&](FakeStage2WithView&, const std::string& alias) {
                WpdAgentV3FocusRow row;
                row.alias = alias;
                const std::string why = reserved ? std::string(kProductLiveFocusBusy) : std::string{};
                row.auto_focus = {Press::AutoFocus, !reserved, why};
                row.focus_near = {Press::FocusNear, !reserved, why};
                row.focus_far = {Press::FocusFar, !reserved, why};
                row.status = reserved ? WpdAgentV3FocusStatus::Running : WpdAgentV3FocusStatus::Idle;
                return row;
            };
            boundaries.reserve_focus = [&](FakeStage2WithView&, const std::string&, Press) {
                Check(live.estimate_frames_held, "the frames of the estimate are held before a focus press is reserved");
                ++reserves;
                return reserved = true;
            };
        }
        ViewSession session(boundaries, live, view);
        ViewDispatcher dispatcher(session, 1, [] { return true; });
        unsigned sequence = 200;
        // The test root starts with a hold (the second round finds it acknowledged already).
        if (const auto initial = State(dispatcher); !initial.holds.empty()) {
            Check(SendPress(dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, ++sequence).success,
                "the synthetic root is acknowledged");
        }
        Check(State(dispatcher).holds.empty(), "no hold is left before Live");

        // Live does not run: refused, nothing asked.
        Check(refused_row(State(dispatcher), Code::LiveNotRunning), "the button is refused while Live does not run");
        Refused(SendPress(dispatcher, Press::AutoAdjust, 0, ++sequence), Code::LiveNotRunning);
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        live.frame_age_ms = 12;

        // No estimate can be asked for (no condition read, or a condition without registration.live, or no entrance).
        Check(refused_row(State(dispatcher), Code::AutoAdjustUnavailable), "the button is refused when no estimate can be asked for");
        Refused(SendPress(dispatcher, Press::AutoAdjust, 0, ++sequence), Code::AutoAdjustUnavailable);
        Check(asked.empty(), "a refused press asks the stage 2 button nothing");

        // The condition's own position; an estimate can be asked for.
        view.emplace();
        view->source = LivePlacementSource::fixed_condition;
        view->serial = 3;
        available = true;
        auto state = State(dispatcher);
        Check(row_of(state).allowed && row_of(state).reason.empty(), "the button is allowed while Live runs and an estimate can be asked for");
        Check(SendPress(dispatcher, Press::AutoAdjust, 3, ++sequence).success && asked == std::vector<std::uint32_t>{3},
            "a taken press reaches the stage 2 button with the serial of the picture");
        // A stale serial is the stage 2 button's to judge (it takes the press, changes nothing and says why in the band).
        Check(SendPress(dispatcher, Press::AutoAdjust, 2, ++sequence).success && asked.back() == 2,
            "a press with a stale serial is passed on as it is");
        taken = false;
        Refused(SendPress(dispatcher, Press::AutoAdjust, 3, ++sequence), Code::AutoAdjustUnavailable);
        taken = true;

        // An estimate is asked for, then runs: the button stays allowed and a second press is passed on (the stage 2 button adds nothing).
        for (const auto activity : {Activity::requested, Activity::estimating}) {
            view->activity = activity;
            state = State(dispatcher);
            Check(row_of(state).allowed, "the button stays allowed while an estimate is asked for or runs");
            const auto before = asked.size();
            Check(SendPress(dispatcher, Press::AutoAdjust, 3, ++sequence).success && asked.size() == before + 1,
                "a second press while an estimate is asked for or runs is taken");
            const auto focus_refused = std::ranges::all_of(state.focus, [&](const WpdAgentV3FocusRow& row) {
                return !row.auto_focus.allowed && !row.focus_near.allowed && !row.focus_far.allowed;
            });
            if (focus_entrance) {
                Check(focus_refused && std::ranges::all_of(state.focus, [&](const WpdAgentV3FocusRow& row) {
                    return row.auto_focus.reason == busy && row.focus_near.reason == busy && row.focus_far.reason == busy;
                }), "while an estimate is asked for or runs the focus rows say the sentence of a busy camera");
                Refused(SendPress(dispatcher, Press::AutoFocus, 0, ++sequence, "CAM-B"), Code::FocusUnavailable);
                Check(reserves == 0 && !reserved, "a focus press while an estimate is asked for or runs reserves nothing");
            } else {
                const auto standard = std::string(capture_stage_text::DescribeFocusReason(capture_stage_text::FocusReason::NotInThisBuild));
                Check(focus_refused && state.focus.front().auto_focus.reason == standard,
                    "without the focus entrance the focus rows stay the standard build's");
            }
            const auto focus_row = std::ranges::find(state.presses, Press::AutoFocus, &WpdAgentV3PressStatus::press);
            Check(focus_row != state.presses.end() && !focus_row->allowed, "the focus presses of the table follow the rows");
        }

        // The estimate is drawn: P is auto-button with the next serial, and a capture is judged against it.
        view->activity = Activity::idle;
        view->source = LivePlacementSource::auto_button;
        view->serial = 4;
        state = State(dispatcher);
        Check(state.placement.source == WpdAgentV3PlacementSource::AutoButton && state.placement.serial == 4 && state.capture.allowed.allowed,
            "the estimated position is said as auto-button with its serial and a capture is allowed");
        Refused(SendPress(dispatcher, Press::CapturePair, 3, ++sequence), Code::SeenSerialChanged);
        Refused(SendPress(dispatcher, Press::CapturePair, 4, ++sequence), Code::CompositeNotReady);
        Check(frozen_serial == std::optional<std::uint32_t>(4), "a capture after the estimate is frozen with the estimate's serial");

        if (focus_entrance) {
            // A focus press first: the frames of the estimate are held while it owns a camera; "自動調整" is still taken (the estimate waits).
            Check(SendPress(dispatcher, Press::AutoFocus, 0, ++sequence, "CAM-B").success && reserves == 1 && reserved &&
                live.estimate_frames_held, "a focus press holds the frames of the estimate");
            Check(row_of(State(dispatcher)).allowed && SendPress(dispatcher, Press::AutoAdjust, 4, ++sequence).success && asked.back() == 4,
                "the button is taken while a focus press owns a camera");
            dispatcher.Tick();
            Check(live.estimate_frames_held, "the frames stay held while the focus press owns a camera");
            reserved = false;
            dispatcher.Tick();
            Check(!live.estimate_frames_held, "a tick gives the frames back once the focus press ended");
        } else {
            dispatcher.Tick();
            Check(live.estimate_hold_calls == 0 && !live.estimate_frames_held,
                "without the focus entrance the frames of the estimate are never held");
        }

        // Live stops: refused again.
        live.camera = WpdAgentCameraState::Stopped;
        live.start_allowed = true;
        Check(refused_row(State(dispatcher), Code::LiveNotRunning), "the button is refused again once Live stopped");
        Refused(SendPress(dispatcher, Press::AutoAdjust, 4, ++sequence), Code::LiveNotRunning);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The camera settings of the Agent (#416, #351): the session's side of the boundary of the settings screen. A boundary of records and fixed
// answers stands in for the screen of the development preview, so what is held here is what the session gives it and does with its answers:
// the conditions it fills in from its own state, the presses it refuses while the screen reads or writes, the Live control it sends for the
// screen, the clock it gives the screen on every tick and the wait it makes when it closes. The screen itself, and this same boundary over the
// screen of the development preview, are held by tests/settings_write_dev_operator_agreement_tests.cpp. Nothing here reaches a camera.
// ---------------------------------------------------------------------------------------------------------------------
WpdAgentV3CameraSettings FixedSettings() {
    WpdAgentV3CameraSettings settings;
    settings.offer = "両台の設定を読めます。";
    for (std::size_t index = 0; index < kWpdAgentV3CameraSettingsControlNames.size(); ++index)
        settings.controls.push_back({static_cast<WpdAgentV3CameraSettingsControl>(index), "押す", {true, true}});
    return settings;
}

struct SettingsProbe {
    using Clock = WpdAgentSettingsWriteBoundary::Clock;
    // What the session gave, by the function that was called.
    std::vector<WpdAgentSettingsWriteConditions> state_conditions, press_conditions, advance_conditions;
    std::vector<Clock::time_point> advance_times;
    std::vector<WpdAgentV3CameraSettingsAction> pressed;
    // What the boundary answers.
    std::optional<Code> refusal;
    WpdAgentSettingsWriteLive live{WpdAgentSettingsWriteLive::None};
    bool busy{}, panel_open{}, holds_capture{}, close_failed{}, lifetime_permits{true}, closed_in_time{true};
    // The screen asks for the Live start only when it was given "cameras closed" (as its close of the panel does, #465 B-4); without it the probe
    // answers `live` whatever it was given.
    bool live_only_when_closed{};
    std::string busy_text{"設定の書き込み・読み直しの途中です。終わるまで、ほかの操作はできません。"};
    // What the session did with the answers.
    unsigned clear_views{}, live_stops_taken{}, stops{}, waits{};
    std::chrono::milliseconds close_budget{}, waited{};

    WpdAgentSettingsWriteBoundary Boundary() {
        WpdAgentSettingsWriteBoundary boundary;
        boundary.state = [this](const WpdAgentSettingsWriteConditions& conditions) {
            state_conditions.push_back(conditions);
            return FixedSettings();
        };
        boundary.press = [this](const WpdAgentV3Request& request, const WpdAgentSettingsWriteConditions& conditions, Clock::time_point) {
            pressed.push_back(request.settings_action);
            press_conditions.push_back(conditions);
            WpdAgentSettingsWritePress answer;
            answer.refusal = refusal;
            if (!refusal) answer.live = (live_only_when_closed && !conditions.live_stopped_and_closed) ? WpdAgentSettingsWriteLive::None : live;
            return answer;
        };
        boundary.live_stop_taken = [this](Clock::time_point) { ++live_stops_taken; };
        boundary.advance = [this](const WpdAgentSettingsWriteConditions& conditions, Clock::time_point now) {
            advance_conditions.push_back(conditions);
            advance_times.push_back(now);
        };
        boundary.clear_view = [this] { ++clear_views; };
        boundary.panel_open = [this] { return panel_open; };
        boundary.busy = [this] { return busy; };
        boundary.holds_capture = [this] { return holds_capture || busy; };
        boundary.close_failed = [this] { return close_failed; };
        boundary.busy_text = [this] { return busy_text; };
        boundary.lifetime_permits = [this](std::chrono::milliseconds budget) {
            close_budget = budget;
            return lifetime_permits;
        };
        boundary.stop = [this] { ++stops; };
        boundary.wait_closed = [this](std::chrono::milliseconds budget) {
            ++waits;
            waited = budget;
            return closed_in_time;
        };
        return boundary;
    }
};

// The seven conditions as seven marks in a fixed order: ready, shown, live stoppable, live stopped and closed, capture running, capture
// failed, closing. A mark is a letter when the condition holds and a dash when it does not.
std::string Flags(const WpdAgentSettingsWriteConditions& c) {
    std::string out;
    out += c.ready ? 'R' : '-';
    out += c.shown ? 'S' : '-';
    out += c.live_stoppable ? 'L' : '-';
    out += c.live_stopped_and_closed ? 'C' : '-';
    out += c.capture_running ? 'K' : '-';
    out += c.capture_failed ? 'F' : '-';
    out += c.closing ? 'X' : '-';
    return out;
}

void CheckConditions(const WpdAgentSettingsWriteConditions& got, const std::string& expected, const std::string& what) {
    const auto message = what + ": the conditions given are " + Flags(got) + ", expected " + expected + " (ready shown stoppable closed capture failed closing)";
    if (Flags(got) != expected) throw std::runtime_error(message);
}

template<class AnyDispatcher>
WpdAgentV3CameraSettings SettingsOf(AnyDispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-settings";
    request.operation = WpdAgentV3Operation::CameraSettings;
    const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForCameraSettings(request.request_id, kAliases));
    Check(response.ok && response.response.success, "dispatcher returned the state of the camera settings");
    return std::get<WpdAgentV3CameraSettings>(response.response.payload);
}

WpdAgentV3Request SettingsPressRequest(WpdAgentV3CameraSettingsAction action, unsigned sequence, std::string alias = {}) {
    WpdAgentV3Request request;
    request.request_id = "test-settings-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press = Press::CameraSettings;
    const auto id = std::to_string(sequence);
    request.press_id = std::string(32 - id.size(), '0') + id;
    request.settings_action = action;
    request.camera_alias = std::move(alias);
    request.seen_panel_serial = 1;
    request.seen_view_serial = 1;
    return request;
}

template<class AnyDispatcher>
WpdAgentV3Response SendSettingsPress(AnyDispatcher& dispatcher, WpdAgentV3CameraSettingsAction action, unsigned sequence, std::string alias = {}) {
    const auto request = SettingsPressRequest(action, sequence, std::move(alias));
    const auto received = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
    Check(received.ok, "dispatcher returned a valid camera settings press answer");
    return received.response;
}

// The answer to a wire that no client of this repository would build (a field that must not be there, a number out of range): only a refusal
// of the request itself can come back.
template<class AnyDispatcher>
std::string RefusalOfWire(AnyDispatcher& dispatcher, const std::string& wire, const std::string& request_id) {
    const auto received = ParseWpdAgentV3Response(dispatcher.Handle(wire), Expect::ForRefusal(request_id));
    Check(received.ok && !received.response.success, "the request is refused by name");
    return received.response.result_code;
}

std::string Replaced(std::string wire, const std::string& from, const std::string& to) {
    const auto at = wire.find(from);
    Check(at != std::string::npos && wire.find(from, at + 1) == std::string::npos, "the part of the wire to change is there exactly once");
    wire.replace(at, from.size(), to);
    return wire;
}

// Design 5(a) item 10 (the session's half) and the "主の事情ごとの断り": the conditions the session fills in from its own state. A condition
// is only true when the session itself knows it: Live stopped and closed, no capture, no recording destination preparation, no focus press,
// and an Agent that lives longer than the longest write and its close.
void TestCameraSettingsConditions() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    SettingsProbe probe;
    bool focus_reserved = false, finish_preparation = false;
    std::mutex mutex;
    std::condition_variable_any worker_gate;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.settings_write = probe.Boundary();
    boundaries.focus_busy = [&](FakeStage2&) { return focus_reserved; };
    boundaries.focus_view = [&](FakeStage2&, const std::string& alias) {
        WpdAgentV3FocusRow row;
        row.alias = alias;
        const std::string why = "前の操作が終わるまで待ってください";
        row.auto_focus = {Press::AutoFocus, false, why};
        row.focus_near = {Press::FocusNear, false, why};
        row.focus_far = {Press::FocusFar, false, why};
        row.status = focus_reserved ? WpdAgentV3FocusStatus::Running : WpdAgentV3FocusStatus::Idle;
        if (focus_reserved) row.text = "ピント微調整中…";
        return row;
    };
    boundaries.reserve_focus = [](FakeStage2&, const std::string&, Press) { return false; };
    boundaries.capture_ready = [](FakeStage2&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.freeze_capture = [](FakeStage2&, const records::RunId&, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) {
        WpdAgentStillCaptureJob job;
        job.run = [](CameraHoldSession&, WpdAgentStillCaptureControl&) { return WpdAgentStillCaptureCompletion{}; };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return std::optional{std::move(job)};
    };
    boundaries.prepare_recording_destination = [&](std::string_view, std::stop_token stop, WpdAgentStillClock::time_point) {
        std::unique_lock lock(mutex);
        worker_gate.wait_for(lock, stop, std::chrono::seconds{3}, [&] { return finish_preparation; });
        return RecordingDestinationPreparationPairResult{RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::PreparedCameraMemory},
            RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory}};
    };
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    unsigned sequence = 0;
    const auto conditions = [&] {
        (void)SettingsOf(dispatcher);
        return probe.state_conditions.back();
    };

    Check(session.SupportsCameraSettings(), "a session given the boundary offers the operation and the press");
    CheckConditions(conditions(), "RS-C---", "Live stopped and closed, nothing else runs");
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, State(dispatcher).holds.front().hold_serial, ++sequence).success,
        "the synthetic root is acknowledged");

    // The Agent's own time: the screen is asked for the longest write and the close budget of a camera, and says no when they do not fit.
    probe.lifetime_permits = false;
    CheckConditions(conditions(), "-S-C---", "the Agent does not live long enough for a write and its close");
    Check(probe.close_budget == kWpdAgentStillCloseBudget && kWpdAgentStillCloseBudget == std::chrono::seconds{45},
        "the session asks for the close budget of a camera (45 seconds)");
    probe.lifetime_permits = true;

    // A focus press that owns a camera.
    focus_reserved = true;
    CheckConditions(conditions(), "-S-C---", "a focus press owns a camera");
    focus_reserved = false;
    CheckConditions(conditions(), "RS-C---", "the focus press ended");

    // A recording destination preparation that holds both cameras: not ready, the screen is told a capture-like operation runs (it takes no
    // press, so the control that closes its panel is not offered), and a press of the screen is refused without being given to it.
    Check(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, ++sequence).success, "the preparation starts");
    CheckConditions(conditions(), "-S-CK--", "a recording destination preparation runs");
    const auto given_before = probe.pressed.size();
    Refused(SendSettingsPress(dispatcher, WpdAgentV3CameraSettingsAction::OpenPanel, ++sequence), Code::LiveRunning);
    Check(probe.pressed.size() == given_before, "a press of the screen is not given to the screen while a preparation runs");
    {
        std::lock_guard lock(mutex);
        finish_preparation = true;
    }
    worker_gate.notify_all();
    const auto finish_by = WpdAgentStillClock::now() + std::chrono::seconds{3};
    while (Preparation(dispatcher).status == WpdAgentV3RecordingDestinationPreparationStatus::Running && WpdAgentStillClock::now() < finish_by) {
        dispatcher.Tick();
        std::this_thread::yield();
    }
    CheckConditions(conditions(), "RS-C---", "the preparation ended and both cameras are closed");

    // Live runs, and Live stops (the cameras are not closed yet).
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    CheckConditions(conditions(), "--L----", "Live runs: the screen may stop it, and is not shown");
    live.camera = WpdAgentCameraState::Stopping;
    CheckConditions(conditions(), "-------", "Live is being stopped: nothing yet");

    // A capture under way: the screen is told, and is given a press all the same (it refuses it itself, with the code it owns).
    live.camera = WpdAgentCameraState::Live;
    Check(SendPress(dispatcher, Press::CapturePair, 0, ++sequence).success, "a capture is taken");
    CheckConditions(conditions(), "----K--", "a capture is under way");
    Check(SendSettingsPress(dispatcher, WpdAgentV3CameraSettingsAction::OpenPanel, ++sequence).success &&
        Flags(probe.press_conditions.back()) == "----K--", "a press of the screen is given the screen with the capture marked as running");
    Check(SendPress(dispatcher, Press::StopLive, 0, ++sequence).success, "the capture is stopped before its cameras are used");
    live.finish_live_close = true;
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; WpdAgentStillClock::now() < end;) {
        dispatcher.Tick();
        if (State(dispatcher).capture.status == WpdAgentV3CaptureStatus::Ended) break;
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    CheckConditions(conditions(), "RS-C---", "the capture ended and Live is stopped and closed");
    Check(!dispatcher.ParentEnded() && dispatcher.Shutdown(), "the session closes");
    Check(probe.stops >= 1, "closing asks the screen to stop");
}

// Stage 2 still ends the session before (its hand check or its lanes have not ended, #457): it refuses StartLive, while stage 1 has closed the cameras'
// sessions. What reads "the camera sessions are closed" (the settings screen's conditions, the recording destination preparation, the release of a hold,
// the facts of the calibration) is not held back by that wait; the rows that advise a press of StartLive are. A stage 2 that cannot say it judges by the
// row of StartLive, as before #457. Nothing here reaches a camera.
void TestSessionsClosedWhileStageTwoEnds() {
    using Action = WpdAgentV3CameraSettingsAction;
    const std::string stopping = "ライブを停止しています。終わるまでお待ちください";
    const auto start_row = [](const WpdAgentV3StatePayload& state) {
        return std::ranges::find_if(state.presses, [](const auto& item) { return item.press == Press::StartLive; });
    };
    const auto release_row = [](const WpdAgentV3StatePayload& state) {
        return std::ranges::find_if(state.presses, [](const auto& item) { return item.press == Press::ReleaseCameraHold; });
    };
    {
        const Sandbox sandbox;
        const auto root = records::TrustedRecordRoot::ForKnownFolder();
        FakeLive live;
        live.capture_transitions = true;
        live.session_ending = true;
        SettingsProbe probe;
        std::atomic<unsigned> prepared{0};
        WpdAgentStage3Boundaries<FakeStage2Ending> boundaries{root, [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.settings_write = probe.Boundary();
        boundaries.prepare_recording_destination = [&](std::string_view, std::stop_token, WpdAgentStillClock::time_point) {
            ++prepared;
            return RecordingDestinationPreparationPairResult{
                RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::PreparedCameraMemory},
                RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory}};
        };
        SessionEnding session(boundaries, live);
        DispatcherEnding dispatcher(session, 1, [] { return true; });
        unsigned sequence = 0;
        const auto conditions = [&] {
            (void)SettingsOf(dispatcher);
            return probe.state_conditions.back();
        };

        // The scene: every camera Stopped, stage 1 allows a start and has no worker, starter or close under way; stage 2 waits.
        Check(live.camera == WpdAgentCameraState::Stopped && live.start_allowed && !live.stage1_working && !live.stage1_blocked,
            "stage 1 has closed its session while stage 2 waits");
        // A row that advises or sends StartLive reads the row of StartLive, which holds the wait.
        auto state = State(dispatcher);
        auto start = start_row(state);
        Check(start != state.presses.end() && !start->allowed && start->reason == stopping,
            "the row of StartLive says that the session before is ending");
        Check(std::ranges::none_of(state.capture.rows, IsLiveIdleRow), "the row liveIdle is not said while the start is refused");
        Refused(SendPress(dispatcher, Press::StartLive, 0, ++sequence), Code::LiveRunning);
        Check(live.start_count == 0, "a StartLive that stage 2 refuses sends nothing");
        // The release of a hold reads "closed": its row is allowed and the press releases the hold.
        Check(state.holds.size() == 1, "the new root has its first hold");
        Check(release_row(state) != state.presses.end() && release_row(state)->allowed, "the row of the release of a hold is allowed while stage 2 waits");
        // The settings screen: shown and ready, and its press is given the same conditions.
        CheckConditions(conditions(), "RS-C---", "closed while stage 2 waits");
        Check(SendSettingsPress(dispatcher, Action::OpenPanel, ++sequence).success && Flags(probe.press_conditions.back()) == "RS-C---",
            "the screen is opened while stage 2 waits");
        // The facts of the calibration say the sessions are closed.
        Check(session.CalibrationFacts().sessions_closed, "the calibration is told that the sessions are closed");
        // The release of the first hold is taken.
        Check(SendPress(dispatcher, Press::ReleaseCameraHold, state.holds.front().hold_serial, ++sequence).success && State(dispatcher).holds.empty(),
            "the hold is released while stage 2 waits");
        // The wait ends: the row says it may start, the rows that advise it come back, and the conditions are the same. Then it waits again.
        live.session_ending = false;
        state = State(dispatcher);
        start = start_row(state);
        Check(start != state.presses.end() && start->allowed && std::ranges::any_of(state.capture.rows, IsLiveIdleRow),
            "once the wait is over StartLive is allowed and the row liveIdle is said");
        CheckConditions(conditions(), "RS-C---", "closed and nothing waits");
        live.session_ending = true;
        // The recording destination preparation: allowed, taken once, and it opens both cameras only after every session is closed.
        Check(Preparation(dispatcher).allowed, "the preparation is offered while stage 2 waits");
        Check(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, ++sequence).success, "the preparation is taken while stage 2 waits");
        const auto finish_by = WpdAgentStillClock::now() + std::chrono::seconds{3};
        while ((prepared.load() == 0 || Preparation(dispatcher).status == WpdAgentV3RecordingDestinationPreparationStatus::Running) &&
            WpdAgentStillClock::now() < finish_by) {
            dispatcher.Tick();
            std::this_thread::yield();
        }
        Check(prepared.load() == 1 && !live.stage1_working && live.camera == WpdAgentCameraState::Stopped,
            "the preparation ran once, with no camera work of the Live session under way");
        Check(!dispatcher.ParentEnded() && dispatcher.Shutdown(), "the session closes");
    }
    {
        // A stage 2 that cannot say whether the sessions are closed is judged by the row of StartLive, as before #457: with the wait on, the sessions are
        // taken as not closed, the release of a hold is refused with liveRunning, the screen is not shown and the calibration is told they are open.
        const Sandbox sandbox;
        const auto root = records::TrustedRecordRoot::ForKnownFolder();
        FakeLive live;
        live.capture_transitions = true;
        live.session_ending = true;
        SettingsProbe probe;
        WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.settings_write = probe.Boundary();
        Session session(boundaries, live);
        Dispatcher dispatcher(session, 1, [] { return true; });
        const auto state = State(dispatcher);
        Check(state.holds.size() == 1 && release_row(state) != state.presses.end() && !release_row(state)->allowed &&
            release_row(state)->reason == wpd_agent_v3_session_detail::RefusalText(Code::LiveRunning),
            "a stage 2 without the word judges by the row of StartLive: the release of a hold is not allowed");
        Refused(SendPress(dispatcher, Press::ReleaseCameraHold, state.holds.front().hold_serial, 1), Code::LiveRunning);
        (void)SettingsOf(dispatcher);
        CheckConditions(probe.state_conditions.back(), "-------", "a stage 2 without the word: closed is the row of StartLive");
        Check(!session.CalibrationFacts().sessions_closed, "a stage 2 without the word: the calibration is told that the sessions are open");
        live.session_ending = false;
        Check(session.CalibrationFacts().sessions_closed && SendPress(dispatcher, Press::ReleaseCameraHold, state.holds.front().hold_serial, 2).success,
            "without the wait the meaning is the same as before: closed, and the hold is released");
        Check(SendPress(dispatcher, Press::StartLive, 0, 3).success && live.start_count == 1, "a person's StartLive is taken once when nothing waits");
    }
}

// #466: the release of a hold does not wait for the camera sessions to be closed. A camera that failed keeps StartLive refused until a
// StopLive acknowledgement, and a person who has to release a hold before the next capture is not stopped by that. The press is taken when
// every camera is Stopped or Failed (one at least Failed) and stage 1 has no Live start, worker or close under way and no unconfirmed
// close; Live that runs, starts or stops keeps the refusal of Live running. The press sends nothing to a camera.
void TestReleaseWithAFailedCamera() {
    const auto release_row = [](const WpdAgentV3StatePayload& state) {
        return std::ranges::find_if(state.presses, [](const auto& item) { return item.press == Press::ReleaseCameraHold; });
    };
    const auto live_running_text = wpd_agent_v3_session_detail::RefusalText(Code::LiveRunning);
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    unsigned sequence = 0;

    // The camera failed and StartLive is refused (the session waits for the acknowledgement of a person).
    live.camera = WpdAgentCameraState::Failed;
    live.start_allowed = false;
    const auto initial = State(dispatcher);
    Check(initial.holds.size() == 1, "the new root has its first hold");
    const auto serial = initial.holds.front().hold_serial;
    const auto start_row = std::ranges::find_if(initial.presses, [](const auto& item) { return item.press == Press::StartLive; });
    Check(start_row != initial.presses.end() && !start_row->allowed, "the failed camera keeps StartLive refused");
    Check(release_row(initial) != initial.presses.end() && release_row(initial)->allowed && release_row(initial)->reason.empty(),
        "the release of a hold is allowed with a failed camera and nothing running");

    // Work of stage 1 that is under way, or a close that was not confirmed, keeps the refusal.
    live.stage1_working = true;
    {
        const auto state = State(dispatcher);
        Check(release_row(state) != state.presses.end() && !release_row(state)->allowed && release_row(state)->reason == live_running_text,
            "a Live start, worker or close under way refuses the release row");
        Refused(SendPress(dispatcher, Press::ReleaseCameraHold, serial, ++sequence), Code::LiveRunning);
    }
    live.stage1_working = false;
    live.stage1_blocked = true;
    {
        const auto state = State(dispatcher);
        Check(release_row(state) != state.presses.end() && !release_row(state)->allowed && release_row(state)->reason == live_running_text,
            "a stage 1 session that was not confirmed closed refuses the release row");
        Refused(SendPress(dispatcher, Press::ReleaseCameraHold, serial, ++sequence), Code::LiveRunning);
    }
    live.stage1_blocked = false;

    // Live that runs, starts or stops is not a failed camera: the refusal stays what it was.
    for (const auto camera : {WpdAgentCameraState::Live, WpdAgentCameraState::Starting, WpdAgentCameraState::Stopping}) {
        live.camera = camera;
        const auto state = State(dispatcher);
        Check(release_row(state) != state.presses.end() && !release_row(state)->allowed && release_row(state)->reason == live_running_text,
            "a camera that runs, starts or stops refuses the release row");
        Refused(SendPress(dispatcher, Press::ReleaseCameraHold, serial, ++sequence), Code::LiveRunning);
    }

    // A stopped camera whose session is not closed (StartLive refused, none failed) is not the failed case either.
    live.camera = WpdAgentCameraState::Stopped;
    {
        const auto state = State(dispatcher);
        Check(release_row(state) != state.presses.end() && !release_row(state)->allowed && release_row(state)->reason == live_running_text,
            "stopped cameras whose session is not closed keep the refusal");
    }

    // The failed camera again, nothing running: the press is taken, the hold is released, and nothing is sent to a camera.
    live.camera = WpdAgentCameraState::Failed;
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, serial, ++sequence).success && State(dispatcher).holds.empty(),
        "the hold is released while a camera is failed");
    Check(live.start_count == 0 && live.stop_count == 0 && live.camera == WpdAgentCameraState::Failed,
        "the release sent nothing to a camera and opened no session");
}

// The presses that are refused while the screen reads or writes, with the codes of each press; the state says so too. A screen that holds
// capture (a record of an earlier write) refuses the capture and nothing else.
void TestCameraSettingsBusy() {
    const Sandbox sandbox;
    FakeLive live;
    live.capture_transitions = true;
    SettingsProbe probe;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.settings_write = probe.Boundary();
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    unsigned sequence = 0;
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, State(dispatcher).holds.front().hold_serial, ++sequence).success,
        "the synthetic root is acknowledged");

    probe.busy = true;
    const auto busy = State(dispatcher);
    Check(busy.presses.size() == kWpdAgentV3Presses.size() && std::ranges::none_of(busy.presses, &WpdAgentV3PressStatus::allowed),
        "while the screen reads or writes no press of the table is allowed");
    Check(std::ranges::all_of(busy.presses, [&](const WpdAgentV3PressStatus& row) {
        return row.press == Press::CapturePair || row.reason == probe.busy_text;
    }), "the rows say what the screen says (the sentence of the screen), the capture row its own");
    Check(!busy.capture.allowed.allowed && busy.capture.allowed.code == Code::SettingsWriteHold, "the capture is refused with the code of a write");
    struct Refusal {
        Press press;
        std::string alias;
        std::uint32_t serial;
        Code code;
    };
    // The first of settingsWriteHold, liveRunning, liveNotRunning and captureRunning that the press may carry (the document's table of codes).
    const std::vector<Refusal> table{{Press::StartLive, {}, 0, Code::LiveRunning}, {Press::StopLive, {}, 0, Code::LiveNotRunning},
        {Press::StepPosition, "CAM-B", 0, Code::LiveNotRunning}, {Press::CapturePair, {}, 0, Code::SettingsWriteHold},
        {Press::AutoFocus, "CAM-B", 0, Code::SettingsWriteHold}, {Press::FocusNear, "CAM-B", 0, Code::SettingsWriteHold},
        {Press::FocusFar, "CAM-B", 0, Code::SettingsWriteHold}, {Press::ReturnToAutomatic, {}, 0, Code::LiveNotRunning},
        {Press::AutoAdjust, {}, 0, Code::LiveNotRunning}, {Press::ReleaseCameraHold, {}, 1, Code::LiveRunning},
        {Press::ApproveCaptureSettings, {}, 1, Code::CaptureRunning}};
    for (const auto& row : table) Refused(SendPress(dispatcher, row.press, row.serial, ++sequence, row.alias), row.code);
    Check(live.start_count == 0 && live.stop_count == 0, "no refused press reached the cameras");
    // The screen's own presses are still its own: a pick, a cancel or a reread is given to it while it works (it refuses them itself).
    Check(SendSettingsPress(dispatcher, WpdAgentV3CameraSettingsAction::Reread, ++sequence).success && probe.pressed.size() == 1,
        "a press of the screen is given to the screen while it works");

    // The screen is idle again: Live starts, the confirmation or the result ends with it (the panel does not stand here: see
    // TestCameraSettingsPanelStands), and a start that is refused ends nothing.
    probe.busy = false;
    Check(SendPress(dispatcher, Press::StartLive, 0, ++sequence).success && live.start_count == 1 && probe.clear_views == 1,
        "a Live start that is taken ends the confirmation or the result of the screen");
    Refused(SendPress(dispatcher, Press::StartLive, 0, ++sequence), Code::LiveRunning);
    Check(probe.clear_views == 1, "a Live start that is refused ends nothing");

    // Live runs: a record of an earlier write refuses the capture with the code of a write, and nothing else.
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    Refused(SendPress(dispatcher, Press::CapturePair, 0, ++sequence), Code::CompositeNotReady);
    probe.holds_capture = true;
    Refused(SendPress(dispatcher, Press::CapturePair, 0, ++sequence), Code::SettingsWriteHold);
    const auto held = State(dispatcher);
    Check(!held.capture.allowed.allowed && held.capture.allowed.code == Code::SettingsWriteHold, "the state says the capture is held by the screen");
    const auto stop = std::ranges::find(held.presses, Press::StopLive, &WpdAgentV3PressStatus::press);
    Check(stop != held.presses.end() && stop->allowed, "a held capture does not hold the Live stop");
    probe.holds_capture = false;
}

// The Live start of the operator while the settings panel stands (#416). The preview's "ライブ再開" cannot be pressed then (CanRestartPreview has
// !PanelHoldsLive, and PressLiveSession checks the same), so the press changes nothing: no start is sent, the panel and the view stay, and
// the refusal is the code the press carries for a screen that holds the cameras (liveRunning). With the panel closed and a confirmation or a
// result standing, the press starts Live and ends the view, as before. The Live start that the screen asks for when it closes the panel is its
// own path (SendLive) and is not held by the panel.
void TestCameraSettingsPanelStands() {
    using Action = WpdAgentV3CameraSettingsAction;
    const Sandbox sandbox;
    FakeLive live;
    live.capture_transitions = true;
    SettingsProbe probe;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.settings_write = probe.Boundary();
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    unsigned sequence = 0;

    // Both Live sessions are stopped and closed, so that stage 2 would take a start, and the panel stands.
    live.camera = WpdAgentCameraState::Stopped;
    live.start_allowed = true;
    probe.panel_open = true;
    Refused(SendPress(dispatcher, Press::StartLive, 0, ++sequence), Code::LiveRunning);
    Refused(SendPress(dispatcher, Press::StartLive, 0, ++sequence), Code::LiveRunning);
    Check(live.start_count == 0 && live.stop_count == 0, "a Live start while the panel stands does not reach stage 2");
    Check(probe.clear_views == 0, "a Live start while the panel stands ends neither the panel nor the view");
    Check(probe.pressed.empty() && live.camera == WpdAgentCameraState::Stopped, "a Live start while the panel stands changes nothing else");

    // The screen's own Live start, asked for by the close of the panel, is not held by the panel (the screen closes the panel first; this probe
    // keeps the flag up to show that the session's own path does not read it).
    probe.live = WpdAgentSettingsWriteLive::StartLive;
    Check(SendSettingsPress(dispatcher, Action::ClosePanel, ++sequence).success && live.start_count == 1 && probe.clear_views == 1,
        "the Live start that the closing screen asks for is sent while the flag stands");
    probe.live = WpdAgentSettingsWriteLive::None;

    // The panel is closed and a confirmation or a result stands: the press starts Live and ends the view.
    live.camera = WpdAgentCameraState::Stopped;
    live.start_allowed = true;
    probe.panel_open = false;
    Check(SendPress(dispatcher, Press::StartLive, 0, ++sequence).success && live.start_count == 2 && probe.clear_views == 2,
        "with the panel closed a Live start is taken and ends the confirmation or the result");
}

// The Live control that the screen asks for, the clock the session gives it, and what a camera that could not be closed does to Live.
void TestCameraSettingsLive() {
    using Action = WpdAgentV3CameraSettingsAction;
    const Sandbox sandbox;
    FakeLive live;
    live.capture_transitions = true;
    SettingsProbe probe;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.settings_write = probe.Boundary();
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    unsigned sequence = 0;

    // The panel was opened while Live runs: the session sends the stop by the path of the Live button, and tells the screen it was taken.
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    probe.live = WpdAgentSettingsWriteLive::StopLive;
    Check(SendSettingsPress(dispatcher, Action::OpenPanel, ++sequence).success && live.stop_count == 1 && probe.live_stops_taken == 1,
        "the Live stop that the screen asked for is sent, and the screen is told it was taken");
    // Stage 2 does not take the stop (it is not in a state to): the press is taken, the screen is not told.
    live.camera = WpdAgentCameraState::Live;
    live.capture_transitions = false;
    Check(SendSettingsPress(dispatcher, Action::OpenPanel, ++sequence).success && live.stop_count == 1 && probe.live_stops_taken == 1,
        "a stop that was not taken is not reported as taken");
    // No request, no Live control.
    probe.live = WpdAgentSettingsWriteLive::None;
    live.capture_transitions = true;
    Check(SendSettingsPress(dispatcher, Action::Pick, ++sequence, "CAM-B").success && live.stop_count == 1 && live.start_count == 0,
        "a press that asks for nothing sends no Live control");
    // The panel is closed and Live starts again; the confirmation and the panel go with it.
    live.camera = WpdAgentCameraState::Stopped;
    live.start_allowed = true;
    probe.live = WpdAgentSettingsWriteLive::StartLive;
    const auto cleared = probe.clear_views;
    Check(SendSettingsPress(dispatcher, Action::ClosePanel, ++sequence).success && live.start_count == 1 && probe.clear_views == cleared + 1,
        "the Live start that the screen asked for is sent and ends the panel");
    probe.live = WpdAgentSettingsWriteLive::None;

    // Every tick gives the screen its conditions and the clock, in the order of the ticks.
    const auto ticks = probe.advance_conditions.size();
    dispatcher.Tick();
    dispatcher.Tick();
    dispatcher.Tick();
    Check(probe.advance_conditions.size() == ticks + 3 && probe.advance_times.size() == probe.advance_conditions.size(),
        "the screen is advanced once on every tick");
    Check(std::is_sorted(probe.advance_times.begin(), probe.advance_times.end()), "the clock given to the screen does not go back");

    // A camera of the screen that could not be closed: Live is not started again, not by the screen and not by the operator, the screen is told
    // the capture failed, and the Agent ends keeping its lease.
    live.camera = WpdAgentCameraState::Stopped;
    live.start_allowed = true;
    probe.close_failed = true;
    dispatcher.Tick();
    CheckConditions(probe.advance_conditions.back(), "RS-C---", "the tick that learns of the failure is given the conditions as they were");
    (void)SettingsOf(dispatcher);
    CheckConditions(probe.state_conditions.back(), "-S-C-F-", "a camera of the screen could not be closed");
    probe.live = WpdAgentSettingsWriteLive::StartLive;
    live.camera = WpdAgentCameraState::Stopped;
    live.start_allowed = true;
    const auto starts = live.start_count;
    Check(SendSettingsPress(dispatcher, Action::ClosePanel, ++sequence).success && live.start_count == starts,
        "the screen's own Live start is not sent after a close that was not confirmed");
    Check(SendPress(dispatcher, Press::StartLive, 0, ++sequence).result_code == "AgentFailure" && live.start_count == starts,
        "the operator's Live start is refused as well");
    Check(!dispatcher.Shutdown() && dispatcher.SessionFaulted(), "the Agent reports that it did not close its cameras for sure");
}

// #465 B-4: the panel is closed while stage 2 still ends the session before (#457). Its StartLive would be refused and the Agent never sends it
// again by itself, so the screen is told "not closed" for this one press and answers as for a Live that stays stopped (its sentence names the way
// to start Live by hand); nothing is sent, one line is logged, and nothing is sent later either. The other presses and the state keep reading
// "closed" as stage 1 says it. A start that stage 2 refuses all the same (a change between the reads) is logged and not sent again.
void TestCameraSettingsCloseWhileStageTwoEnds() {
    using Action = WpdAgentV3CameraSettingsAction;
    const std::string withheld = "capture_pair settings_close_live_start=withheld reason=previous-session-ending";
    const std::string not_taken = "capture_pair settings_close_live_start=not_taken reason=refused";
    const Sandbox sandbox;
    FakeLive live;
    live.capture_transitions = true;
    live.session_ending = true;
    SettingsProbe probe;
    probe.live = WpdAgentSettingsWriteLive::StartLive;
    probe.live_only_when_closed = true;
    std::vector<std::string> lines;
    WpdAgentStage3Boundaries<FakeStage2Ending> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.settings_write = probe.Boundary();
    boundaries.capture_log = [&](std::string_view line) { lines.emplace_back(line); };
    SessionEnding session(boundaries, live);
    DispatcherEnding dispatcher(session, 1, [] { return true; });
    unsigned sequence = 0;
    const auto count_of = [&](const std::string& wanted) {
        return static_cast<unsigned>(std::ranges::count(lines, wanted));
    };
    const auto settings_lines = [&] {
        return static_cast<unsigned>(std::ranges::count_if(lines, [](const std::string& line) {
            return line.find("settings_close_live_start=") != std::string::npos;
        }));
    };
    Check(live.camera == WpdAgentCameraState::Stopped && live.start_allowed && live.session_ending, "stage 1 has closed its session while stage 2 waits");

    // The close while stage 2 waits: the screen is given "not closed" for this press only, asks for no start, and says one line.
    const auto cleared = probe.clear_views;
    Check(SendSettingsPress(dispatcher, Action::ClosePanel, ++sequence).success, "the close of the panel is taken while stage 2 waits");
    CheckConditions(probe.press_conditions.back(), "RS-----", "the close of the panel while stage 2 waits");
    Check(live.start_count == 0 && probe.clear_views == cleared, "no Live start is sent while stage 2 waits");
    Check(count_of(withheld) == 1 && settings_lines() == 1, "the log says once that the start was withheld, with a fixed word and no identifier");

    // The wait ends: nothing is sent later either, and the next press of the Live start is a person's.
    live.session_ending = false;
    dispatcher.Tick();
    dispatcher.Tick();
    dispatcher.Tick();
    Check(live.start_count == 0 && settings_lines() == 1, "the Agent does not send the start again when the wait ends");
    live.session_ending = true;

    // Every other press, and the state, still read "closed" while stage 2 waits (TestSessionsClosedWhileStageTwoEnds). The screen asks for the
    // Live start by the close of its panel only (wpd_agent_settings_write.cpp), so the probe asks for none by this press.
    probe.live = WpdAgentSettingsWriteLive::None;
    Check(SendSettingsPress(dispatcher, Action::OpenPanel, ++sequence).success, "another press of the screen is taken while stage 2 waits");
    CheckConditions(probe.press_conditions.back(), "RS-C---", "a press other than the close of the panel while stage 2 waits");
    Check(live.start_count == 0 && settings_lines() == 1, "a press other than the close of the panel sends no start and says no line");
    probe.live = WpdAgentSettingsWriteLive::StartLive;
    (void)SettingsOf(dispatcher);
    CheckConditions(probe.state_conditions.back(), "RS-C---", "the state while stage 2 waits");

    // Nothing waits: the close gives Live back as before, with the conditions as they were and no line.
    live.session_ending = false;
    const auto lines_before = lines.size();
    Check(SendSettingsPress(dispatcher, Action::ClosePanel, ++sequence).success && live.start_count == 1 && probe.clear_views == cleared + 1,
        "with nothing to wait for the close of the panel gives Live back");
    CheckConditions(probe.press_conditions.back(), "RS-C---", "the close of the panel when nothing waits");
    Check(lines.size() == lines_before && settings_lines() == 1, "a start that is taken says nothing of its own");

    // A start that stage 2 refuses although the screen was told "closed" (it refuses between the two reads): logged once, not sent again.
    live.camera = WpdAgentCameraState::Stopped;
    live.start_allowed = true;
    live.capture_transitions = false;
    Check(SendSettingsPress(dispatcher, Action::ClosePanel, ++sequence).success && live.start_count == 1, "a start that stage 2 refuses is not taken");
    Check(count_of(not_taken) == 1 && settings_lines() == 2, "the log says that the start was not taken");
    dispatcher.Tick();
    dispatcher.Tick();
    Check(live.start_count == 1 && count_of(not_taken) == 1, "a refused start is never sent again by the Agent");
    live.capture_transitions = true;
    Check(dispatcher.Shutdown(), "the session closes");
}

// What the session waits for when it closes: the longest write, the watchdog's limit and the close budget of a camera. A screen that did not
// end or did not close a camera makes the close unsafe (the host ends the process keeping its lease).
void TestCameraSettingsClose() {
    for (const bool closes : {true, false}) {
        const Sandbox sandbox;
        FakeLive live;
        SettingsProbe probe;
        probe.closed_in_time = closes;
        WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.settings_write = probe.Boundary();
        Session session(boundaries, live);
        Dispatcher dispatcher(session, 1, [] { return true; });
        const auto closed = dispatcher.Shutdown();
        Check(closed == closes && dispatcher.SessionFaulted() == !closes, "the close is as safe as the screen's end");
        Check(probe.stops >= 1 && probe.waits == 1, "the session asks the screen to stop and waits for it once");
        Check(probe.waited == std::chrono::seconds{120} + std::chrono::seconds{12} + std::chrono::seconds{45},
            "the wait is the longest write (120 s), the watchdog's limit (12 s) and the close budget (45 s)");
    }
}

// Design 5(c) without the screen: what the pipe refuses before anything reaches it. An Agent without the screen answers UnsupportedOperation
// and UnknownPress; one with it refuses a field that must not be there and a number out of range, and the screen is never given those.
void TestCameraSettingsWire() {
    using Action = WpdAgentV3CameraSettingsAction;
    {
        const Sandbox sandbox;
        FakeLive live;
        WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        Session session(boundaries, live);
        Dispatcher dispatcher(session, 1, [] { return true; });
        Check(!session.SupportsCameraSettings(), "the standard session has no camera settings");
        WpdAgentV3Request query;
        query.request_id = "test-settings";
        query.operation = WpdAgentV3Operation::CameraSettings;
        Check(RefusalOfWire(dispatcher, BuildWpdAgentV3Request(query), query.request_id) == "UnsupportedOperation",
            "an Agent without the screen refuses the operation as unsupported");
        const auto press = SettingsPressRequest(Action::OpenPanel, 1);
        Check(RefusalOfWire(dispatcher, BuildWpdAgentV3Request(press), press.request_id) == "UnknownPress",
            "an Agent without the screen refuses the press as unknown");
    }
    const Sandbox sandbox;
    FakeLive live;
    SettingsProbe probe;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.settings_write = probe.Boundary();
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Check(SettingsOf(dispatcher).controls.size() == kWpdAgentV3CameraSettingsControlNames.size(), "an Agent with the screen answers the operation");
    auto pick = SettingsPressRequest(Action::Pick, 1, "CAM-B");
    pick.settings_item = WpdAgentV3CameraSettingsItem::Iso;
    pick.settings_entry = 0;
    const auto wire = BuildWpdAgentV3Request(pick);
    const std::string serial = "\"seenPanelSerial\":1";
    // A value of a setting is not a field of a pick, nor is anything else the action does not name.
    Check(RefusalOfWire(dispatcher, Replaced(wire, serial, serial + ",\"value\":200"), pick.request_id) == "UnexpectedField", "a pick with a value is refused");
    Check(RefusalOfWire(dispatcher, Replaced(wire, serial, serial + ",\"propertyCode\":20495"), pick.request_id) == "UnexpectedField",
        "a pick with a property code is refused");
    Check(RefusalOfWire(dispatcher, Replaced(wire, "\"entry\":0,", ""), pick.request_id) == "UnexpectedField", "a pick without its entry is refused");
    // The numbers are the place of an entry (0 to 1,024) and a serial the screen sent (1 or more).
    Check(RefusalOfWire(dispatcher, Replaced(wire, "\"entry\":0", "\"entry\":1025"), pick.request_id) == "InvalidFieldType", "an entry beyond the longest list is refused");
    Check(RefusalOfWire(dispatcher, Replaced(wire, "\"entry\":0", "\"entry\":-1"), pick.request_id) == "InvalidFieldType", "a negative entry is refused");
    Check(RefusalOfWire(dispatcher, Replaced(wire, serial, "\"seenPanelSerial\":0"), pick.request_id) == "InvalidFieldType", "a panel serial of 0 is refused");
    Check(RefusalOfWire(dispatcher, Replaced(wire, "\"item\":\"iso\"", "\"item\":\"exposureMode\""), pick.request_id) == "InvalidFieldType",
        "an item that cannot be picked is refused");
    Check(RefusalOfWire(dispatcher, Replaced(wire, "\"cameraAlias\":\"CAM-B\"", "\"cameraAlias\":\"CAM-C\""), pick.request_id) == "UnknownCameraAlias",
        "a camera that is not registered is refused");
    auto confirm = SettingsPressRequest(Action::ConfirmWrite, 2);
    const auto confirm_wire = BuildWpdAgentV3Request(confirm);
    Check(RefusalOfWire(dispatcher, Replaced(confirm_wire, "\"seenViewSerial\":1", "\"seenViewSerial\":1,\"planId\":7"), confirm.request_id) == "UnexpectedField",
        "a confirmation with a plan of its own is refused");
    Check(probe.pressed.empty(), "none of the refused requests was given to the screen");
    // The same pick as it should be reaches the screen, with nothing but the place of an entry.
    Check(SendSettingsPress(dispatcher, Action::Pick, 3, "CAM-B").success && probe.pressed.size() == 1 && probe.pressed.back() == Action::Pick,
        "the pick that is well formed reaches the screen");
}

// A write of the cameras' settings that the screen took makes the session forget the settings it read: the next capture reads them again.
// A write that was refused, and a press of the screen that is not a write, keep them. The approval record is never touched.
void TestSettingsWriteClearsTheReadSettings() {
    using Action = WpdAgentV3CameraSettingsAction;
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    SettingsProbe probe;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.settings_write = probe.Boundary();
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    const auto left = KnownSettings();
    const auto approved = WpdAgentCaptureApprovalRecord(kRegistration, left);
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approved.begin(), approved.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    const auto record_before = records::ReadApprovedSettings(root);
    unsigned sequence = 0;

    session.ObservePreflightSettings(kRegistration, left, left);
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::Approved, "the read settings match the approval");

    // A press of the screen that writes nothing keeps the settings that were read.
    Check(SendSettingsPress(dispatcher, Action::Pick, ++sequence, "CAM-B").success, "a pick is taken");
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::Approved, "a pick keeps the settings that were read");

    // A write that the screen refuses keeps them as well.
    probe.refusal = Code::LiveRunning;
    Refused(SendSettingsPress(dispatcher, Action::ConfirmWrite, ++sequence), Code::LiveRunning);
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::Approved, "a refused write keeps the settings that were read");
    probe.refusal.reset();

    // A write that the screen takes: the settings are unread until the next capture reads them.
    Check(SendSettingsPress(dispatcher, Action::ConfirmWrite, ++sequence).success, "the write is taken");
    const auto after = State(dispatcher);
    Check(after.settings.status == WpdAgentV3SettingsStatus::Unread, "the settings read before the write are forgotten");
    Check(std::ranges::none_of(after.capture.rows, [](const WpdAgentV3Row& row) { return row.kind == "settingsWarning"; }),
        "no warning of the forgotten settings is left on the capture panel");
    Check(records::ReadApprovedSettings(root) == record_before, "the approval record is not changed by the write");

    // The next read is judged against the same record again.
    session.ObservePreflightSettings(kRegistration, left, left);
    Check(State(dispatcher).settings.status == WpdAgentV3SettingsStatus::Approved, "the next read matches the approval again");
}

// ---- The one-button recalibration as the session sees it (#351, #439) ----

WpdAgentV3Request RecalibrationPressRequest(WpdAgentV3RecalibrationAction action, std::uint32_t flow_serial, unsigned sequence) {
    WpdAgentV3Request request;
    request.request_id = "test-recalibration-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press = Press::Recalibration;
    const auto id = std::to_string(sequence);
    request.press_id = std::string(32 - id.size(), '0') + id;
    request.recalibration_action = action;
    request.seen_flow_serial = flow_serial;
    return request;
}

// ---- The capture of one camera (#351) ----
// A made-up session with the capture of one camera offered (or not), a scripted completion for each capture and the made-up Live of the other
// tests here. The completion of a capture is what the script makes of the run id; a worker can be held on a signal to look at a capture that runs.
// What a focus press that runs says in the made-up body's row.
constexpr const char* kFocusRunningText = "ピント微調整中です";

class OneCameraRig {
    // The storage and its root come first, so that they outlive the session that uses them.
    Sandbox sandbox_;
    records::TrustedRecordRoot root_;

public:
    explicit OneCameraRig(bool offer = true, bool release_first_hold = true, bool with_focus = false, bool with_room = false)
        : root_(records::TrustedRecordRoot::ForKnownFolder()) {
        live.capture_transitions = true;
        WpdAgentStage3Boundaries<FakeStage2> boundaries{root_, [] { return kRegistration; }};
        if (with_room) {
            // The free bytes of the disk of the records (#469), and the clock that says how old the number of the state is.
            boundaries.capture_room = [this]() -> std::optional<std::uint64_t> {
                ++room_reads;
                if (room_throws) throw std::runtime_error("do-not-return-this-path");
                return room;
            };
            boundaries.clock = [this] { return frozen_now.value_or(WpdAgentStillClock::now()); };
        }
        boundaries.capture_log = [this](std::string_view line) { diagnostics.emplace_back(line); };
        boundaries.settings_write_hold = [this] {
            return SettingsWriteHoldsCapture(settings_blocked ? std::optional<std::string_view>("incomplete") : std::nullopt, true);
        };
        // `ready` is what a pair capture waits for (the composite drawn and the bodies fresh); `bodies_ready` is what a capture of one camera
        // waits for (the bodies fresh alone).
        boundaries.capture_ready = [this](FakeStage2&) { return ready && bodies_ready; };
        boundaries.capture_ready_one_camera = [this](FakeStage2&) { return bodies_ready; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.freeze_capture = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t) {
            ++pair_freezes;
            return std::optional{Job(id)};
        };
        if (with_focus) {
            // A focus press that is reserved or runs: the made-up body says what runs with the sentence of its row.
            boundaries.focus_busy = [this](FakeStage2&) { return focus_running; };
            boundaries.focus_view = [this](FakeStage2&, const std::string& alias) {
                WpdAgentV3FocusRow row;
                row.alias = alias;
                const bool running = focus_running && alias == kAliases.back();
                const std::string why = running ? "" : "前の操作が終わるまで待ってください";
                row.auto_focus = {Press::AutoFocus, false, why};
                row.focus_near = {Press::FocusNear, false, why};
                row.focus_far = {Press::FocusFar, false, why};
                row.status = running ? WpdAgentV3FocusStatus::Running : WpdAgentV3FocusStatus::Idle;
                if (running) row.text = kFocusRunningText;
                return row;
            };
            boundaries.reserve_focus = [](FakeStage2&, const std::string&, Press) { return false; };
        }
        if (offer) {
            boundaries.freeze_one_camera = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>& aliases,
                std::string_view digest, WpdAgentStillClock::time_point deadline, std::uint32_t serial, int target) {
                Check(aliases == kAliases && digest == kRegistration && serial == 0 && deadline > WpdAgentStillClock::now(),
                    "the one-camera capture freezes the registered pair for the serial that was seen");
                ++one_camera_freezes;
                frozen_target = target;
                return std::optional{Job(id)};
            };
        }
        boundaries.before_capture_restart = [this] { ++restarts; };
        session.emplace(boundaries, live);
        dispatcher.emplace(*session, 1, [] { return true; });
        if (release_first_hold) {
            const auto initial = State(*dispatcher);
            Check(SendPress(*dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, ++sequence).success,
                "the synthetic root is acknowledged before capture");
        }
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
    }
    OneCameraRig(const OneCameraRig&) = delete;
    OneCameraRig& operator=(const OneCameraRig&) = delete;

    // The code a press is refused with, or nothing when it is taken.
    std::optional<Code> Send(WpdAgentV3Press press, std::uint32_t serial = 0, std::string alias = {}) {
        const auto response = SendPress(*dispatcher, press, serial, ++sequence, std::move(alias));
        const auto* refusal = std::get_if<WpdAgentV3RefusalPayload>(&response.payload);
        if (response.success) return std::nullopt;
        Check(refusal != nullptr, "a refused press has a code");
        return refusal->code;
    }

    // The answer of the operation oneCameraCapture, as a client reads it.
    WpdAgentV3OneCameraCapture Answer() {
        WpdAgentV3Request ask;
        ask.request_id = "one-camera-answer";
        ask.operation = WpdAgentV3Operation::OneCameraCapture;
        const auto received = ParseWpdAgentV3Response(dispatcher->Handle(BuildWpdAgentV3Request(ask)),
            Expect::ForOneCameraCapture(ask.request_id, kAliases));
        const auto* answer = received.ok && received.response.success ? std::get_if<WpdAgentV3OneCameraCapture>(&received.response.payload) : nullptr;
        if (answer == nullptr) throw std::runtime_error("the answer of the operation oneCameraCapture is not readable");
        return *answer;
    }

    [[nodiscard]] const fs::path& Folder() const { return root_.Path(); }

    // Lets the closing of Live finish and ticks until the capture shows its result.
    WpdAgentV3Capture Settle() {
        live.finish_live_close = true;
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{3}; WpdAgentStillClock::now() < end;) {
            dispatcher->Tick();
            const auto state = State(*dispatcher);
            if (state.capture.status == WpdAgentV3CaptureStatus::Ended) return state.capture;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error("the capture did not end");
    }

    // One capture of one camera with the completion that `make` gives, from a Live that runs.
    WpdAgentV3Capture CaptureOneWith(std::string alias, std::function<WpdAgentStillCaptureCompletion(const std::string&)> make) {
        script = std::move(make);
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        live.finish_live_close = false;
        Check(!Send(WpdAgentV3Press::CaptureOne, 0, std::move(alias)), "the one-camera capture is taken");
        return Settle();
    }

    FakeLive live;
    std::optional<Session> session;
    std::optional<Dispatcher> dispatcher;
    bool settings_blocked{false};
    bool ready{true};
    bool bodies_ready{true};
    bool focus_running{false};
    int frozen_target{-2};
    std::optional<std::uint64_t> room{1ULL << 40};                  // what the disk says (with_room); empty: it cannot be told
    bool room_throws{false};
    unsigned room_reads{};
    std::optional<WpdAgentStillClock::time_point> frozen_now;       // the clock of the session stands here when it is set (with_room)
    unsigned pair_freezes{}, one_camera_freezes{}, restarts{};
    std::atomic<unsigned> workers{};
    std::function<WpdAgentStillCaptureCompletion(const std::string&)> script;
    std::shared_future<void> hold_worker;
    std::vector<std::string> diagnostics;
    unsigned sequence{100};

private:
    WpdAgentStillCaptureJob Job(const records::RunId& id) {
        WpdAgentStillCaptureJob job;
        job.run = [this, run=id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            ++workers;
            if (hold_worker.valid()) hold_worker.wait();
            return script(run);
        };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return job;
    }
};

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

// The completion of a one-camera capture as the worker gives it: the rows are the capture's own (the sentences of a pair's reasons and the hold
// notice), which the session does not take for the result of one camera.
struct OneCameraEnd {
    int target{0};
    WpdAgentOneCameraEnd end{WpdAgentOneCameraEnd::saved};
    WpdAgentV3CameraSide side{WpdAgentV3CameraSide::Complete};
    bool past_deadline{false};
    bool image{true};
    std::vector<WpdAgentV3Row> rows;
    bool may_restart{true};
    QuietHoldKept quiet_hold{QuietHoldKept::none};   // #466: the target's mark was kept because of what the Agent remembers of that body
    WpdAgentNoOriginal no_original{WpdAgentNoOriginal::none};   // #466: a hold remains and no fact names why
};

std::function<WpdAgentStillCaptureCompletion(const std::string&)> OneCameraCompletionOf(OneCameraEnd end) {
    return [end](const std::string& run) {
        WpdAgentStillCaptureCompletion completion;
        completion.result.run_id = run;
        completion.result.camera_side = end.side;
        completion.result.record.past_deadline = end.past_deadline;
        completion.result.choices = {WpdAgentV3Choice::Retake};
        completion.result.rows = end.rows;
        if (end.image) {
            completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
            completion.result.images = {{WpdAgentV3ImageRole::Original, end.target == 0 ? "CAM-A" : "CAM-B", std::string(64, 'e'), 50}};
        }
        completion.one_camera = WpdAgentOneCameraShot{end.target, end.end};
        completion.one_camera->quiet_hold = end.quiet_hold;
        completion.one_camera->no_original = end.no_original;
        completion.may_restart = end.may_restart;
        return completion;
    };
}

std::vector<WpdAgentV3Row> RowsOf(const std::vector<capture_stage_text::Row>& rows) {
    std::vector<WpdAgentV3Row> out;
    for (const auto& row : rows) out.push_back({std::string(row.kind), row.text});
    return out;
}

std::vector<WpdAgentV3Row> Joined(std::vector<WpdAgentV3Row> first, const std::vector<WpdAgentV3Row>& second) {
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

bool SameRows(const std::vector<WpdAgentV3Row>& a, const std::vector<WpdAgentV3Row>& b) {
    return std::ranges::equal(a, b, {}, [](const WpdAgentV3Row& row) { return row.kind + "|" + row.text; },
        [](const WpdAgentV3Row& row) { return row.kind + "|" + row.text; });
}

// The words of the made-up Live's level rows (FakeStage2): the camera word that a result of one camera says.
constexpr const char* kCameraWord = "カメラ";

void TestOneCameraCapture() {
    namespace stage_text = capture_stage_text;
    using Reason = stage_text::OneCameraResult;
    const auto described = [](Reason reason) { return RowsOf(*stage_text::DescribeOneCameraResult(reason, kCameraWord)); };
    const auto deadline_rows = RowsOf(stage_text::DescribeResult(stage_text::ResultReason::Deadline));
    const auto hold_rows = RowsOf(stage_text::DescribeResult(stage_text::ResultReason::HoldNotice));
    // #466: the capture's own rows are the pair's sentences, which end with the press of ［撮影］. The result of one camera shows them with
    // the press of the button of that camera (AdaptRowsToOneCameraShotDraft), since ［撮影］ cannot be pressed while one camera shows. The
    // rows that are handed in stay as they are; what is expected is in this form.
    const auto one_camera_form = [](std::vector<WpdAgentV3Row> rows) {
        stage_text::AdaptRowsToOneCameraShotDraft(rows);
        return rows;
    };
    const auto hold_rows_one = one_camera_form(hold_rows);
    const std::vector<WpdAgentV3Row> hand_rows{{"handNotice", "手の操作が 1 回、撮影に入りませんでした"}};

    // The operation, the press table and hello of a session that offers the capture and of one that does not: the flag adds an operation and
    // a press, and changes neither hello nor the table of the presses.
    std::vector<std::string> hello_with, hello_without, table_with, table_without;
    const auto hello_of = [](auto& dispatcher) {
        WpdAgentV3Request request;
        request.request_id = "one-camera-hello";
        const auto received = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)), Expect::ForFirstHello(request.request_id));
        Check(received.ok && received.response.success, "hello is answered");
        const auto& payload = std::get<WpdAgentV3HelloPayload>(received.response.payload);
        std::vector<std::string> lines = payload.cameras;
        for (const auto& refusal : payload.press_refusals) lines.push_back(std::string(WpdAgentV3PressCodeName(refusal.code)) + "|" + refusal.text);
        return lines;
    };
    const auto table_of = [](const WpdAgentV3StatePayload& state) {
        std::vector<std::string> table;
        for (const auto& press : state.presses)
            table.push_back(std::string(WpdAgentV3PressName(press.press)) + (press.allowed ? "+" : "-") + press.reason);
        return table;
    };
    {
        OneCameraRig rig;
        Check(rig.session->SupportsOneCameraCapture(), "a session with the freeze of one camera offers the capture");
        hello_with = hello_of(*rig.dispatcher);
        table_with = table_of(State(*rig.dispatcher));
        WpdAgentV3Request ask;
        ask.request_id = "one-camera-ask";
        ask.operation = WpdAgentV3Operation::OneCameraCapture;
        const auto received = ParseWpdAgentV3Response(rig.dispatcher->Handle(BuildWpdAgentV3Request(ask)),
            Expect::ForOneCameraCapture(ask.request_id, kAliases));
        const auto* answer = received.ok && received.response.success ? std::get_if<WpdAgentV3OneCameraCapture>(&received.response.payload) : nullptr;
        Check(answer != nullptr && answer->cameras.size() == 2 && answer->cameras[0].alias == "CAM-A" && answer->cameras[1].alias == "CAM-B" &&
            answer->cameras[0].button == stage_text::DescribeOneCameraButton("CAM-A") &&
            answer->cameras[1].button == stage_text::DescribeOneCameraButton("CAM-B"),
            "the operation lists the two cameras with the sentence of each button");
        Check(answer != nullptr && std::ranges::all_of(answer->cameras, [](const auto& camera) {
            return camera.capture_allowed && camera.capture_reason.empty();
        }), "a session that can take the capture says so for each camera, with no reason");
    }
    {
        OneCameraRig rig(false);
        Check(!rig.session->SupportsOneCameraCapture(), "a session without the freeze of one camera does not offer the capture");
        hello_without = hello_of(*rig.dispatcher);
        table_without = table_of(State(*rig.dispatcher));
        WpdAgentV3Request ask;
        ask.request_id = "one-camera-ask";
        ask.operation = WpdAgentV3Operation::OneCameraCapture;
        Check(RefusalOfWire(*rig.dispatcher, BuildWpdAgentV3Request(ask), ask.request_id) == "UnsupportedOperation",
            "an Agent without the capture refuses the operation as unsupported");
        WpdAgentV3Request press;
        press.request_id = "one-camera-press";
        press.operation = WpdAgentV3Operation::Press;
        press.press = Press::CaptureOne;
        press.press_id = std::string(31, '0') + "1";
        press.camera_alias = "CAM-A";
        Check(RefusalOfWire(*rig.dispatcher, BuildWpdAgentV3Request(press), press.request_id) == "UnknownPress",
            "an Agent without the capture refuses the press as unknown");
    }
    Check(hello_with == hello_without && table_with == table_without, "the flag changes neither hello nor the table of the presses");

    // T9: only the readiness of the composite differs between CaptureOne and CapturePair. In every other situation the two are refused with
    // the same code; a composite that is not drawn refuses CapturePair alone (below).
    {
        OneCameraRig rig(true, false);
        const auto pair = rig.Send(Press::CapturePair);
        const auto one = rig.Send(Press::CaptureOne, 0, "CAM-A");
        Check(pair && one == pair, "with the first hold of a new root up, CaptureOne is refused with the code of CapturePair");
    }
    {
        OneCameraRig rig;
        const auto same = [&](const char* what, std::optional<Code> expected) {
            const auto pair = rig.Send(Press::CapturePair, 0);
            const auto one_a = rig.Send(Press::CaptureOne, 0, "CAM-A");
            const auto one_b = rig.Send(Press::CaptureOne, 0, "CAM-B");
            Check(pair && one_a == pair && one_b == pair && (!expected || pair == expected), what);
        };
        rig.live.camera = WpdAgentCameraState::Stopped;
        rig.live.start_allowed = true;
        same("Live that does not run: the same code (liveNotRunning)", Code::LiveNotRunning);
        rig.live.camera = WpdAgentCameraState::Live;
        rig.live.start_allowed = false;
        {
            const auto pair = rig.Send(Press::CapturePair, 9);
            const auto one = rig.Send(Press::CaptureOne, 9, "CAM-A");
            Check(pair == Code::SeenSerialChanged && one == pair, "a serial that is not the one drawn: the same code (seenSerialChanged)");
        }
        rig.settings_blocked = true;
        same("a settings write hold: the same code", std::nullopt);
        rig.settings_blocked = false;
        rig.bodies_ready = false;
        same("bodies that cannot be frozen: the same code (compositeNotReady)", Code::CompositeNotReady);
        rig.bodies_ready = true;
        Check(rig.pair_freezes == 0 && rig.one_camera_freezes == 0 && rig.live.stop_count == 0, "a refused press freezes nothing and stops nothing");
        // A capture of either kind that runs refuses both with captureRunning.
        rig.script = OneCameraCompletionOf({.target = 0});
        Check(!rig.Send(Press::CaptureOne, 0, "CAM-A"), "the capture of one camera is taken");
        Check(rig.Send(Press::CapturePair, 0) == Code::CaptureRunning && rig.Send(Press::CaptureOne, 0, "CAM-B") == Code::CaptureRunning &&
            rig.Send(Press::CaptureOne, 0, "CAM-A") == Code::CaptureRunning, "while one camera is shot, both presses are captureRunning");
        Check(rig.one_camera_freezes == 1 && rig.pair_freezes == 0 && rig.frozen_target == 0, "CAM-A is the body at index 0");
        (void)rig.Settle();
    }

    // A composite that is not drawn refuses CapturePair and does not refuse CaptureOne, which reaches a one-camera result (the development
    // window's buttons of one camera do not wait for the composite).
    for (const std::string alias : {"CAM-A", "CAM-B"}) {
        OneCameraRig rig;
        rig.ready = false;
        Check(rig.Send(Press::CapturePair, 0) == Code::CompositeNotReady, "a composite that is not drawn refuses CapturePair with compositeNotReady");
        Check(rig.pair_freezes == 0 && rig.one_camera_freezes == 0, "the refused pair press froze nothing");
        const auto ended = rig.CaptureOneWith(alias, OneCameraCompletionOf({.target = alias == "CAM-A" ? 0 : 1}));
        Check(ended.result.has_value() && ended.result->one_camera == alias && ended.result->kind == WpdAgentV3ResultKind::OriginalsOnly &&
            ended.result->images.size() == 1, "with the composite not drawn, " + alias + " is captured and ends in a one-camera result");
        Check(rig.one_camera_freezes == 1 && rig.pair_freezes == 0, "the composite that is not drawn did not stop the freeze of one camera");
    }

    // The answer of the operation and the press agree in every situation that can refuse a capture of one camera: the answer says `allowed`
    // exactly when the press is taken, and says the sentence of the CapturePair row (`capture.allowed` of the state) when both are refused the
    // same way. The serial of the answer is the one now drawn, so the press with another serial (seenSerialChanged) is not a situation of the
    // answer. ※holdRecordUnreadable is not made here: no stage-3 session test can make the record of the holds unreadable (the scene of the
    // recalibration marks does), and it takes the same path as cameraHold in CaptureRefusal.
    {
        struct Situation {
            const char* what;
            bool release_first_hold;
            bool with_focus;
            std::function<void(OneCameraRig&)> arrange;
            std::optional<Code> expected;
            bool pair_refused_alike;
        };
        const std::vector<Situation> situations{
            {"nothing refuses", true, false, [](OneCameraRig&) {}, std::nullopt, false},
            {"the first hold of a new root is up", false, false, [](OneCameraRig&) {}, Code::CameraHold, true},
            {"Live does not run", true, false, [](OneCameraRig& rig) {
                rig.live.camera = WpdAgentCameraState::Stopped;
                rig.live.start_allowed = true;
            }, Code::LiveNotRunning, true},
            {"a settings write hold", true, false, [](OneCameraRig& rig) { rig.settings_blocked = true; }, Code::SettingsWriteHold, true},
            {"the composite is not drawn", true, false, [](OneCameraRig& rig) { rig.ready = false; }, std::nullopt, false},
            {"the bodies cannot be frozen", true, false, [](OneCameraRig& rig) { rig.bodies_ready = false; }, Code::CompositeNotReady, true},
            {"a focus press runs", true, true, [](OneCameraRig& rig) { rig.focus_running = true; }, Code::CompositeNotReady, true},
        };
        for (const auto& item : situations) {
            OneCameraRig rig(true, item.release_first_hold, item.with_focus);
            item.arrange(rig);
            const auto answer = rig.Answer();
            const auto state = State(*rig.dispatcher);
            rig.script = OneCameraCompletionOf({.target = 0});
            const auto one_a = rig.Send(Press::CaptureOne, 0, "CAM-A");
            Check(answer.cameras.size() == 2, std::string(item.what) + ": the answer lists the two cameras");
            Check(one_a == item.expected, std::string(item.what) + ": CAM-A is taken or refused with the expected code");
            if (one_a) {
                // The second press of a refused situation changes nothing: the same code for CAM-B.
                Check(rig.Send(Press::CaptureOne, 0, "CAM-B") == one_a, std::string(item.what) + ": CAM-B is refused with the same code");
            }
            for (const auto& camera : answer.cameras) {
                Check(camera.capture_allowed == !one_a && camera.capture_reason.empty() == !one_a,
                    std::string(item.what) + ": " + camera.alias + " says `allowed` exactly when the press is taken");
                if (item.pair_refused_alike)
                    Check(!state.capture.allowed.allowed && state.capture.allowed.code == one_a && camera.capture_reason == state.capture.allowed.reason,
                        std::string(item.what) + ": " + camera.alias + " says the sentence of the CapturePair row");
            }
            if (std::string_view(item.what) == "a focus press runs")
                Check(answer.cameras.front().capture_reason == kFocusRunningText, "a focus press that runs says the sentence of its row");
            if (!one_a) (void)rig.Settle();
        }
        // While a capture runs both are captureRunning, and the answer says why with the sentence of the state.
        OneCameraRig rig;
        rig.script = OneCameraCompletionOf({.target = 0});
        Check(!rig.Send(Press::CaptureOne, 0, "CAM-A"), "the capture is taken before the capture-running situation");
        const auto answer = rig.Answer();
        const auto state = State(*rig.dispatcher);
        Check(rig.Send(Press::CaptureOne, 0, "CAM-B") == Code::CaptureRunning && state.capture.allowed.code == Code::CaptureRunning &&
            std::ranges::all_of(answer.cameras, [&](const auto& camera) {
                return !camera.capture_allowed && camera.capture_reason == state.capture.allowed.reason && !camera.capture_reason.empty();
            }), "while a capture runs, the answer is refused with the sentence of the state");
        (void)rig.Settle();
        // The serial: a press with another serial is refused, while the answer (which uses the serial now drawn) says the press that uses it
        // is taken.
        OneCameraRig serial_rig;
        const auto serial_answer = serial_rig.Answer();
        Check(serial_rig.Send(Press::CaptureOne, 9, "CAM-A") == Code::SeenSerialChanged &&
            std::ranges::all_of(serial_answer.cameras, [](const auto& camera) { return camera.capture_allowed; }),
            "the serial is not a situation of the answer: it says what the press with the drawn serial would do");
    }

    // The capture that is saved, seen from the press to the end, and the pair capture after it.
    {
        OneCameraRig rig;
        std::promise<void> signal;
        rig.hold_worker = signal.get_future().share();
        rig.script = OneCameraCompletionOf({.target = 1, .rows = Joined({}, hold_rows)});
        Check(!rig.Send(Press::CaptureOne, 0, "CAM-B") && rig.frozen_target == 1 && rig.one_camera_freezes == 1,
            "the capture of CAM-B freezes the body at index 1");
        rig.live.finish_live_close = true;
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{3};
             State(*rig.dispatcher).capture.status != WpdAgentV3CaptureStatus::Capturing && WpdAgentStillClock::now() < end;) {
            rig.dispatcher->Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        const auto running = State(*rig.dispatcher).capture;
        const auto progress = stage_text::DescribeProgress(stage_text::Progress::CapturingOne);
        Check(running.status == WpdAgentV3CaptureStatus::Capturing && !running.rows.empty() && running.rows.front().kind == progress.kind &&
            running.rows.front().text == progress.text, "a capture of one camera says it sends the shutter to one camera");
        signal.set_value();
        const auto ended = rig.Settle();
        Check(ended.result.has_value(), "the capture has a result");
        const auto& result = *ended.result;
        Check(result.one_camera == "CAM-B" && result.kind == WpdAgentV3ResultKind::OriginalsOnly && result.images.size() == 1 &&
            result.images.front().role == WpdAgentV3ImageRole::Original && result.images.front().camera_alias == std::optional<std::string>("CAM-B"),
            "a saved result names its camera and holds that one original");
        Check(result.choices == std::vector<WpdAgentV3Choice>{WpdAgentV3Choice::Retake} && result.warnings.empty() &&
            !result.seam_column && !result.record.gate && !result.record.tolerance &&
            result.record.decision == WpdAgentV3RecordDecision::None && !result.record.over_line,
            "a result of one camera offers the retake alone and has no composite, gate, warning or output");
        Check(SameRows(result.rows, Joined(described(Reason::Saved), hold_rows_one)) &&
            std::ranges::any_of(result.rows, [](const WpdAgentV3Row& row) { return row.kind == stage_text::kNoCompositeRowKind; }),
            "the rows are the sentences of the saved capture with the row that says there is no composite, and the hold notice stays");
        Check(rig.session->CapturePurpose() == WpdAgentCapturePurpose::one_camera && !rig.session->SeamView().present,
            "nothing of the composite or the seam is kept");
        Check(rig.live.start_count == 1 && rig.restarts == 1 && rig.live.camera == WpdAgentCameraState::Live,
            "Live returns after the capture of one camera as after a pair capture");
        Check(State(*rig.dispatcher).capture.allowed.allowed, "the next capture can be pressed");

        // A pair capture after it works as before: two originals, no camera named, the pair's purpose.
        rig.script = PairCompletionOf;
        Check(!rig.Send(Press::CapturePair, 0) && rig.pair_freezes == 1, "the pair capture is taken after a capture of one camera");
        const auto pair = rig.Settle();
        Check(pair.result && !pair.result->one_camera && pair.result->images.size() == 2 && rig.session->CapturePurpose() == WpdAgentCapturePurpose::pair &&
            rig.one_camera_freezes == 1, "the pair capture's result is the pair's");
    }

    // How each end of a capture of one camera is shown.
    struct Case {
        const char* what;
        std::string alias;
        OneCameraEnd end;
        WpdAgentV3ResultKind kind;
        std::size_t images;
        std::vector<WpdAgentV3Row> rows;
        WpdAgentV3CameraSide side;
    };
    const auto stopped_rows = RowsOf(stage_text::DescribeResult(stage_text::ResultReason::StoppedBeforeCapture));
    const auto stopped_rows_one = one_camera_form(stopped_rows);
    // A check of a body that refused, as the capture says it for a pair (a row of the kind refusalLeft), and the notice of a hold behind it.
    const std::vector<WpdAgentV3Row> refusal_row{{"refusalLeft",
        "左のカメラ：本体と通信できませんでした。カメラの USB と電源を確かめてから、もう一度［撮影］を押してください"}};
    const std::vector<WpdAgentV3Row> refusal_row_one{{"refusalLeft",
        "左のカメラ：本体と通信できませんでした。カメラの USB と電源を確かめてから、もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください"}};
    const auto pair_no_photograph = RowsOf(stage_text::DescribeResult(stage_text::ResultReason::NoPhotograph));
    const std::vector<Case> cases{
        {"no photograph after the shutter", "CAM-A",
            {.target = 0, .end = WpdAgentOneCameraEnd::not_captured, .side = WpdAgentV3CameraSide::Failed, .image = false, .rows = pair_no_photograph},
            WpdAgentV3ResultKind::None, 0, described(Reason::NoPhotograph), WpdAgentV3CameraSide::Failed},
        // #466 (H1): the same silent failure again keeps the mark; the sentence of the camera says that and the steps of the hold, and the
        // general notice of the hold is not added by the capture (its rows are the capture's own).
        {"a silent failure that repeated: the mark is kept and the sentence gives the steps", "CAM-A",
            {.target = 0, .end = WpdAgentOneCameraEnd::not_captured, .side = WpdAgentV3CameraSide::Failed, .image = false,
                .rows = pair_no_photograph, .may_restart = false, .quiet_hold = QuietHoldKept::repeated_silent_failure},
            WpdAgentV3ResultKind::None, 0, described(Reason::NoPhotographRepeated), WpdAgentV3CameraSide::Failed},
        // #466: a hold remains and no fact names why: the sentences say what reached the Agent and the steps of the hold, with the button of that
        // camera, and the capture's own notice about unread notices (it would be untrue here) is not kept.
        {"no original and no named fact: the notice about unread notices is replaced", "CAM-A",
            {.target = 0, .end = WpdAgentOneCameraEnd::not_captured, .side = WpdAgentV3CameraSide::Failed, .image = false,
                .rows = Joined(pair_no_photograph, hold_rows), .may_restart = false, .no_original = WpdAgentNoOriginal::silent},
            WpdAgentV3ResultKind::None, 0, described(Reason::NoOriginalUnexplained), WpdAgentV3CameraSide::Failed},
        {"no original and an out-of-focus answer: the same, and the sentence says it", "CAM-B",
            {.target = 1, .end = WpdAgentOneCameraEnd::not_captured, .side = WpdAgentV3CameraSide::Failed, .image = false,
                .rows = Joined(pair_no_photograph, Joined(hold_rows, hand_rows)), .may_restart = false,
                .no_original = WpdAgentNoOriginal::focus_answered},
            WpdAgentV3ResultKind::None, 0, Joined(described(Reason::NoOriginalFocusAnswered), hand_rows), WpdAgentV3CameraSide::Failed},
        {"no shutter was sent: the capture's own rows stay", "CAM-B",
            {.target = 1, .end = WpdAgentOneCameraEnd::not_captured, .side = WpdAgentV3CameraSide::NotSent, .image = false, .rows = stopped_rows,
                .may_restart = false},
            WpdAgentV3ResultKind::None, 0, stopped_rows_one, WpdAgentV3CameraSide::NotSent},
        // #466: the rows of a stop at the checks (the sentence of the stop, the row of a refused body, the notice of a hold) all name the
        // button of the camera. The expected row of the refused body is written out, not made by the function under test.
        {"no shutter was sent: a refused check and the notice of a hold name the button of one camera", "CAM-A",
            {.target = 0, .end = WpdAgentOneCameraEnd::not_captured, .side = WpdAgentV3CameraSide::NotSent, .image = false,
                .rows = Joined(Joined(stopped_rows, refusal_row), hold_rows), .may_restart = false},
            WpdAgentV3ResultKind::None, 0, Joined(Joined(stopped_rows_one, refusal_row_one), hold_rows_one), WpdAgentV3CameraSide::NotSent},
        {"uncertain: no image, the hold notice and the hand row stay", "CAM-A",
            {.target = 0, .end = WpdAgentOneCameraEnd::uncertain, .side = WpdAgentV3CameraSide::Uncertain, .image = false,
                .rows = Joined(pair_no_photograph, Joined(hold_rows, hand_rows)), .may_restart = false},
            WpdAgentV3ResultKind::None, 0, Joined(described(Reason::CaptureUncertain), Joined(hold_rows_one, hand_rows)), WpdAgentV3CameraSide::Uncertain},
        // M3: the deadline passed after the shutter, an original is in the folder but the end does not count it as taken: no image, and the
        // result says it could not be confirmed (not that no photograph was made), with the deadline sentence and the hold notice.
        {"M3: the deadline passed and an original is in the folder", "CAM-A",
            {.target = 0, .end = WpdAgentOneCameraEnd::not_captured, .side = WpdAgentV3CameraSide::Deadline, .past_deadline = true, .image = true,
                .rows = Joined(deadline_rows, hold_rows), .may_restart = false},
            WpdAgentV3ResultKind::None, 0, Joined(Joined(described(Reason::CaptureUncertain), deadline_rows), hold_rows_one),
            WpdAgentV3CameraSide::Deadline},
        // M4: the deadline passed and the shutter's outcome is uncertain: the same, and the sentence of the uncertain capture is not lost.
        {"M4: the deadline passed and the outcome is uncertain", "CAM-B",
            {.target = 1, .end = WpdAgentOneCameraEnd::uncertain, .side = WpdAgentV3CameraSide::Deadline, .past_deadline = true, .image = false,
                .rows = Joined(deadline_rows, hold_rows), .may_restart = false},
            WpdAgentV3ResultKind::None, 0, Joined(Joined(described(Reason::CaptureUncertain), deadline_rows), hold_rows_one),
            WpdAgentV3CameraSide::Deadline},
        {"a body other than the one asked for was reported: nothing is claimed", "CAM-A",
            {.target = 1, .end = WpdAgentOneCameraEnd::saved, .side = WpdAgentV3CameraSide::NotSent, .image = true, .rows = stopped_rows,
                .may_restart = false},
            WpdAgentV3ResultKind::None, 0, stopped_rows_one, WpdAgentV3CameraSide::NotSent},
    };
    for (const auto& item : cases) {
        OneCameraRig rig;
        const auto ended = rig.CaptureOneWith(item.alias, OneCameraCompletionOf(item.end));
        Check(ended.result.has_value(), item.what);
        const auto& result = *ended.result;
        Check(result.one_camera == item.alias && result.kind == item.kind && result.images.size() == item.images &&
            result.camera_side == item.side && result.record.past_deadline == item.end.past_deadline &&
            result.choices == std::vector<WpdAgentV3Choice>{WpdAgentV3Choice::Retake} && result.warnings.empty(), item.what);
        Check(SameRows(result.rows, item.rows), item.what);
        // ［撮影］ cannot be pressed while one camera shows, so no row of a result of one camera tells a person to press it.
        Check(std::ranges::none_of(result.rows, [](const WpdAgentV3Row& row) {
            return row.text.find(stage_text::kPressCaptureDraft) != std::string::npos || row.text.find("［撮影］") != std::string::npos;
        }), std::string(item.what) + ": a row of a result of one camera names the capture button");
        Check(std::ranges::none_of(result.rows, [](const WpdAgentV3Row& row) { return row.kind == stage_text::kNoCompositeRowKind; }) ||
            result.kind == WpdAgentV3ResultKind::OriginalsOnly, "only a saved result says there is no composite");
    }
}

template<class AnyDispatcher>
WpdAgentV3Response SendRecalibrationPress(AnyDispatcher& dispatcher, WpdAgentV3RecalibrationAction action, std::uint32_t flow_serial,
    unsigned sequence) {
    const auto request = RecalibrationPressRequest(action, flow_serial, sequence);
    const auto received = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
    Check(received.ok, "dispatcher returned a valid Recalibration press answer");
    return received.response;
}

WpdAgentV3Request CalibrationRequest() {
    WpdAgentV3Request request;
    request.request_id = "test-calibration";
    request.operation = WpdAgentV3Operation::Calibration;
    return request;
}

// What a refused or unknown calibration request must leave as it was: the fixed table of presses (press, allowed, reason), the capture
// (status, allowed, its rows, a result or none), the cameras and the holds. `where` names the step that changed something.
void CheckSameStateWithoutCalibration(const WpdAgentV3StatePayload& before, const WpdAgentV3StatePayload& after, const char* where) {
    const auto fail = [where](const char* what) { throw std::runtime_error(std::string(where) + ": " + what); };
    if (before.presses.size() != after.presses.size()) fail("the table of presses changed its length");
    for (std::size_t i = 0; i < before.presses.size(); ++i) {
        if (before.presses[i].press != after.presses[i].press || before.presses[i].allowed != after.presses[i].allowed ||
            before.presses[i].reason != after.presses[i].reason)
            fail("a row of the table of presses changed");
    }
    if (before.capture.status != after.capture.status) fail("the capture status changed");
    if (before.capture.allowed.allowed != after.capture.allowed.allowed || before.capture.allowed.code != after.capture.allowed.code ||
        before.capture.allowed.reason != after.capture.allowed.reason)
        fail("capture.allowed changed");
    if (!std::ranges::equal(before.capture.rows, after.capture.rows, {}, &WpdAgentV3Row::text, &WpdAgentV3Row::text))
        fail("the capture rows changed");
    if (before.capture.result.has_value() != after.capture.result.has_value()) fail("a capture result came or went");
    if (before.cameras.size() != after.cameras.size()) fail("the cameras changed");
    for (std::size_t i = 0; i < before.cameras.size(); ++i)
        if (before.cameras[i].state != after.cameras[i].state) fail("a camera's state changed");
    if (before.holds.size() != after.holds.size() || before.holds_readable != after.holds_readable) fail("the holds changed");
}

// ---- #469: the room on the disk before a capture ----

// The numbers and what they mean: one pair must fit (256 MiB), each pair leaves about 64 MiB, and the warning is said below 100 pairs.
static_assert(kCaptureRoomOnePairBytes == 268435456ULL && kCaptureRoomKeptPerPairBytes == 67108864ULL && kCaptureRoomWarnPairs == 100ULL);
constexpr std::uint64_t RoomForPairs(std::uint64_t pairs) { return kCaptureRoomOnePairBytes + pairs * kCaptureRoomKeptPerPairBytes; }
constexpr bool RoomIs(std::optional<std::uint64_t> bytes, CaptureRoom room, std::uint32_t pairs_left) {
    const auto seen = JudgeCaptureRoom(bytes);
    return seen.room == room && seen.pairs_left == pairs_left;
}
static_assert(RoomIs(std::nullopt, CaptureRoom::unknown, 0));
static_assert(RoomIs(0ULL, CaptureRoom::full, 0) && RoomIs(kCaptureRoomOnePairBytes - 1, CaptureRoom::full, 0));
static_assert(RoomIs(kCaptureRoomOnePairBytes, CaptureRoom::low, 1) && RoomIs(RoomForPairs(1), CaptureRoom::low, 1));
static_assert(RoomIs(RoomForPairs(2) - 1, CaptureRoom::low, 1) && RoomIs(RoomForPairs(2), CaptureRoom::low, 2));
static_assert(RoomIs(RoomForPairs(100) - 1, CaptureRoom::low, 99) && RoomIs(RoomForPairs(100), CaptureRoom::enough, 0));
static_assert(RoomIs((std::numeric_limits<std::uint64_t>::max)(), CaptureRoom::enough, 0));

constexpr std::string_view kRoomKind = capture_stage_text::kCaptureRoomLowRowKind;

// Everything under a folder: the names, and of the files the sizes and the times of the last write.
std::vector<std::string> EverythingUnder(const fs::path& folder) {
    std::vector<std::string> found;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        auto line = entry.path().lexically_relative(folder).generic_string();
        if (!entry.is_directory())
            line += "|" + std::to_string(entry.file_size()) + "|" + std::to_string(entry.last_write_time().time_since_epoch().count());
        found.push_back(std::move(line));
    }
    std::ranges::sort(found);
    return found;
}

bool EndsWithRoomRow(const std::vector<WpdAgentV3Row>& rows, std::uint32_t pairs_left) {
    return RowsOfKind(rows, kRoomKind) == 1U && rows.back().kind == kRoomKind &&
        rows.back().text == capture_stage_text::DescribeCaptureRoomLow(pairs_left).text;
}

// The lines about the room among the lines from `from` on; each has the shape and the head that the diagnostic file keeps.
std::vector<std::string> RoomLines(const std::vector<std::string>& lines, std::size_t from = 0) {
    std::vector<std::string> found;
    for (std::size_t i = from; i < lines.size(); ++i) {
        if (lines[i].find("stage=room") == std::string::npos && lines[i].find("pc_storage_full") == std::string::npos) continue;
        Check(records::IsDiagnosticLine(lines[i]) && records::IsKeptDiagnosticLine(lines[i]), "a line about the room is one that the diagnostic file keeps");
        found.push_back(lines[i]);
    }
    return found;
}

// The one case that stops a press: the disk is known to have no room for one pair. The press is refused before anything changes, its sentence
// is said in every place that says why a capture is not allowed, and the next press goes on as soon as there is room again.
void TestFullDiskRefusesBeforeAnythingChanges() {
    // One sentence for the pair and for each camera: it is shown whether or not a press was just refused, so it names no press.
    const std::string pair_sentence{capture_stage_text::kStorageFullReasonText};
    const std::string one_sentence = pair_sentence;
    const std::string refused_line = "capture_pair stage=request outcome=refused reason=pc_storage_full";
    OneCameraRig rig(true, true, false, true);
    rig.script = PairCompletionOf;
    Check(!rig.Send(Press::CapturePair), "with room the first capture is taken");
    const auto first = rig.Settle();
    Check(first.result && RowsOfKind(first.result->rows, kRoomKind) == 0U && RowsOfKind(first.rows, kRoomKind) == 0U &&
        RoomLines(rig.diagnostics).empty(), "with enough room nothing is said about it");
    Check(rig.live.camera == WpdAgentCameraState::Live && rig.restarts == 1, "Live runs again after the first capture");

    rig.room = kCaptureRoomOnePairBytes - 1;
    const auto files = EverythingUnder(rig.Folder());
    const auto counts = [&rig] {
        return std::array<unsigned, 7>{rig.pair_freezes, rig.one_camera_freezes, rig.restarts, rig.workers.load(), rig.live.stop_count,
            rig.live.start_count, static_cast<unsigned>(rig.live.camera)};
    };
    const auto before = counts();
    const auto lines_before = rig.diagnostics.size();
    Check(rig.Send(Press::CapturePair) == Code::CompositeNotReady, "a pair with no room is refused with the code of the table");
    Check(rig.Send(Press::CaptureOne, 0, "CAM-A") == Code::CompositeNotReady && rig.Send(Press::CaptureOne, 0, "CAM-B") == Code::CompositeNotReady,
        "so is a capture of either camera");
    for (int tick = 0; tick < 5; ++tick) rig.dispatcher->Tick();
    Check(counts() == before, "nothing is frozen, no worker runs and Live is neither stopped nor started");
    Check(EverythingUnder(rig.Folder()) == files, "no hold, no run and no file is written or changed");
    Check(rig.diagnostics.size() == lines_before + 3 && RoomLines(rig.diagnostics, lines_before) == std::vector<std::string>(3, refused_line),
        "each refused press is said once in the log, and nothing else is");
    const auto state = State(*rig.dispatcher);
    Check(state.capture.status == WpdAgentV3CaptureStatus::Ended && state.capture.result && state.capture.result->run_id == first.result->run_id &&
        SameRows(state.capture.result->rows, first.result->rows), "the result before the refused press stays as it was");
    Check(!state.capture.allowed.allowed && state.capture.allowed.reason == pair_sentence, "the state says why no capture can be made");
    const auto row_of = [](const WpdAgentV3StatePayload& payload, Press press) {
        const auto row = std::ranges::find(payload.presses, press, &WpdAgentV3PressStatus::press);
        Check(row != payload.presses.end(), "the table of the presses has the press");
        return *row;
    };
    Check(!row_of(state, Press::CapturePair).allowed && row_of(state, Press::CapturePair).reason == pair_sentence,
        "the row of the press says the same sentence");
    Check(row_of(state, Press::StopLive).allowed, "a press that needs no room is not held back");
    const auto answer = rig.Answer();
    Check(answer.cameras.size() == 2 && std::ranges::all_of(answer.cameras, [&](const auto& camera) {
        return !camera.capture_allowed && camera.capture_reason == one_sentence;
    }), "the button of each camera says the same sentence");
    Check(RowsOfKind(state.capture.rows, kRoomKind) == 0U, "the sentence is not said a second time as a row");

    rig.room = RoomForPairs(500);
    Check(!rig.Send(Press::CapturePair) && rig.pair_freezes == before[0] + 1, "with room again the next press is taken at once");
    (void)rig.Settle();
}

// Every other reason that holds a capture back is said before the room on the disk, by the press and by the state.
void TestFullDiskIsTheLastReason() {
    const std::string pair_sentence{capture_stage_text::kStorageFullReasonText};
    OneCameraRig rig(true, true, false, true);
    // Later than the number that the states of the rig's start kept.
    rig.frozen_now = WpdAgentStillClock::now() + std::chrono::seconds{10};
    rig.room = 0ULL;
    rig.settings_blocked = true;
    const auto reads = rig.room_reads;
    const auto refusal = rig.Send(Press::CapturePair);
    Check(refusal && refusal != Code::CompositeNotReady && rig.room_reads == reads && RoomLines(rig.diagnostics).empty(),
        "a press that another reason refuses keeps its code, and the disk is not asked");
    const auto blocked = State(*rig.dispatcher);
    Check(!blocked.capture.allowed.allowed && blocked.capture.allowed.reason != pair_sentence, "the state says the other reason");
    Check(EndsWithRoomRow(blocked.capture.rows, 0), "and the full disk as the last row, since nothing else says it");
    rig.settings_blocked = false;
    const auto full = State(*rig.dispatcher);
    Check(full.capture.allowed.reason == pair_sentence && RowsOfKind(full.capture.rows, kRoomKind) == 0U,
        "with no other reason the reason says it, and no row repeats it");
    rig.live.camera = WpdAgentCameraState::Stopped;
    rig.live.start_allowed = true;
    Check(rig.Send(Press::CapturePair) == Code::LiveNotRunning && EndsWithRoomRow(State(*rig.dispatcher).capture.rows, 0),
        "with Live stopped the press asks for Live first");
}

// Little room is a warning beside a capture that goes on: a row in the state while no result is shown, one line for the press and the last row
// of the result with the number of that moment. It never takes the place of another row.
void TestLittleRoomWarnsAndGoesOn() {
    {
        OneCameraRig rig(true, true, false, true);
        rig.script = PairCompletionOf;
        rig.frozen_now = WpdAgentStillClock::now() + std::chrono::seconds{10};
        rig.room = RoomForPairs(5);
        const auto before = State(*rig.dispatcher);
        Check(before.capture.allowed.allowed && before.capture.allowed.reason.empty() && EndsWithRoomRow(before.capture.rows, 5),
            "the state warns of the room and allows the capture");
        rig.frozen_now.reset();
        const auto lines_before = rig.diagnostics.size();
        Check(!rig.Send(Press::CapturePair) && rig.pair_freezes == 1, "the capture is taken");
        Check(RoomLines(rig.diagnostics, lines_before) == std::vector<std::string>{"capture_pair stage=room outcome=low"},
            "the press says the warning once in the log, without the number of pairs");
        Check(RowsOfKind(State(*rig.dispatcher).capture.rows, kRoomKind) == 0U, "a capture that runs shows its own rows only");
        rig.room = RoomForPairs(3);
        const auto ended = rig.Settle();
        Check(ended.result && ended.result->camera_side == WpdAgentV3CameraSide::Complete && EndsWithRoomRow(ended.result->rows, 3) &&
            ended.result->rows.front().kind == "result", "the result has the warning as its last row, with the number of now");
        Check(RowsOfKind(ended.rows, kRoomKind) == 0U && RowsOfKind(State(*rig.dispatcher).capture.rows, kRoomKind) == 0U,
            "beside a shown result the state does not repeat it");
        Check(rig.restarts == 1, "Live starts again as after any saved capture");
        // The capture that takes the last room: it is saved, and its result says that the next one cannot be made.
        Check(!rig.Send(Press::CapturePair), "a second capture is taken with little room");
        rig.room = 1ULL;
        const auto last = rig.Settle();
        Check(last.result && last.result->images.size() == 2 && EndsWithRoomRow(last.result->rows, 0), "the saved result says that no room is left");
        // One camera.
        rig.room = RoomForPairs(7);
        const auto one = rig.CaptureOneWith("CAM-A", OneCameraCompletionOf(OneCameraEnd{}));
        Check(one.result && one.result->images.size() == 1 && EndsWithRoomRow(one.result->rows, 7), "the result of one camera has the warning as well");
    }
    // A list with one place left takes the warning; a full one keeps every row and gets none.
    for (const std::size_t count : {kWpdAgentV3MaxRows - 1, kWpdAgentV3MaxRows}) {
        std::vector<WpdAgentV3Row> rows{{"result", "原画像を保存しました"}};
        while (rows.size() < count) rows.push_back({"reason", "補足の行です（" + std::to_string(rows.size()) + "）"});
        OneCameraRig rig(true, true, false, true);
        rig.script = [&rows](const std::string& run) { return SavedPairCompletion(run, rows); };
        rig.room = RoomForPairs(9);
        Check(!rig.Send(Press::CapturePair), "the capture of a long list of rows is taken");
        const auto ended = rig.Settle();
        auto expected = rows;
        if (count < kWpdAgentV3MaxRows) {
            const auto row = capture_stage_text::DescribeCaptureRoomLow(9);
            expected.push_back({std::string(row.kind), row.text});
        }
        Check(ended.result && SameRows(ended.result->rows, expected), "the warning is added only where there is a place, and no row is dropped for it");
    }
    Check(!wpd_agent_v3_session_detail::IsCarriedCaptureRowKind(kRoomKind), "a version remade from the saved photos does not repeat the room of then");
}

// A number that cannot be told stops nothing and is said to nobody but the log; a session with no such boundary asks nothing.
void TestUnknownRoomStopsNothing() {
    for (const bool throws : {false, true}) {
        OneCameraRig rig(true, true, false, true);
        rig.script = PairCompletionOf;
        rig.room.reset();
        rig.room_throws = throws;
        rig.frozen_now = WpdAgentStillClock::now() + std::chrono::seconds{10};
        const auto reads = rig.room_reads;
        const auto state = State(*rig.dispatcher);
        Check(rig.room_reads != reads, "the state asked the disk");
        rig.frozen_now.reset();
        Check(state.capture.allowed.allowed && RowsOfKind(state.capture.rows, kRoomKind) == 0U, "an unknown room is no reason and no row");
        Check(!rig.Send(Press::CapturePair) && rig.pair_freezes == 1, "the capture goes on");
        Check(RoomLines(rig.diagnostics) == std::vector<std::string>{"capture_pair stage=room outcome=unknown"}, "the press says it once in the log");
        const auto ended = rig.Settle();
        Check(ended.result && RowsOfKind(ended.result->rows, kRoomKind) == 0U, "the result says nothing of it");
    }
    OneCameraRig without;
    without.script = PairCompletionOf;
    Check(!without.Send(Press::CapturePair), "a session with no such boundary takes the capture");
    (void)without.Settle();
    Check(without.room_reads == 0 && RoomLines(without.diagnostics).empty(), "and nothing is asked or said");
}

// The state is asked for many times in a second: the disk is asked at most once in that time for it. A press always asks it anew.
void TestRoomIsReadOnceASecondForTheState() {
    OneCameraRig rig(true, true, false, true);
    const auto start = WpdAgentStillClock::now() + std::chrono::seconds{10};
    rig.frozen_now = start;
    const auto base = rig.room_reads;
    for (int i = 0; i < 5; ++i) Check(State(*rig.dispatcher).capture.allowed.allowed, "the capture is allowed");
    (void)rig.Answer();
    Check(rig.room_reads == base + 1, "states within a second ask the disk once");
    rig.room = 0ULL;
    rig.frozen_now = start + std::chrono::milliseconds{999};
    Check(State(*rig.dispatcher).capture.allowed.allowed && rig.room_reads == base + 1, "the number is kept for up to a second");
    Check(rig.Send(Press::CapturePair) == Code::CompositeNotReady && rig.room_reads == base + 2, "a press reads the disk itself");
    Check(!State(*rig.dispatcher).capture.allowed.allowed && rig.room_reads == base + 2, "the state after it says what the press read");
    rig.room = RoomForPairs(500);
    rig.frozen_now = start + std::chrono::milliseconds{999 + 1000};
    Check(State(*rig.dispatcher).capture.allowed.allowed && rig.room_reads == base + 3, "after a second the state reads it again");
}

// The standard Agent (the one of the hardware test): its boundary of the recalibration is empty. The operation `calibration` is refused as
// unsupported and the press Recalibration as unknown, whatever its action, before the session is asked; the state, the table of presses and
// the capture path are the same before and after, and the presses of the rest of the program are taken as they were.
void TestRecalibrationOff() {
    const Sandbox sandbox;
    FakeLive live;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    Check(!boundaries.recalibration.supported() && !boundaries.freeze_calibration_capture,
        "the boundaries of a standard Agent have no recalibration and no calibration shot");
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Check(!session.SupportsCalibration(), "the standard session has no calibration");
    unsigned sequence = 1;
    const auto before = State(dispatcher);
    Check(std::ranges::none_of(before.presses, [](const WpdAgentV3PressStatus& status) { return status.press == Press::Recalibration; }),
        "the state of a standard Agent does not list Recalibration");
    // The capture path before: the answer of a pair capture (refused here: the standard boundaries of this test freeze nothing).
    const auto capture_before = SendPress(dispatcher, Press::CapturePair, before.placement.serial, sequence++);
    const auto* refused_before = std::get_if<WpdAgentV3RefusalPayload>(&capture_before.payload);
    Check(!capture_before.success && refused_before && refused_before->code, "the pair capture of this boundary is refused with a code");
    CheckSameStateWithoutCalibration(before, State(dispatcher), "a refused pair capture");

    const auto query = CalibrationRequest();
    Check(RefusalOfWire(dispatcher, BuildWpdAgentV3Request(query), query.request_id) == "UnsupportedOperation",
        "an Agent without the recalibration refuses the operation calibration as unsupported");
    CheckSameStateWithoutCalibration(before, State(dispatcher), "the operation calibration");
    for (const auto action : {WpdAgentV3RecalibrationAction::Open, WpdAgentV3RecalibrationAction::ShootMat,
             WpdAgentV3RecalibrationAction::ShootDrawing, WpdAgentV3RecalibrationAction::Abort, WpdAgentV3RecalibrationAction::Use,
             WpdAgentV3RecalibrationAction::UseUnchecked, WpdAgentV3RecalibrationAction::Retake, WpdAgentV3RecalibrationAction::Quit,
             WpdAgentV3RecalibrationAction::Leave}) {
        auto press = RecalibrationPressRequest(action, 1, sequence++);
        if (WpdAgentV3RecalibrationActionNamesOutcome(action)) press.seen_outcome_id = 1;
        Check(RefusalOfWire(dispatcher, BuildWpdAgentV3Request(press), press.request_id) == "UnknownPress",
            "an Agent without the recalibration refuses every action of the press Recalibration as unknown");
        CheckSameStateWithoutCalibration(before, State(dispatcher), "a press Recalibration");
    }

    // The capture path after: the same answer, and Live was neither stopped nor started by any of it.
    const auto capture_after = SendPress(dispatcher, Press::CapturePair, before.placement.serial, sequence++);
    const auto* refused_after = std::get_if<WpdAgentV3RefusalPayload>(&capture_after.payload);
    Check(!capture_after.success && refused_after && refused_after->code == refused_before->code,
        "the pair capture is answered after the calibration requests as before them");
    Check(live.stop_count == 0 && live.start_count == 0, "no calibration request stopped or started Live");
    const auto state = State(dispatcher);
    CheckSameStateWithoutCalibration(before, state, "after every calibration request");
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, state.holds.front().hold_serial, sequence++).success,
        "the presses of the rest of the program are taken as before");
}

// A boundary of the recalibration of the test's own: what the session gives it and asks of it. While its flow is open it answers as the
// flow's guide does (R0 3.3): only a press that holds the cameras is refused. The desk's own table is tested with the desk
// (agent_recalibration_rows_tests.cpp).
struct RecalibrationProbe {
    bool open{};
    unsigned states{};
    std::vector<WpdAgentV3RecalibrationAction> actions;
    std::vector<WpdAgentRecalibrationPressKind> kinds;
    std::optional<WpdAgentV3PressCode> shot_refusal;
    std::string shot_sentence;
    std::optional<WpdAgentCalibrationShot> ended;
    std::vector<WpdAgentV3Row> ended_rows;

    WpdAgentRecalibrationBoundary Boundary() {
        WpdAgentRecalibrationBoundary boundary;
        boundary.state = [this](const WpdAgentRecalibrationSessionFacts& facts) {
            Check(facts.stage3.registration_sha256 == kRegistration, "the calibration is told the registration of the session");
            ++states;
            WpdAgentV3Calibration calibration;
            calibration.phase = open ? WpdAgentV3CalibrationPhase::Guide : WpdAgentV3CalibrationPhase::Idle;
            calibration.flow_serial = open ? 8U : 7U;
            calibration.entry_rows = {{"text", "entry"}};
            if (open) {
                calibration.rows = {{"text", "guide"}};
                calibration.choices = {{WpdAgentV3RecalibrationAction::ShootMat, "mat", true, "", false},
                    {WpdAgentV3RecalibrationAction::Leave, "leave", true, "", false}};
            } else {
                calibration.choices = {{WpdAgentV3RecalibrationAction::Open, "open", true, "", false}};
            }
            return calibration;
        };
        boundary.press = [this](const WpdAgentV3Request& request, const WpdAgentRecalibrationSessionFacts& facts,
                             const WpdAgentRecalibrationBeginShot& begin_shot) {
            Check(facts.stage3.registration_sha256 == kRegistration, "the press is judged with the registration of the session");
            actions.push_back(request.recalibration_action);
            WpdAgentRecalibrationPressEnd end;
            if (request.recalibration_action == WpdAgentV3RecalibrationAction::Open) {
                open = true;
            } else if (request.recalibration_action == WpdAgentV3RecalibrationAction::ShootMat) {
                const auto begun = begin_shot(WpdAgentCapturePurpose::calibration_mat);
                shot_refusal = begun.refusal;
                shot_sentence = begun.sentence;
                end.refusal = shot_refusal;
            } else {
                end.refusal = WpdAgentV3PressCode::SeenSerialChanged;
            }
            return end;
        };
        boundary.shot_ended = [this](WpdAgentCalibrationShot shot, std::vector<WpdAgentV3Row> rows, const WpdAgentRecalibrationSessionFacts&) {
            ended = std::move(shot);
            ended_rows = std::move(rows);
            open = false;   // as the flow: a failed shot of the mat ends in idle
            return false;
        };
        boundary.advancing = [] { return false; };
        boundary.advance = [](const WpdAgentRecalibrationSessionFacts&) { return WpdAgentRecalibrationAdvance{}; };
        boundary.other_press = [this](WpdAgentRecalibrationPressKind kind) -> std::optional<WpdAgentRecalibrationRefusal> {
            kinds.push_back(kind);
            if (!open || kind != WpdAgentRecalibrationPressKind::holds_cameras) return std::nullopt;
            return WpdAgentRecalibrationRefusal{WpdAgentV3PressCode::CaptureRunning, "calibrating"};
        };
        boundary.holds_live = [] { return false; };
        boundary.composing = [] { return false; };
        boundary.mark_pair_job = [](WpdAgentStillCaptureJob job, std::string_view) { return job; };
        boundary.stop = [] {};
        boundary.wait = [] {};
        return boundary;
    }
};

// A session with the recalibration (the dedicated build): the operation and the press reach the boundary; the presses of the rest of the
// program are asked in their three kinds while the flow is open; a calibration shot is begun through the capture path, and a shot that fails
// goes to the calibration with the reasons of its result (not the settings warning), never to the result of a capture.
void TestRecalibrationSession() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    RecalibrationProbe probe;
    bool frozen{}, finished{}, prepared{};
    std::vector<WpdAgentV3Row> failure;
    for (auto& row : capture_stage_text::DescribeResult(capture_stage_text::ResultReason::NoPhotograph))
        failure.push_back({std::string(row.kind), std::move(row.text)});
    Check(!failure.empty(), "the failed result has rows that say why");
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.capture_ready = [](FakeStage2&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.freeze_capture = [](FakeStage2&, const records::RunId&, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) { return std::optional<WpdAgentStillCaptureJob>{}; };
    boundaries.prepare_recording_destination = [&](std::string_view, std::stop_token, WpdAgentStillClock::time_point) {
        prepared = true;
        return RecordingDestinationPreparationPairResult{
            RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory},
            RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory}};
    };
    boundaries.freeze_calibration_capture = [&](FakeStage2&, const records::RunId& id, const std::vector<std::string>& aliases,
        std::string_view digest, WpdAgentStillClock::time_point deadline, std::uint32_t, WpdAgentCapturePurpose purpose) {
        Check(!frozen && aliases == kAliases && digest == kRegistration && deadline > WpdAgentStillClock::now() &&
            purpose == WpdAgentCapturePurpose::calibration_mat, "the shot of the mat freezes through the calibration's entrance of the capture path");
        frozen = true;
        WpdAgentStillCaptureJob job;
        job.run = [&failure, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            WpdAgentStillCaptureCompletion completion;
            completion.result.run_id = run;
            completion.result.kind = WpdAgentV3ResultKind::None;
            completion.result.camera_side = WpdAgentV3CameraSide::Failed;
            completion.result.choices = {WpdAgentV3Choice::Retake};
            completion.result.rows = failure;
            completion.result.rows.push_back({"settingsWarning", "settings"});
            // No word of the calibration: a shot that ends without saying how is a failed shot.
            return completion;
        };
        job.finish = [&](const WpdAgentStillCaptureCompletion&) { finished = true; };
        return std::optional{std::move(job)};
    };
    boundaries.recalibration = probe.Boundary();
    std::uint64_t room = 0;
    std::vector<std::string> room_lines;
    boundaries.capture_room = [&room] { return std::optional{room}; };
    boundaries.capture_log = [&room_lines](std::string_view line) { room_lines.emplace_back(line); };
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Check(session.SupportsCalibration(), "a session with the boundary of the recalibration has the calibration");
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, State(dispatcher).holds.front().hold_serial, 1).success,
        "the synthetic root is acknowledged before the calibration");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;

    const auto query = CalibrationRequest();
    const auto answered = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(query)), Expect::ForCalibration(query.request_id));
    const auto* idle = answered.ok ? std::get_if<WpdAgentV3Calibration>(&answered.response.payload) : nullptr;
    Check(answered.ok && answered.response.success && idle != nullptr && idle->phase == WpdAgentV3CalibrationPhase::Idle &&
        idle->flow_serial == 7U && probe.states == 1U, "the operation calibration answers with the boundary's state, once");
    Check(SendRecalibrationPress(dispatcher, WpdAgentV3RecalibrationAction::Open, 0, 2).success && probe.open &&
        probe.actions == std::vector{WpdAgentV3RecalibrationAction::Open}, "the press Recalibration reaches the boundary");

    // The three kinds while the flow is open. A press that holds the cameras is refused with the calibration's code and nothing of it begins.
    Refused(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, 3), Code::CaptureRunning);
    Check(!prepared && !probe.kinds.empty() && probe.kinds.back() == WpdAgentRecalibrationPressKind::holds_cameras,
        "a press that holds the cameras is asked in its kind and refused while the calibration is open");
    // A press of its own rules: the calibration does not refuse it (the press itself may, for its own reasons).
    const auto other = SendPress(dispatcher, Press::ReturnToAutomatic, 0, 4);
    Check(probe.kinds.back() == WpdAgentRecalibrationPressKind::other && other.result_code != "CaptureRunning",
        "a press of the other kind is asked in its kind and left to its own rules");
    // Stopping Live is never the calibration's to refuse.
    Check(SendPress(dispatcher, Press::StopLive, 0, 5).success && live.stop_count == 1 &&
        probe.kinds.back() == WpdAgentRecalibrationPressKind::stop_live, "stopping Live is asked in its own kind and taken");
    live.camera = WpdAgentCameraState::Live;   // Live runs again (by hand in this test)

    // #469: with no room for a pair on the disk the shot is refused before anything begins, and the calibration is given the sentence, since
    // the code is the one of a composite that is not ready. With little room the shot goes on, and nothing of it is said in its rows (below).
    const auto lines_before = room_lines.size();
    Refused(SendRecalibrationPress(dispatcher, WpdAgentV3RecalibrationAction::ShootMat, 8, 60), Code::CompositeNotReady);
    Check(!frozen && live.stop_count == 1 && live.camera == WpdAgentCameraState::Live && probe.open &&
        probe.shot_sentence == capture_stage_text::DescribeStorageFullCalibrationShot(),
        "a shot of the calibration that the disk has no room for begins nothing and brings its sentence");
    Check(room_lines.size() == lines_before + 1 && room_lines.back() == "capture_pair stage=request outcome=refused reason=pc_storage_full",
        "the log says once why the shot was refused");
    room = kCaptureRoomOnePairBytes + 2 * kCaptureRoomKeptPerPairBytes;

    // The shot of the mat: begun through the capture path, which stops Live first.
    Check(SendRecalibrationPress(dispatcher, WpdAgentV3RecalibrationAction::ShootMat, 8, 6).success && frozen && !probe.shot_refusal &&
        live.stop_count == 2, "the shot of the mat is begun through the capture path");
    Check(std::count(room_lines.begin() + static_cast<std::ptrdiff_t>(lines_before) + 1, room_lines.end(),
            std::string("capture_pair stage=room outcome=low")) == 1,
        "the log says once that the shot went on with little room");
    live.finish_live_close = true;
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; !probe.ended && WpdAgentStillClock::now() < end;) {
        dispatcher.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    Check(finished && probe.ended && probe.ended->purpose == WpdAgentCapturePurpose::calibration_mat &&
        probe.ended->end == WpdAgentCalibrationShotEnd::failed, "a shot that ended without saying how reaches the calibration as failed");
    Check(probe.ended_rows.size() == failure.size() &&
        std::ranges::equal(probe.ended_rows, failure, {}, &WpdAgentV3Row::text, &WpdAgentV3Row::text),
        "the calibration is given the reasons of the failed shot, without the settings warning");
    const auto after = State(dispatcher);
    Check(!after.capture.result && live.start_count == 0,
        "a failed calibration shot shows no result of a capture, and Live is not started but on the calibration's word");
}

// L-6: a throw after the view is frozen and before the capture holds its job ends the freeze through the finish of the job as it was frozen.
// Nothing was sent to a camera and Live was not asked to stop, so the press is refused (compositeNotReady), the next press can freeze again,
// and the Agent has not said that it closed anything it could not confirm: it does not send nothing more, and StartLive keeps its answer.
void TestCaptureBeginThatThrowsEndsTheFreeze() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    RecalibrationProbe probe;
    std::vector<std::string> diagnostics;
    unsigned freezes{}, finishes{}, marks{};
    std::atomic<unsigned> runs{};
    bool throw_once = true;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.capture_log = [&](std::string_view line) { diagnostics.emplace_back(line); };
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.capture_ready = [](FakeStage2&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.before_capture_restart = [] {};
    boundaries.freeze_capture = [&](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) {
        ++freezes;
        WpdAgentStillCaptureJob job;
        job.run = [&runs, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            ++runs;
            WpdAgentStillCaptureCompletion completion;
            completion.result.run_id = run;
            completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
            completion.result.camera_side = WpdAgentV3CameraSide::Complete;
            completion.result.choices = {WpdAgentV3Choice::Retake};
            completion.result.rows = {{"result", "originals saved"}};
            completion.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
            completion.may_restart = false;
            return completion;
        };
        job.finish = [&finishes](const WpdAgentStillCaptureCompletion&) { ++finishes; };
        return std::optional{std::move(job)};
    };
    auto boundary = probe.Boundary();
    boundary.mark_pair_job = [&](WpdAgentStillCaptureJob job, std::string_view) {
        ++marks;
        if (std::exchange(throw_once, false)) throw std::runtime_error("test: the mark of the pair cannot be made");
        return job;
    };
    boundaries.recalibration = std::move(boundary);
    Session session(boundaries, live);
    Dispatcher dispatcher(session, 1, [] { return true; });
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, State(dispatcher).holds.front().hold_serial, 1).success,
        "the synthetic root is acknowledged before the capture");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
    const auto start_row = [](const WpdAgentV3StatePayload& state) {
        const auto row = std::ranges::find(state.presses, Press::StartLive, &WpdAgentV3PressStatus::press);
        Check(row != state.presses.end(), "the table of presses has StartLive");
        return std::pair{row->allowed, row->reason};
    };
    const auto start_before = start_row(State(dispatcher));

    Refused(SendPress(dispatcher, Press::CapturePair, 0, 2), Code::CompositeNotReady);
    Check(freezes == 1U && marks == 1U && finishes == 1U && runs.load() == 0U && live.stop_count == 0U,
        "the freeze was ended once through its finish; no job ran and Live was not asked to stop");
    Check(std::ranges::find(diagnostics, std::string("capture_pair stage=request outcome=refused reason=begin_failed")) != diagnostics.end(),
        "the log says that the capture could not begin");
    for (int round = 0; round < 3; ++round) dispatcher.Tick();
    const auto after = State(dispatcher);
    Check(after.capture.status == WpdAgentV3CaptureStatus::None && !after.capture.result && start_row(after) == start_before,
        "no capture is on, no result is shown and StartLive keeps its answer");
    Check(session.SupportsSendsEnded() && !session.CameraSendsEnded(), "the Agent has not said that it sends nothing more");
    Check(live.camera == WpdAgentCameraState::Live && live.start_count == 0U, "Live was left as it was");

    // The press that follows freezes again and the job runs.
    Check(SendPress(dispatcher, Press::CapturePair, 0, 3).success && freezes == 2U && marks == 2U, "the next capture is taken");
    live.finish_live_close = true;
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; finishes < 2U && WpdAgentStillClock::now() < end;) {
        dispatcher.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    Check(finishes == 2U && runs.load() == 1U && State(dispatcher).capture.status == WpdAgentV3CaptureStatus::Ended,
        "the next capture ran its job and ended with a result");
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The move of the AF frame (#351, #426): the entrance of the product Agent (InstallProductLiveAfArea) on cameras without a body, the part of
// the session that answers afArea and takes the press MoveAfArea, and the flag of the dispatcher. The camera's own turn is run in
// wpd_product_live_gate_tests.cpp; here a turn is only reserved, finished or retired by the test.
// ---------------------------------------------------------------------------------------------------------------------------------
std::string ReadAll(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    Check(file.good(), "could read the fixture");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A JSON document without the white space outside its strings (the fixtures are indented, the wire is not).
std::string CompactJson(const std::string& json) {
    std::string out;
    bool in_string = false, escaped = false;
    for (const char c : json) {
        if (in_string) {
            out += c;
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
        } else if (c == '"') {
            in_string = true;
            out += c;
        } else if (c != ' ' && c != '\n' && c != '\r' && c != '\t') {
            out += c;
        }
    }
    return out;
}

// The shape of a compact JSON document: every key and the structure are kept, every string value is "s", every number 0 and every
// boolean b. A fixture of a sentence or of a number carries placeholders, so only the shape of it can be compared.
std::string JsonShape(const std::string& compact) {
    std::string out;
    for (std::size_t at = 0; at < compact.size();) {
        const char c = compact[at];
        if (c == '"') {
            std::size_t end = at + 1;
            while (end < compact.size() && compact[end] != '"') end += compact[end] == '\\' ? 2 : 1;
            const bool key = end + 1 < compact.size() && compact[end + 1] == ':';
            out += key ? compact.substr(at, end + 1 - at) : std::string("\"s\"");
            at = end + 1;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            while (at < compact.size() && ((compact[at] >= '0' && compact[at] <= '9') || compact[at] == '-' || compact[at] == '.' ||
                compact[at] == 'e' || compact[at] == 'E' || compact[at] == '+')) ++at;
            out += '0';
        } else if (compact.compare(at, 4, "true") == 0) {
            out += 'b';
            at += 4;
        } else if (compact.compare(at, 5, "false") == 0) {
            out += 'b';
            at += 5;
        } else {
            out += c;
            ++at;
        }
    }
    return out;
}

template<class AnyDispatcher>
WpdAgentV3AfArea AfAreaOf(AnyDispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-af-area";
    request.operation = WpdAgentV3Operation::AfArea;
    const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForAfArea(request.request_id, kAliases));
    Check(response.ok && response.response.success, "the Agent answers afArea with a valid answer");
    return std::get<WpdAgentV3AfArea>(response.response.payload);
}

struct AfClick {
    std::string alias;
    std::uint32_t frame{1}, width{640}, height{426}, x{320}, y{213};
};

template<class AnyDispatcher>
WpdAgentV3Response SendMoveAf(AnyDispatcher& dispatcher, unsigned sequence, const AfClick& click) {
    WpdAgentV3Request request;
    request.request_id = "test-move-af";
    request.operation = WpdAgentV3Operation::Press;
    request.press = Press::MoveAfArea;
    const auto id = std::to_string(sequence);
    request.press_id = std::string(32 - id.size(), '0') + id;
    request.camera_alias = click.alias;
    request.af_seen_frame = click.frame;
    request.af_frame_width = click.width;
    request.af_frame_height = click.height;
    request.af_x = click.x;
    request.af_y = click.y;
    const auto received = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
    Check(received.ok, "dispatcher returned a valid answer to the click");
    return received.response;
}

// What the pipe allows of a sentence of the answer: nothing, or a displayed text.
bool PipeText(const std::string& text) {
    return text.empty() || (IsWpdAgentV3DisplayText(text) && text.size() <= 512U && text.find('\\') == std::string::npos &&
        text.find("//") == std::string::npos);
}

void CheckAfAreaTexts(const WpdAgentV3AfArea& answer) {
    Check(!answer.merged_hint.empty() && IsWpdAgentV3DisplayText(answer.merged_hint), "the hint for the merged picture is never empty and is a displayed text");
    for (const auto& row : answer.cameras) {
        Check(PipeText(row.status) && PipeText(row.line) && PipeText(row.click_reason), "every sentence of a row passes the rules of a displayed text");
        Check(row.click_allowed == row.click_reason.empty(), "a click that is not allowed says why, and one that is allowed does not");
        Check(row.click_allowed ? row.frame_number != 0 : true, "a click is never allowed without a frame");
    }
}

std::string FocusReasonText(capture_stage_text::FocusReason reason) {
    return std::string(capture_stage_text::DescribeFocusReason(reason));
}

// The stage 3 session over two cameras without a body, with the focus entrance and (unless `with_af` is false) the entrance of the AF frame
// move: the shared part of the tests below. The test root starts with a hold, which is acknowledged before Live runs.
struct ProductAfRig {
    explicit ProductAfRig(bool with_af = true)
        : camera_a("CAM-A"), camera_b("CAM-B"), owns([this] { return lease; }),
          boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }} {
        live.focus_cameras = {&camera_a, &camera_b};
        boundaries.settings_write_hold = [this] {
            return SettingsWriteHoldsCapture(writing ? std::optional<std::string_view>("incomplete synthetic record") : std::nullopt, true);
        };
        InstallProductLiveFocus(boundaries, owns);
        if (with_af) InstallProductLiveAfArea(boundaries, owns);
        session.emplace(boundaries, live);
        dispatcher.emplace(*session, 1, [] { return true; });
        const auto initial = State(*dispatcher);
        if (!initial.holds.empty()) {
            Check(SendPress(*dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, 900).success,
                "the operator acknowledges the test root before the Live view");
        }
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        live.frame_age_ms = 12;
    }
    unsigned Next() { return ++sequence; }

    Sandbox sandbox;
    FakeLive live;
    FakeFocusCamera camera_a, camera_b;
    bool lease{true}, writing{};
    std::function<bool()> owns;
    WpdAgentStage3Boundaries<FakeStage2> boundaries;
    std::optional<Session> session;
    std::optional<Dispatcher> dispatcher;
    unsigned sequence{100};
};

// The entrance of the AF frame move on two cameras: the rows, one click and what it reserves, what a click that sends nothing says
// (M-1), a click that was dropped before it ran (M-2), the focus row while a move runs (T11), what the move does not touch (T10), a result
// that is not known, and the stop that follows.
void TestProductAfAreaEntrance(const fs::path& source) {
    using Status = WpdAgentV3FocusStatus;
    const auto fixtures = source / "tests/fixtures/wpd-camera-agent-v3";
    ProductAfRig rig;
    auto& dispatcher = *rig.dispatcher;
    Check(rig.session->SupportsAfArea() && rig.boundaries.af_area_answer && rig.boundaries.af_area_press,
        "the focus entrance and the entrance of the AF frame give the session the move");

    // Before the first frame of either camera: no frame, no click.
    auto answer = AfAreaOf(dispatcher);
    CheckAfAreaTexts(answer);
    Check(answer.cameras.size() == kAliases.size() && answer.merged_hint == kProductLiveAfAreaMergedHint, "one row for each registered camera");
    for (const auto& row : answer.cameras) {
        Check(row.frame_number == 0 && row.frame_width == 0 && row.frame_height == 0 && !row.click_allowed &&
            row.click_reason == kProductLiveFocusWaitingForFrame && !row.reported && !row.requested, "a camera without a frame has an empty frame and no click");
    }
    Refused(SendMoveAf(dispatcher, rig.Next(), {"CAM-A"}), Code::FocusUnavailable);
    Check(!rig.camera_a.turn.Busy() && !rig.camera_a.af_record.request, "a click before the first frame reserves nothing and marks nothing");

    // With frames: the frame of the row is the newest frame of that camera.
    rig.camera_a.DecodedWithHeader();
    rig.camera_a.DecodedWithHeader();
    rig.camera_b.DecodedWithHeader();
    answer = AfAreaOf(dispatcher);
    CheckAfAreaTexts(answer);
    {
        const auto& a = answer.cameras[0];
        const auto& b = answer.cameras[1];
        Check(a.alias == "CAM-A" && a.frame_number == 2 && a.frame_width == 640 && a.frame_height == 426 && b.alias == "CAM-B" &&
            b.frame_number == 1 && b.frame_width == 640 && b.frame_height == 426, "each row names the newest frame of its own camera and the size of its JPEG");
        Check(a.click_allowed && a.click_reason.empty() && b.click_allowed && b.click_reason.empty() && a.line.empty() && !a.requested,
            "with a fresh frame and a usable header a click is allowed, and nothing moves");
        Check(a.reported && a.reported->width == 80 && a.reported->height == 60 && a.reported->x + a.reported->width / 2 + 1 >= 320 &&
            a.reported->x + a.reported->width / 2 <= 321 && a.reported->y + a.reported->height / 2 + 1 >= 213 &&
            a.reported->y + a.reported->height / 2 <= 214, "the reported frame is the header's frame in the pixels of the JPEG");
    }

    // The shape of the answer is the fixture's: one camera with both rectangles, one with the reported frame only.
    {
        rig.camera_a.af_record.Mark(LiveAfPoint{640, 426, 1280, 852}, LiveAfClock::now());
        rig.camera_a.af_record.Finished(LiveAfResult{LiveAfOutcome::Placed}, ProductLiveAfAreaEnd::Placed);
        const auto wire = dispatcher.Handle(CompactJson(ReadAll(fixtures / "af-area.request.json")));
        Check(JsonShape(CompactJson(wire)) == JsonShape(CompactJson(ReadAll(fixtures / "af-area-ready.response.json"))),
            "the answer to afArea has the shape of the fixture");
        rig.camera_a.af_record = ProductLiveAfAreaRecord{};
    }

    // One click on CAM-A: reserved on that camera only. T10: nothing else of the session is touched.
    const auto before = State(dispatcher);
    const auto pressed = rig.Next();
    Check(SendMoveAf(dispatcher, pressed, {"CAM-A", 55, 640, 426, 320, 213}).success && rig.camera_a.turn.Busy() && !rig.camera_b.turn.Busy() &&
        rig.camera_a.af_record.request.has_value(), "a click on a picture reserves a move on that camera and marks the click");
    Check(!SendMoveAf(dispatcher, pressed, {"CAM-A", 55, 640, 426, 320, 213}).success, "the same press id is not taken twice");
    const auto after = State(dispatcher);
    Check(after.placement.source == before.placement.source && after.placement.serial == before.placement.serial &&
        after.holds.size() == before.holds.size() && after.capture.status == before.capture.status && rig.live.start_count == 0 &&
        rig.live.stop_count == 0 && !rig.camera_b.af_record.request, "T10: the move touches no hand position, hold, capture or Live, and no other camera");
    const auto running_text = ProductLiveAfAreaSentence(LiveAfRunningText());
    Check(!running_text.empty(), "the sentence of a move that runs is a displayed text");
    answer = AfAreaOf(dispatcher);
    CheckAfAreaTexts(answer);
    Check(answer.cameras[0].line == running_text && !answer.cameras[0].click_allowed && answer.cameras[0].click_reason == kProductLiveFocusBusy &&
        answer.cameras[0].requested.has_value() && answer.cameras[1].click_allowed && answer.cameras[1].line.empty(),
        "while a move runs its camera says so and takes no click; the other camera is free");
    Check(after.focus[0].status == Status::Running && after.focus[0].text == running_text && after.focus[1].status != Status::Running,
        "T11: the focus row of the camera whose move runs says the sentence of the move, not the one of the AF button");
    Check(!after.capture.allowed.allowed, "while a move runs the capture is not allowed");
    Refused(SendMoveAf(dispatcher, rig.Next(), {"CAM-A", 56}), Code::FocusUnavailable);
    Refused(SendPress(dispatcher, Press::AutoFocus, 0, rig.Next(), "CAM-A"), Code::FocusUnavailable);
    Check(rig.camera_a.turn.Busy() && !rig.camera_b.turn.Busy(), "a second click or a focus press does not take the camera");

    // M-2: a click that is reserved during a frame transfer and dropped when the transfer fails is not sent; the row says why.
    Check(rig.camera_b.turn.BeginFrame(), "the worker of CAM-B holds the turn for a frame transfer");
    Check(SendMoveAf(dispatcher, rig.Next(), {"CAM-B", 1}).success && rig.camera_b.turn.Busy(),
        "a click during a frame transfer is taken at once and waits for the end of that frame");
    rig.camera_b.turn.EndFrame(std::nullopt);
    Check(!rig.camera_b.turn.Busy(), "a failed transfer drops the click: nothing is sent");
    const auto dropped = ProductLiveAfAreaSentence(LiveAfResultText(LiveAfResult{LiveAfOutcome::NotSent, LiveAfNotSent::BoundsUnusable}));
    Check(!dropped.empty(), "the sentence of a position that is too old to send is a displayed text");
    answer = AfAreaOf(dispatcher);
    Check(answer.cameras[1].line == dropped && answer.cameras[1].click_allowed, "M-2: a dropped click says that it was not sent, and the camera takes the next click");
    rig.camera_b.af_record.request->at = LiveAfClock::now() - std::chrono::seconds(11);
    Check(AfAreaOf(dispatcher).cameras[1].line.empty(), "M-2: and it says so for as long as the red mark would have been shown");

    // M-1: a click that is taken and sends nothing leaves its sentence on the row, though the header is usable; it goes with time.
    Check(SendMoveAf(dispatcher, rig.Next(), {"CAM-B", 1, 320, 213, 10, 10}).success && !rig.camera_b.turn.Busy(),
        "a click on a picture of another size is taken (not sent) and reserves nothing");
    const auto changed = LiveAfResultText(LiveAfResult{LiveAfOutcome::NotSent, LiveAfNotSent::BoundsChanged});
    Check(rig.camera_b.af_record.notice == changed && !rig.camera_b.af_record.request, "the camera keeps the sentence of the shared flow and forgets the red mark");
    answer = AfAreaOf(dispatcher);
    Check(answer.cameras[1].line == ProductLiveAfAreaSentence(changed) && !answer.cameras[1].line.empty() && answer.cameras[1].click_allowed,
        "M-1: the sentence is on the row while the header is usable");
    rig.camera_b.af_record.notice_at = LiveAfClock::now() - std::chrono::seconds(11);
    Check(AfAreaOf(dispatcher).cameras[1].line.empty(), "M-1: and it goes after the time of the red mark");
    rig.camera_b.af_newest->header.reset();
    Check(SendMoveAf(dispatcher, rig.Next(), {"CAM-B", 1}).success && !rig.camera_b.turn.Busy() && rig.camera_b.af_record.notice == LiveAfHeaderUnknownText(),
        "a click when the position of the frame is unknown is taken (not sent)");
    answer = AfAreaOf(dispatcher);
    Check(answer.cameras[1].line == ProductLiveAfAreaSentence(LiveAfHeaderUnknownText()) && !answer.cameras[1].line.empty() && !answer.cameras[1].click_allowed,
        "the row says that the position is unknown, and no click is allowed on it");
    rig.camera_b.af_newest->header = FakeFocusCamera::AfHeader(640, 426);

    // A move whose result is not known: its camera takes nothing; then the pair stops, and no camera takes a click.
    rig.camera_a.turn.Retire();
    answer = AfAreaOf(dispatcher);
    CheckAfAreaTexts(answer);
    auto uncertain = ProductLiveAfAreaSentence(LiveAfResultText(LiveAfResult{LiveAfOutcome::Uncertain}));
    if (uncertain.empty()) uncertain = kProductLiveFocusWaitingForFrame;
    Check(!answer.cameras[0].click_allowed && answer.cameras[0].click_reason == uncertain, "a camera whose result is not known takes no click and says so");
    rig.live.camera = WpdAgentCameraState::Stopped;
    rig.live.start_allowed = true;
    answer = AfAreaOf(dispatcher);
    CheckAfAreaTexts(answer);
    for (const auto& row : answer.cameras) {
        Check(!row.click_allowed && row.click_reason == FocusReasonText(capture_stage_text::FocusReason::LiveStopped),
            "after the stop no camera takes a click, and the row says that Live is stopped");
    }
    Refused(SendMoveAf(dispatcher, rig.Next(), {"CAM-B"}), Code::LiveNotRunning);
}

// What the session answers by itself, before the camera is asked: a stopped Live, a settings write that is not confirmed, a camera that is
// not in AF mode, an unknown alias, the lease; each as the fixture of the refusal says it.
void TestProductAfAreaRefusals(const fs::path& source) {
    const auto fixtures = source / "tests/fixtures/wpd-camera-agent-v3";
    const auto exchange = [&](ProductAfRig& rig, const char* name) {
        const std::string stem = std::string("af-area-") + name;
        const auto wire = rig.dispatcher->Handle(CompactJson(ReadAll(fixtures / (stem + ".request.json"))));
        Check(CompactJson(wire) == CompactJson(ReadAll(fixtures / (stem + ".response.json"))), std::string("the answer is the fixture's: ") + name);
    };
    {
        ProductAfRig rig;
        rig.camera_a.DecodedWithHeader(640, 424);
        rig.camera_b.DecodedWithHeader(640, 424);
        // Accepted: a click that is reserved, or one that is taken and not sent, is the same answer.
        exchange(rig, "press-move");
        exchange(rig, "press-move-corner");
        exchange(rig, "refuse-press-reuse");
        exchange(rig, "refuse-unknown-camera-alias");
        Check(rig.camera_a.af_record.request.has_value() || !rig.camera_a.af_record.notice.empty() || rig.camera_a.turn.Busy(),
            "the click of the fixture reached the camera");
    }
    // Refusals: each is one code of the table of the four focus codes.
    ProductAfRig focus;
    focus.camera_a.DecodedWithHeader(640, 424);
    focus.camera_b.DecodedWithHeader(640, 424);
    focus.camera_a.focus_mode = 3;
    exchange(focus, "refuse-focus-unavailable");
    Check(!focus.camera_a.turn.Busy() && !focus.camera_a.af_record.request, "manual focus takes no click and marks nothing");
    focus.camera_a.focus_mode = 0;
    focus.lease = false;
    Refused(SendMoveAf(*focus.dispatcher, focus.Next(), {"CAM-A", 17, 640, 424, 300, 210}), Code::FocusUnavailable);
    focus.lease = true;
    focus.writing = true;
    exchange(focus, "refuse-settings-write-hold");
    focus.writing = false;
    focus.live.camera = WpdAgentCameraState::Stopped;
    focus.live.start_allowed = true;
    exchange(focus, "refuse-live-not-running");
    Check(!focus.camera_a.turn.Busy() && !focus.camera_b.turn.Busy() && !focus.camera_a.af_record.request && !focus.camera_b.af_record.request,
        "no refused click reserved a move or marked a picture");
}

// The hold the session gives every camera: the settings write that is not confirmed, a Live that stopped, and the cases of the other parts
// (a capture, the calibration). Each says the sentence of the focus row for the same state.
void TestProductAfAreaHolds(const fs::path& source) {
    using Why = capture_stage_text::FocusReason;
    {
        ProductAfRig rig;
        rig.camera_a.DecodedWithHeader();
        rig.camera_b.DecodedWithHeader();
        rig.writing = true;
        auto answer = AfAreaOf(*rig.dispatcher);
        CheckAfAreaTexts(answer);
        for (const auto& row : answer.cameras) {
            Check(!row.click_allowed && row.click_reason == FocusReasonText(Why::SettingsWriteUnconfirmed), "a settings write that is not confirmed holds every camera");
        }
        Refused(SendMoveAf(*rig.dispatcher, rig.Next(), {"CAM-A"}), Code::SettingsWriteHold);
        Check(!rig.camera_a.turn.Busy() && !rig.camera_a.af_record.request, "and no click is taken");
        rig.writing = false;
        Check(AfAreaOf(*rig.dispatcher).cameras[0].click_allowed, "the hold ends with the write record");
        rig.live.camera = WpdAgentCameraState::Stopping;
        answer = AfAreaOf(*rig.dispatcher);
        for (const auto& row : answer.cameras) {
            Check(!row.click_allowed && row.click_reason == FocusReasonText(Why::LiveStopped), "a Live that is not running holds every camera");
        }
    }
    {   // An estimate of the position from the Live View that is asked for or runs holds the cameras (the focus rows say the same).
        using ViewSession = WpdCameraAgentV3Session<FakeStage2WithView>;
        using ViewDispatcher = WpdCameraAgentV3Dispatcher<ViewSession>;
        const Sandbox sandbox;
        FakeLive live;
        FakeFocusCamera camera_a("CAM-A"), camera_b("CAM-B");
        live.focus_cameras = {&camera_a, &camera_b};
        std::optional<LivePlacementView> view;
        const std::function<bool()> owns = [] { return true; };
        WpdAgentStage3Boundaries<FakeStage2WithView> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        InstallProductLiveFocus(boundaries, owns);
        InstallProductLiveAfArea(boundaries, owns);
        ViewSession session(boundaries, live, view);
        ViewDispatcher dispatcher(session, 1, [] { return true; });
        const auto initial = State(dispatcher);
        if (!initial.holds.empty()) Check(SendPress(dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, 900).success, "the test root is acknowledged");
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        live.frame_age_ms = 12;
        camera_a.DecodedWithHeader();
        camera_b.DecodedWithHeader();
        view.emplace();
        view->source = LivePlacementSource::fixed_condition;
        view->serial = 3;
        Check(AfAreaOf(dispatcher).cameras[0].click_allowed, "an idle estimate holds nothing");
        for (const auto activity : {LivePlacementActivity::requested, LivePlacementActivity::estimating}) {
            view->activity = activity;
            const auto answer = AfAreaOf(dispatcher);
            CheckAfAreaTexts(answer);
            for (const auto& row : answer.cameras) {
                Check(!row.click_allowed && row.click_reason == FocusReasonText(Why::EstimateRunning), "an estimate that is asked for or runs holds every camera");
            }
            Refused(SendMoveAf(dispatcher, 700 + static_cast<unsigned>(activity), {"CAM-A"}), Code::FocusUnavailable);
            Check(!camera_a.turn.Busy() && !camera_a.af_record.request, "and no click is taken");
        }
    }
    {   // The calibration's own refusal is the reason, and the code is the one it gives.
        const Sandbox sandbox;
        FakeLive live;
        FakeFocusCamera camera_a("CAM-A"), camera_b("CAM-B");
        live.focus_cameras = {&camera_a, &camera_b};
        const std::function<bool()> owns = [] { return true; };
        RecalibrationProbe probe;
        bool calibrating = false;
        WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.capture_ready = [](FakeStage2&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.freeze_capture = [](FakeStage2&, const records::RunId&, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t) { return std::optional<WpdAgentStillCaptureJob>{}; };
        boundaries.freeze_calibration_capture = [](FakeStage2&, const records::RunId&, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t, WpdAgentCapturePurpose) { return std::optional<WpdAgentStillCaptureJob>{}; };
        boundaries.recalibration = probe.Boundary();
        boundaries.recalibration.other_press = [&calibrating](WpdAgentRecalibrationPressKind) -> std::optional<WpdAgentRecalibrationRefusal> {
            if (!calibrating) return std::nullopt;
            return WpdAgentRecalibrationRefusal{WpdAgentV3PressCode::CaptureRunning, "calibrating"};
        };
        InstallProductLiveFocus(boundaries, owns);
        InstallProductLiveAfArea(boundaries, owns);
        Session session(boundaries, live);
        Dispatcher dispatcher(session, 1, [] { return true; });
        const auto initial = State(dispatcher);
        if (!initial.holds.empty()) Check(SendPress(dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, 900).success, "the test root is acknowledged");
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        live.frame_age_ms = 12;
        camera_a.DecodedWithHeader();
        camera_b.DecodedWithHeader();
        Check(AfAreaOf(dispatcher).cameras[0].click_allowed, "without the calibration the cameras take a click");
        calibrating = true;
        const auto answer = AfAreaOf(dispatcher);
        CheckAfAreaTexts(answer);
        for (const auto& row : answer.cameras) Check(!row.click_allowed && row.click_reason == "calibrating", "the calibration holds every camera with its own sentence");
        Refused(SendMoveAf(dispatcher, 701, {"CAM-A"}), Code::CaptureRunning);
        Check(!camera_a.turn.Busy() && !camera_a.af_record.request, "and no click is taken");
    }
    // A capture that runs: the answer holds every camera, and the click is refused as the fixture says it.
    {
        const auto fixtures = source / "tests/fixtures/wpd-camera-agent-v3";
        const Sandbox sandbox;
        const auto root = records::TrustedRecordRoot::ForKnownFolder();
        FakeLive live;
        live.capture_transitions = true;
        FakeFocusCamera camera_a("CAM-A"), camera_b("CAM-B");
        live.focus_cameras = {&camera_a, &camera_b};
        const std::function<bool()> owns = [] { return true; };
        bool frozen{}, finished{};
        const auto left = KnownSettings();
        auto right = left;
        right[9] = {4, 0};
        WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.capture_ready = [](FakeStage2&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.freeze_capture = [&](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t) {
            frozen = true;
            WpdAgentStillCaptureJob job;
            job.run = [&, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
                WpdAgentStillCaptureCompletion result;
                result.result.run_id = run;
                result.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
                result.result.camera_side = WpdAgentV3CameraSide::Complete;
                result.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
                result.result.rows = {{"result", "原画像を保存しました"}};
                result.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                    {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
                result.settings = WpdAgentStillSettingsObservation{kRegistration, {left, right}};
                result.may_restart = true;
                return result;
            };
            job.finish = [&](const WpdAgentStillCaptureCompletion&) { finished = true; };
            return std::optional{std::move(job)};
        };
        boundaries.capture_log = [](std::string_view) {};
        boundaries.before_capture_restart = [] {};
        InstallProductLiveFocus(boundaries, owns);
        InstallProductLiveAfArea(boundaries, owns);
        Session session(boundaries, live);
        Dispatcher dispatcher(session, 1, [] { return true; });
        const auto approved = WpdAgentCaptureApprovalRecord(kRegistration, left, right);
        records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approved.begin(), approved.end()),
            WpdAgentStillClock::now() + std::chrono::seconds{5});
        Check(SendPress(dispatcher, Press::ReleaseCameraHold, State(dispatcher).holds.front().hold_serial, 1).success, "the synthetic root is acknowledged");
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        live.frame_age_ms = 12;
        camera_a.DecodedWithHeader(640, 424);
        camera_b.DecodedWithHeader(640, 424);
        Check(SendPress(dispatcher, Press::CapturePair, 0, 3).success && frozen, "a capture is accepted");
        const auto answer = AfAreaOf(dispatcher);
        CheckAfAreaTexts(answer);
        for (const auto& row : answer.cameras) {
            Check(!row.click_allowed && row.click_reason == FocusReasonText(Why::CaptureRunning), "a capture that runs holds every camera");
        }
        const auto wire = dispatcher.Handle(CompactJson(ReadAll(fixtures / "af-area-refuse-capture-running.request.json")));
        Check(CompactJson(wire) == CompactJson(ReadAll(fixtures / "af-area-refuse-capture-running.response.json")), "the refusal while a capture runs is the fixture's");
        Check(!camera_a.turn.Busy() && !camera_a.af_record.request, "no click is taken during a capture");
        live.finish_live_close = true;
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; !finished && WpdAgentStillClock::now() < end;) {
            dispatcher.Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        Check(finished, "the capture ends");
    }
}

// An Agent without the entrance: the focus entrance alone, or the entrance of the AF frame without the focus entrance, offers no move. The
// operation and the press are refused as unknown (as the fixtures say), the state is the same before and after, and no camera is touched.
void TestProductAfAreaEmptyEntrance(const fs::path& source) {
    const auto fixtures = source / "tests/fixtures/wpd-camera-agent-v3";
    {   // The entrance of the AF frame needs the focus entrance: without it nothing is given.
        const Sandbox sandbox;
        WpdAgentStage3Boundaries<FakeStage2> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        InstallProductLiveAfArea(boundaries, [] { return true; });
        Check(!boundaries.af_area_answer && !boundaries.af_area_press && !boundaries.focus_view, "the AF entrance without the focus entrance gives nothing");
        FakeLive live;
        Session session(boundaries, live);
        Check(!session.SupportsAfArea(), "and the session does not offer the move");
    }
    ProductAfRig rig(false);
    auto& dispatcher = *rig.dispatcher;
    Check(!rig.session->SupportsAfArea() && !rig.boundaries.af_area_answer && !rig.boundaries.af_area_press, "the focus entrance alone does not offer the move");
    rig.camera_a.DecodedWithHeader();
    rig.camera_b.DecodedWithHeader();
    const auto state_request = [] {
        WpdAgentV3Request request;
        request.request_id = "test-state";
        request.operation = WpdAgentV3Operation::State;
        return BuildWpdAgentV3Request(request);
    }();
    const auto before = dispatcher.Handle(state_request);
    const auto answer = dispatcher.Handle(CompactJson(ReadAll(fixtures / "af-area.request.json")));
    Check(CompactJson(answer) == CompactJson(ReadAll(fixtures / "af-area-unsupported.response.json")), "the operation afArea is refused as the fixture says");
    const auto press = dispatcher.Handle(CompactJson(ReadAll(fixtures / "af-area-press-unsupported.request.json")));
    Check(CompactJson(press) == CompactJson(ReadAll(fixtures / "af-area-press-unsupported.response.json")), "the press MoveAfArea is refused as the fixture says");
    Check(dispatcher.Handle(state_request) == before, "the bytes of the state are the same after both");
    Check(!rig.camera_a.turn.Busy() && !rig.camera_b.turn.Busy() && !rig.camera_a.af_record.request && !rig.camera_b.af_record.request &&
        rig.live.start_count == 0 && rig.live.stop_count == 0, "no camera is touched");
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Whether the Agent sends nothing more to any camera (the optional operation readSendsEnded, #451). The answer is true only when
// something refuses StartLive for good and nothing that sends to a camera or writes is running; it never turns back to false; and while
// it is true every press is refused or reaches no camera.
// ---------------------------------------------------------------------------------------------------------------------------------
struct SendsEndedAnswer {
    bool answered{};      // the Agent answered (it did not refuse the operation)
    bool ended{};
    std::string refusal;  // the code of the refusal, when it refused
};

template<class AnyDispatcher>
SendsEndedAnswer ReadSendsEnded(AnyDispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-sends-ended";
    request.operation = WpdAgentV3Operation::ReadSendsEnded;
    const auto received = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)), Expect::ForSendsEnded(request.request_id));
    Check(received.ok, "the Agent answers readSendsEnded with a valid answer or a valid refusal");
    SendsEndedAnswer answer;
    if (!received.response.success) {
        answer.refusal = received.response.result_code;
        return answer;
    }
    answer.answered = true;
    answer.ended = std::get<WpdAgentV3SendsEnded>(received.response.payload).ended;
    return answer;
}

// The stage 3 session over the fake stage 2, with what the answer depends on in the hands of the test: a capture whose close is not
// confirmed (and a worker that the test holds), the worker of a recording destination preparation, a focus press, the flow of a
// calibration, and the stage 1 session's block and workers.
struct SendsEndedOptions {
    bool focus{};
    bool preparation{};
    bool calibration{};
    bool settings{};
};

struct SendsEndedRig {
    explicit SendsEndedRig(const SendsEndedOptions& options = SendsEndedOptions{})
        : preparation_offered(options.preparation),
          boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }} {
        live.capture_transitions = true;
        settings_left = KnownSettings();
        settings_right = settings_left;
        settings_right[9] = {4, 0};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.capture_ready = [](FakeStage2&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.freeze_capture = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
                                        WpdAgentStillClock::time_point, std::uint32_t) {
            frozen = true;
            WpdAgentStillCaptureJob job;
            job.run = [this, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl& control) {
                ++workers;
                for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{3};
                     hold_worker.load() && WpdAgentStillClock::now() < end;)
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                control.close_unconfirmed.store(close_unconfirmed);
                WpdAgentStillCaptureCompletion result;
                result.result.run_id = run;
                result.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
                result.result.camera_side = WpdAgentV3CameraSide::Complete;
                result.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
                result.result.rows = {{"result", "originals saved"}};
                result.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                    {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
                result.settings = WpdAgentStillSettingsObservation{kRegistration, {settings_left, settings_right}};
                result.may_restart = true;
                return result;
            };
            job.finish = [this](const WpdAgentStillCaptureCompletion&) { finished = true; };
            return std::optional{std::move(job)};
        };
        boundaries.before_capture_restart = [] {};
        if (options.focus) {
            boundaries.focus_busy = [this](FakeStage2&) { return focus_reserved; };
            boundaries.focus_view = [this](FakeStage2&, const std::string& alias) {
                WpdAgentV3FocusRow row;
                row.alias = alias;
                const std::string why = focus_reserved ? std::string(kProductLiveFocusBusy) : std::string{};
                row.auto_focus = {Press::AutoFocus, !focus_reserved, why};
                row.focus_near = {Press::FocusNear, !focus_reserved, why};
                row.focus_far = {Press::FocusFar, !focus_reserved, why};
                row.status = focus_reserved ? WpdAgentV3FocusStatus::Running : WpdAgentV3FocusStatus::Idle;
                return row;
            };
            boundaries.reserve_focus = [this](FakeStage2&, const std::string&, Press) {
                ++reserves;
                return focus_reserved = true;
            };
        }
        if (options.preparation) {
            boundaries.prepare_recording_destination = [this](std::string_view, std::stop_token, WpdAgentStillClock::time_point) {
                ++prepare_calls;
                for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{3};
                     hold_preparation.load() && WpdAgentStillClock::now() < end;)
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                return RecordingDestinationPreparationPairResult{
                    RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::CloseUnconfirmed},
                    RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory}};
            };
        }
        if (options.calibration) {
            auto boundary = probe.Boundary();
            boundary.advancing = [this] { return calibration_advancing; };
            boundaries.recalibration = std::move(boundary);
            // The capture of a calibration shot: its worker waits while the test holds it and then ends as a shot that did not say how.
            boundaries.freeze_calibration_capture = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>&,
                std::string_view, WpdAgentStillClock::time_point, std::uint32_t, WpdAgentCapturePurpose) {
                frozen = true;
                WpdAgentStillCaptureJob job;
                job.run = [this, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
                    ++workers;
                    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{3};
                         hold_worker.load() && WpdAgentStillClock::now() < end;)
                        std::this_thread::sleep_for(std::chrono::milliseconds{1});
                    WpdAgentStillCaptureCompletion completion;
                    completion.result.run_id = run;
                    completion.result.camera_side = WpdAgentV3CameraSide::Failed;
                    completion.result.choices = {WpdAgentV3Choice::Retake};
                    return completion;
                };
                job.finish = [this](const WpdAgentStillCaptureCompletion&) { finished = true; };
                return std::optional{std::move(job)};
            };
        }
        if (options.settings) boundaries.settings_write = settings_probe.Boundary();
        session.emplace(boundaries, live);
        dispatcher.emplace(*session, 1, [] { return true; });
        const auto root = records::TrustedRecordRoot::ForKnownFolder();
        const auto approved = WpdAgentCaptureApprovalRecord(kRegistration, settings_left, settings_right);
        records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approved.begin(), approved.end()),
            WpdAgentStillClock::now() + std::chrono::seconds{5});
        const auto initial = State(*dispatcher);
        if (!initial.holds.empty()) {
            Check(SendPress(*dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, Next()).success,
                "the operator acknowledges the test root before the cameras are used");
        }
    }

    unsigned Next() { return ++sequence; }

    // Ticks until `done` holds (at most two seconds).
    template<class Done>
    bool TickUntil(Done&& done) {
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; WpdAgentStillClock::now() < end;) {
            if (done()) return true;
            dispatcher->Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        return done();
    }

    // A pair capture begins while Live runs, and Live is closed (the test lets the fake stage 2 confirm it).
    void BeginCapture() {
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        Check(SendPress(*dispatcher, Press::CapturePair, 0, Next()).success && frozen, "the capture begins");
        live.finish_live_close = true;
    }

    // What reached a camera or began work that sends to one: the starts and stops of Live, the frozen capture, the capture worker, the
    // preparation worker and the focus reservations.
    std::array<unsigned, 6> Reached() const {
        return {live.start_count, live.stop_count, frozen ? 1U : 0U, workers.load(), prepare_calls.load(), reserves};
    }

    // Every press of the table and the recording destination press. None of them may reach a camera.
    void SweepPresses() {
        frozen = false;
        const auto before = Reached();
        for (const auto press : {Press::StartLive, Press::StopLive, Press::StepPosition, Press::CapturePair, Press::ReturnToAutomatic,
                 Press::ReleaseCameraHold, Press::ApproveCaptureSettings, Press::AutoFocus, Press::FocusNear, Press::FocusFar,
                 Press::AutoAdjust, Press::PrepareRecordingDestination}) {
            // The recording destination press is asked only of a session that offers it (it is an unknown press to one that does not).
            if (press == Press::PrepareRecordingDestination && !preparation_offered) continue;
            const bool needs_camera = press == Press::StepPosition || press == Press::AutoFocus || press == Press::FocusNear ||
                press == Press::FocusFar;
            // The two presses that name a serial of the Agent cannot be written without one.
            const std::uint32_t serial = press == Press::ReleaseCameraHold || press == Press::ApproveCaptureSettings ? 1U : 0U;
            (void)SendPress(*dispatcher, press, serial, Next(), needs_camera ? "CAM-B" : "CAM-A");
        }
        Check(Reached() == before, "no press reaches a camera after the Agent said that it sends nothing more");
    }

    Sandbox sandbox;
    FakeLive live;
    WpdAgentCaptureSettingsValues settings_left, settings_right;
    RecalibrationProbe probe;
    SettingsProbe settings_probe;
    bool close_unconfirmed{true};
    bool preparation_offered{};
    bool finished{}, frozen{}, focus_reserved{}, calibration_advancing{};
    std::atomic<bool> hold_worker{false}, hold_preparation{false};
    std::atomic<unsigned> workers{}, prepare_calls{};
    unsigned reserves{};
    WpdAgentStage3Boundaries<FakeStage2> boundaries;
    std::optional<Session> session;
    std::optional<Dispatcher> dispatcher;
    unsigned sequence{100};
};

// C-1: in the ordinary state nothing refuses StartLive for good, so the Agent has not said that it sends nothing more: at rest, while Live
// runs, and after a capture whose close was confirmed (nothing runs then either).
void TestSendsEndedOrdinary() {
    SendsEndedRig rig;
    auto& dispatcher = *rig.dispatcher;
    Check(rig.session->SupportsSendsEnded(), "the session offers readSendsEnded");
    auto answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && !answer.ended, "a session at rest has not said that it sends nothing more");
    rig.live.camera = WpdAgentCameraState::Live;
    rig.live.start_allowed = false;
    answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && !answer.ended, "a session whose Live runs has not said that it sends nothing more");
    rig.live.camera = WpdAgentCameraState::Stopped;
    rig.live.start_allowed = true;
    rig.close_unconfirmed = false;
    rig.BeginCapture();
    Check(rig.TickUntil([&] { return rig.finished; }), "the capture ends");
    dispatcher.Tick();
    const auto capture = State(dispatcher).capture;
    Check(capture.status == WpdAgentV3CaptureStatus::Ended, "the capture ended");
    answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && !answer.ended, "a capture whose close was confirmed is not an end: StartLive is still allowed");
    Check(!ReadSendsEnded(dispatcher).ended, "reading changes nothing");
}

// C-2, C-6, C-7, C-8: a capture whose close was not confirmed. While the capture runs the answer is false; when its work is over it is
// true, the state of the capture is Ended (the operator app's other condition), every press reaches no camera, and the answer stays true.
void TestSendsEndedAfterCapture() {
    SendsEndedRig rig;
    auto& dispatcher = *rig.dispatcher;
    rig.close_unconfirmed = true;
    rig.hold_worker = true;
    rig.BeginCapture();
    Check(rig.TickUntil([&] { return rig.workers.load() >= 1U; }), "the capture worker starts after Live is closed");
    auto answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && !answer.ended, "a capture that runs is not an end, whatever its close will be");
    rig.hold_worker = false;
    Check(rig.TickUntil([&] { return rig.finished; }), "the capture ends");
    dispatcher.Tick();
    const auto capture = State(dispatcher).capture;
    Check(capture.status == WpdAgentV3CaptureStatus::Ended && capture.result, "after the latch the state of the capture is Ended with its result");
    answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && answer.ended, "a close that was not confirmed and no work under way is an end");
    rig.live.camera = WpdAgentCameraState::Stopped;
    rig.SweepPresses();
    Check(SendPress(dispatcher, Press::StartLive, 0, rig.Next()).result_code == "AgentFailure", "StartLive is refused for good");
    for (int round = 0; round < 3; ++round) {
        dispatcher.Tick();
        answer = ReadSendsEnded(dispatcher);
        Check(answer.answered && answer.ended, "the answer does not turn back to false");
    }
    // The read is a read: it is not a press, so it has no press id and no row in the table of presses.
    Check(State(dispatcher).presses.size() == kWpdAgentV3Presses.size(), "the table of presses is the same");
    // An Agent that is stopping does not know the operation, as for every other optional part.
    Check(!dispatcher.Shutdown(), "an unconfirmed close is reported at the end");
    const auto stopping = ReadSendsEnded(dispatcher);
    Check(!stopping.answered && stopping.refusal == "UnsupportedOperation", "an Agent that is stopping refuses the operation as unknown");
}

// C-3: the worker of a recording destination preparation. While it runs the answer is false; when it ended with a close that was not
// confirmed the answer is true, and the preparation cannot begin again.
void TestSendsEndedAfterPreparation() {
    using Status = WpdAgentV3RecordingDestinationPreparationStatus;
    SendsEndedOptions options;
    options.preparation = true;
    SendsEndedRig rig(options);
    auto& dispatcher = *rig.dispatcher;
    rig.hold_preparation = true;
    Check(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, rig.Next()).success && Preparation(dispatcher).status == Status::Running,
        "the preparation begins");
    auto answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && !answer.ended, "a preparation that runs is not an end");
    rig.hold_preparation = false;
    Check(rig.TickUntil([&] { return Preparation(dispatcher).status == Status::Finished; }), "the preparation ends");
    answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && answer.ended, "a preparation whose close was not confirmed and that does no more work is an end");
    const auto reached = rig.Reached();
    Check(!SendPress(dispatcher, Press::PrepareRecordingDestination, 0, rig.Next()).success && rig.Reached() == reached &&
        rig.prepare_calls.load() == 1U, "the preparation does not begin again");
    rig.SweepPresses();
}

// C-4, C-5, R4: the stage 1 session's block is an end only when nothing is running. Each term of "nothing is running" holds the answer at
// false while it is on, one at a time, and once the answer is true it does not go back when the term comes on again.
void TestSendsEndedWaitsForEveryKindOfWork() {
    struct Term {
        const char* name;
        SendsEndedOptions options;
        std::function<void(SendsEndedRig&, bool)> set;
    };
    const std::vector<Term> terms{
        {"the stage 1 session's workers", {}, [](SendsEndedRig& rig, bool on) { rig.live.stage1_working = on; }},
        {"a focus press", {.focus = true}, [](SendsEndedRig& rig, bool on) { rig.focus_reserved = on; }},
        {"the calibration's flow", {.calibration = true}, [](SendsEndedRig& rig, bool on) { rig.calibration_advancing = on; }},
        {"a read or a write of the settings screen", {.settings = true}, [](SendsEndedRig& rig, bool on) { rig.settings_probe.busy = on; }},
    };
    for (const auto& term : terms) {
        const std::string name = term.name;
        SendsEndedRig rig(term.options);
        auto& dispatcher = *rig.dispatcher;
        Check(!ReadSendsEnded(dispatcher).ended, name + ": without the block the answer is false");
        rig.live.stage1_blocked = true;
        term.set(rig, true);
        dispatcher.Tick();
        auto answer = ReadSendsEnded(dispatcher);
        Check(answer.answered && !answer.ended, name + ": the block with this work under way is not an end");
        term.set(rig, false);
        dispatcher.Tick();
        answer = ReadSendsEnded(dispatcher);
        Check(answer.answered && answer.ended, name + ": the block with no work under way is an end");
        term.set(rig, true);
        answer = ReadSendsEnded(dispatcher);
        Check(answer.answered && answer.ended, name + ": the answer does not turn back to false");
    }
}

// #451: a calibration shot is work that sends to a camera: while the capture of the shot runs, the answer is false, even with the stage 1
// session's block on; once the shot has ended and reached the calibration, the answer is true. (The shot is begun first: with the block on,
// the capture's request to stop Live is refused.)
void TestSendsEndedWaitsForACalibrationShot() {
    SendsEndedOptions options;
    options.calibration = true;
    SendsEndedRig rig(options);
    auto& dispatcher = *rig.dispatcher;
    rig.live.camera = WpdAgentCameraState::Live;
    rig.live.start_allowed = false;
    Check(SendRecalibrationPress(dispatcher, WpdAgentV3RecalibrationAction::Open, 0, rig.Next()).success && rig.probe.open,
        "the calibration opens");
    rig.hold_worker = true;
    Check(SendRecalibrationPress(dispatcher, WpdAgentV3RecalibrationAction::ShootMat, 8, rig.Next()).success && rig.frozen,
        "the shot of the mat is begun through the capture path");
    rig.live.finish_live_close = true;
    Check(rig.TickUntil([&] { return rig.workers.load() >= 1U; }), "the worker of the shot starts after Live is closed");
    rig.live.stage1_blocked = true;
    dispatcher.Tick();
    auto answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && !answer.ended, "a calibration shot that runs is not an end, whatever the block");
    rig.hold_worker = false;
    Check(rig.TickUntil([&] { return rig.probe.ended.has_value(); }), "the shot ends and reaches the calibration");
    answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && answer.ended, "the block with the shot over is an end");
}

// C-5, C-6: the stage 1 session's block alone (no capture, no preparation): an end when the workers are idle, and then no press reaches a
// camera. The paths that could begin work after the answer (the recording destination preparation and the calibration) are refused.
void TestSendsEndedAfterStageOneBlock() {
    SendsEndedOptions options;
    options.focus = true;
    options.preparation = true;
    options.calibration = true;
    {
        // Without the answer having been given, the calibration still opens: the refusal below is the answer's doing.
        SendsEndedRig control(options);
        control.live.stage1_blocked = true;
        Check(SendRecalibrationPress(*control.dispatcher, WpdAgentV3RecalibrationAction::Open, 0, control.Next()).success &&
            control.probe.open, "before the answer is given the calibration opens");
    }
    SendsEndedRig rig(options);
    auto& dispatcher = *rig.dispatcher;
    rig.live.stage1_blocked = true;
    const auto answer = ReadSendsEnded(dispatcher);
    Check(answer.answered && answer.ended, "the block of the stage 1 session with its workers idle is an end");
    rig.SweepPresses();
    Refused(SendPress(dispatcher, Press::PrepareRecordingDestination, 0, rig.Next()), Code::LiveRunning);
    Check(rig.prepare_calls.load() == 0U, "the recording destination preparation does not begin");
    // #451: the code of the press's refusal stays liveRunning, but the reason that the preparation gives says the close, which stopping
    // Live View does not change. The same sentence is the one the table of the capture stage has for the block of a close.
    {
        const auto preparation = Preparation(dispatcher);
        Check(preparation.status == WpdAgentV3RecordingDestinationPreparationStatus::Idle && !preparation.allowed &&
            preparation.reason == capture_stage_text::DescribePreparationBlock(capture_stage_text::PreparationBlock::CloseUnconfirmed),
            "after the block of the stage 1 session the preparation is idle, not allowed, and says that the close was not confirmed");
        Check(preparation.reason != wpd_agent_v3_session_detail::RefusalText(Code::LiveRunning),
            "the reason is not the sentence that asks for Live View to be stopped");
    }
    Refused(SendRecalibrationPress(dispatcher, WpdAgentV3RecalibrationAction::Open, 0, rig.Next()), Code::CaptureRunning);
    Check(rig.probe.actions.empty() && !rig.probe.open, "no action of the calibration reaches its flow after the answer");
    Check(rig.live.start_count == 0 && rig.live.stop_count == 0, "Live is neither started nor stopped");
}

// #451 LOW: the reason that the recording destination preparation gives follows what is true. A Live View that runs: stopping it makes the
// preparation possible, so the reason asks for that. A close that was not confirmed (a capture's, or the stage 1 session's block) and the end
// of sends: stopping Live View does not help, so the reason says that the close was not confirmed. The code of the press's refusal is
// liveRunning in every case and does not change.
void TestPreparationReasonFollowsTheClose() {
    using Status = WpdAgentV3RecordingDestinationPreparationStatus;
    const std::string close_text(capture_stage_text::DescribePreparationBlock(capture_stage_text::PreparationBlock::CloseUnconfirmed));
    const std::string live_text(wpd_agent_v3_session_detail::RefusalText(Code::LiveRunning));
    Check(!close_text.empty() && close_text != live_text, "the two sentences are different and not empty");
    SendsEndedOptions options;
    options.preparation = true;
    {
        SendsEndedRig rig(options);
        rig.live.camera = WpdAgentCameraState::Live;
        rig.live.start_allowed = false;
        const auto preparation = Preparation(*rig.dispatcher);
        Check(preparation.status == Status::Idle && !preparation.allowed && preparation.reason == live_text,
            "a Live View that runs keeps the reason that asks for it to be stopped");
        Refused(SendPress(*rig.dispatcher, Press::PrepareRecordingDestination, 0, rig.Next()), Code::LiveRunning);
    }
    {
        // The stage 1 session's block, before the Agent has been asked whether it sends nothing more.
        SendsEndedRig rig(options);
        rig.live.stage1_blocked = true;
        const auto preparation = Preparation(*rig.dispatcher);
        Check(preparation.status == Status::Idle && !preparation.allowed && preparation.reason == close_text,
            "the block of the stage 1 session gives the sentence of the close");
        Refused(SendPress(*rig.dispatcher, Press::PrepareRecordingDestination, 0, rig.Next()), Code::LiveRunning);
        Check(rig.prepare_calls.load() == 0U, "the press that is refused begins nothing");
    }
    {
        // A capture whose close was not confirmed, with its work over.
        SendsEndedRig rig(options);
        rig.close_unconfirmed = true;
        rig.BeginCapture();
        Check(rig.TickUntil([&] { return rig.finished; }), "the capture ends");
        rig.dispatcher->Tick();
        rig.live.camera = WpdAgentCameraState::Stopped;
        const auto preparation = Preparation(*rig.dispatcher);
        Check(preparation.status == Status::Idle && !preparation.allowed && preparation.reason == close_text,
            "a capture whose close was not confirmed gives the sentence of the close");
        Refused(SendPress(*rig.dispatcher, Press::PrepareRecordingDestination, 0, rig.Next()), Code::LiveRunning);
        Check(rig.prepare_calls.load() == 0U, "the press that is refused begins nothing after the capture either");
        // After the Agent has said that it sends nothing more, the reason stays the same.
        Check(ReadSendsEnded(*rig.dispatcher).ended, "the Agent says that it sends nothing more");
        Check(Preparation(*rig.dispatcher).reason == close_text, "the reason is the same after the answer");
    }
    {
        // A capture whose close was confirmed does not give the sentence of the close.
        SendsEndedRig rig(options);
        rig.close_unconfirmed = false;
        rig.BeginCapture();
        Check(rig.TickUntil([&] { return rig.finished; }), "the capture ends with its close confirmed");
        rig.dispatcher->Tick();
        Check(Preparation(*rig.dispatcher).reason != close_text, "a close that was confirmed never gives the sentence of the close");
    }
}

// C-9: the entrance. The dispatcher answers when the session offers the operation, refuses it as unknown when the stage 2 session cannot
// say (the fake with a view has no LiveBlocked) and with a field, and writes the bytes of the samples of the folder.
void TestSendsEndedDispatch(const fs::path& source) {
    const auto fixtures = source / "tests/fixtures/wpd-camera-agent-v3";
    const auto request = CompactJson(ReadAll(fixtures / "sends-ended.request.json"));
    {
        SendsEndedRig rig;
        Check(rig.dispatcher->Handle(request) == CompactJson(ReadAll(fixtures / "sends-ended-false.response.json")),
            "the answer at rest is the sample of the folder");
        Check(rig.dispatcher->Handle(CompactJson(ReadAll(fixtures / "sends-ended-extra-field.request.json"))) ==
            CompactJson(ReadAll(fixtures / "sends-ended-extra-field.response.json")), "a request with a field is refused as the sample says");
    }
    {
        SendsEndedRig rig;
        rig.live.stage1_blocked = true;
        Check(rig.dispatcher->Handle(request) == CompactJson(ReadAll(fixtures / "sends-ended-true.response.json")),
            "the answer of an Agent that sends nothing more is the sample of the folder");
    }
    {
        // A stage 2 session that cannot say whether its Live session is blocked does not offer the operation.
        using ViewSession = WpdCameraAgentV3Session<FakeStage2WithView>;
        using ViewDispatcher = WpdCameraAgentV3Dispatcher<ViewSession>;
        const Sandbox sandbox;
        FakeLive live;
        std::optional<LivePlacementView> view;
        WpdAgentStage3Boundaries<FakeStage2WithView> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        ViewSession session(boundaries, live, view);
        ViewDispatcher dispatcher(session, 1, [] { return true; });
        Check(!session.SupportsSendsEnded(), "a session whose stage 2 cannot say does not offer readSendsEnded");
        Check(dispatcher.Handle(request) == CompactJson(ReadAll(fixtures / "sends-ended-unsupported.response.json")),
            "the operation is refused as unknown, as the sample says");
    }
}
// #454: a stage 2 session that keeps the band of the picture it shows (ShownCompositeOverlap, as the product's stage 2 session has). The
// test sets what is kept; the stage 3 session only copies it. The row type is the test's own (the session reads `first` and `end`).
struct FakeOverlapRow {
    std::uint32_t first{}, end{};
};
struct FakeShownOverlap {
    std::uint32_t frame_number{}, placement_serial{}, width{}, height{}, seam_column{};
    std::shared_ptr<const std::vector<FakeOverlapRow>> rows;
};
class FakeStage2WithOverlap final {
public:
    FakeStage2WithOverlap(FakeLive& live, std::optional<FakeShownOverlap>& shown, unsigned& reads) : base_(live), shown_(shown), reads_(reads) {}
    std::vector<std::string> RegisteredAliases() { return base_.RegisteredAliases(); }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return base_.StepSizes(); }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() { return base_.State(); }
    bool Press(const WpdAgentV2Request& request) { return base_.Press(request); }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string& alias) { return base_.Frame(alias); }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() { return base_.CompositeFrame(); }
    void Tick() { base_.Tick(); }
    void RequestStop() { base_.RequestStop(); }
    void StopAndClose() { base_.StopAndClose(); }
    template<class Visit>
    bool VisitRunningCameras(Visit&& visit) { return base_.VisitRunningCameras(std::forward<Visit>(visit)); }
    template<class Visit>
    bool VisitPresentCameras(Visit&& visit) { return base_.VisitPresentCameras(std::forward<Visit>(visit)); }
    [[nodiscard]] std::optional<FakeShownOverlap> ShownCompositeOverlap() {
        ++reads_;
        return shown_;
    }

private:
    FakeStage2 base_;
    std::optional<FakeShownOverlap>& shown_;
    unsigned& reads_;
};

// #454: the dispatcher answers compositeOverlap with the rows that the stage 2 session kept (nothing is computed or sent to a camera to
// answer), refuses it with the codes of compositeFrame when it has none or the picture is too large, refuses it as unknown when the stage 2
// session keeps no band, and the answers to hello and compositeFrame are the same bytes with and without the band.
void TestCompositeOverlapDispatch(const fs::path& source) {
    const auto fixtures = source / "tests/fixtures/wpd-camera-agent-v3";
    const auto request = CompactJson(ReadAll(fixtures / "composite-overlap.request.json"));
    const auto frame_request = CompactJson(ReadAll(fixtures / "composite-frame.request.json"));
    const auto hello_request = CompactJson(ReadAll(fixtures / "hello.request.json"));
    const auto unavailable = CompactJson(ReadAll(fixtures / "composite-overlap-unavailable.response.json"));
    const auto too_large = CompactJson(ReadAll(fixtures / "composite-overlap-too-large.response.json"));
    const auto unsupported = CompactJson(ReadAll(fixtures / "composite-overlap-unsupported.response.json"));
    const auto answer = CompactJson(ReadAll(fixtures / "composite-overlap.response.json"));

    // The numbers of the sample are read through the reader, so that the rows of this test are the sample's.
    const auto sample = ParseWpdAgentV3Response(answer, Expect::ForCompositeOverlap("wd-8801"));
    Check(sample.ok && sample.response.success, "the sample of the band is read");
    const auto& sample_rows = std::get<WpdAgentV3CompositeOverlap>(sample.response.payload);
    const auto kept_rows = [&] {
        std::vector<FakeOverlapRow> rows;
        for (std::size_t index = 0; index < sample_rows.first.size(); ++index) rows.push_back({sample_rows.first[index], sample_rows.end[index]});
        return rows;
    };
    const auto shown_of_sample = [&] {
        FakeShownOverlap shown;
        shown.frame_number = sample_rows.frame_number;
        shown.placement_serial = sample_rows.placement_serial;
        shown.width = sample_rows.width;
        shown.height = sample_rows.height;
        shown.seam_column = sample_rows.seam_column;
        shown.rows = std::make_shared<const std::vector<FakeOverlapRow>>(kept_rows());
        return shown;
    };

    const Sandbox sandbox;
    FakeLive live;
    WpdAgentStage3Boundaries<FakeStage2WithOverlap> boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    std::optional<FakeShownOverlap> shown;
    unsigned reads = 0;
    using OverlapSession = WpdCameraAgentV3Session<FakeStage2WithOverlap>;
    using OverlapDispatcher = WpdCameraAgentV3Dispatcher<OverlapSession>;
    OverlapSession session(boundaries, live, shown, reads);
    OverlapDispatcher dispatcher(session, 1, [] { return true; });
    Check(session.SupportsCompositeOverlap(), "a session whose stage 2 keeps a band offers compositeOverlap");

    // Nothing is shown, or the picture shown has no rows: CompositeFrameUnavailable, the code of compositeFrame.
    Check(dispatcher.Handle(request) == unavailable, "no picture is shown: the answer is the refusal of the sample");
    shown = shown_of_sample();
    shown->rows.reset();
    Check(dispatcher.Handle(request) == unavailable, "a picture without rows is refused like no picture");

    // The band of the picture shown is the sample's bytes, and reading it again gives the same bytes (it changes nothing).
    shown = shown_of_sample();
    const auto first_read = dispatcher.Handle(request);
    Check(first_read == answer, "the band that is kept is the sample of the folder");
    Check(dispatcher.Handle(request) == first_read, "reading the band again gives the same bytes");

    // What is kept is what is answered: another set of rows is another answer, from the same call.
    auto moved = shown_of_sample();
    auto moved_rows = kept_rows();
    for (auto& row : moved_rows) ++row.first;
    moved.rows = std::make_shared<const std::vector<FakeOverlapRow>>(std::move(moved_rows));
    moved.frame_number += 1U;
    shown = moved;
    const auto moved_read = ParseWpdAgentV3Response(dispatcher.Handle(request), Expect::ForCompositeOverlap("wd-8801"));
    Check(moved_read.ok && moved_read.response.success, "the changed band is an answer");
    if (moved_read.ok && moved_read.response.success) {
        const auto& payload = std::get<WpdAgentV3CompositeOverlap>(moved_read.response.payload);
        Check(payload.frame_number == sample_rows.frame_number + 1U && payload.first.size() == sample_rows.first.size() &&
            payload.first[0] == sample_rows.first[0] + 1U && payload.end == sample_rows.end, "the rows that are kept are the rows that are sent");
    }

    // A row that breaks a rule of the answer is not sent: the refusal of the sample, and no exception.
    {
        auto broken = shown_of_sample();
        auto rows = kept_rows();
        rows[3].end = broken.seam_column;
        broken.rows = std::make_shared<const std::vector<FakeOverlapRow>>(std::move(rows));
        shown = broken;
        Check(dispatcher.Handle(request) == unavailable, "a row that does not reach past the seam is refused");
        auto short_rows = shown_of_sample();
        auto fewer = kept_rows();
        fewer.pop_back();
        short_rows.rows = std::make_shared<const std::vector<FakeOverlapRow>>(std::move(fewer));
        shown = short_rows;
        Check(dispatcher.Handle(request) == unavailable, "a list shorter than the height is refused");
    }
    // A picture larger than compositeFrame allows is refused with the code of compositeFrame, the rows with it are never written.
    {
        auto large = shown_of_sample();
        large.width = kWpdAgentV2MaxCompositeFrameDimension + 1U;
        shown = large;
        Check(dispatcher.Handle(request) == too_large, "a picture wider than the limit is refused as the sample says");
        auto tall = shown_of_sample();
        tall.height = kWpdAgentV2MaxCompositeFrameDimension + 1U;
        shown = tall;
        Check(dispatcher.Handle(request) == too_large, "a picture taller than the limit is refused as the sample says");
    }
    // The operation has no field.
    shown = shown_of_sample();
    Check(dispatcher.Handle(CompactJson(ReadAll(fixtures / "composite-overlap-extra-field.request.json"))) ==
        CompactJson(ReadAll(fixtures / "composite-overlap-extra-field.response.json")), "a request with a field is refused as the sample says");

    // hello and compositeFrame are the bytes of a session without the band.
    FakeLive plain_live;
    WpdAgentStage3Boundaries<FakeStage2> plain_boundaries{records::TrustedRecordRoot::ForKnownFolder(), [] { return kRegistration; }};
    plain_boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    Session plain(plain_boundaries, plain_live);
    Dispatcher plain_dispatcher(plain, 1, [] { return true; });
    Check(!plain.SupportsCompositeOverlap(), "a session whose stage 2 keeps no band does not offer compositeOverlap");
    Check(plain_dispatcher.Handle(request) == unsupported, "the operation is refused as unknown, as the sample says");
    Check(dispatcher.Handle(hello_request) == plain_dispatcher.Handle(hello_request), "hello does not change with the band");
    Check(dispatcher.Handle(frame_request) == plain_dispatcher.Handle(frame_request), "compositeFrame does not change with the band");
    Check(reads > 0U, "the dispatcher asked the session for the band");
}

// M-2 (the Agent's side): what the pipe loop asks when an answer was written and not taken. The answer to a press ends the Agent as before;
// the answer to any other request, or to a request that could not be read, lets it go on, up to kWpdAgentV3LostReadAnswersTolerated in a row.
void TestV3DispatcherToleratesLostReadAnswers() {
    static_assert(kWpdAgentV3LostReadAnswersTolerated == 4U, "the Agent goes on after four lost answers in a row and ends at the fifth");
    static_assert(std::is_same_v<decltype(std::declval<Dispatcher&>().KeepServingAfterLostAnswer(1U)), bool> &&
            noexcept(std::declval<Dispatcher&>().KeepServingAfterLostAnswer(1U)),
        "the hook of the pipe loop answers a bool and does not throw");
    SendsEndedRig rig;
    auto& dispatcher = *rig.dispatcher;
    (void)State(dispatcher);
    Check(dispatcher.KeepServingAfterLostAnswer(1U) && dispatcher.KeepServingAfterLostAnswer(kWpdAgentV3LostReadAnswersTolerated),
        "the answer to a read that is lost up to the tolerated number in a row keeps the Agent serving");
    Check(!dispatcher.KeepServingAfterLostAnswer(kWpdAgentV3LostReadAnswersTolerated + 1U), "the next lost answer in a row ends the Agent");
    (void)ReadSendsEnded(dispatcher);
    Check(dispatcher.KeepServingAfterLostAnswer(1U), "an optional read is a read as well");
    (void)SendPress(dispatcher, Press::StartLive, 0, rig.Next());
    Check(!dispatcher.KeepServingAfterLostAnswer(1U) && !dispatcher.KeepServingAfterLostAnswer(kWpdAgentV3LostReadAnswersTolerated),
        "the answer to a press that is lost ends the Agent, whatever its answer was");
    (void)dispatcher.Handle("{");
    Check(dispatcher.KeepServingAfterLostAnswer(1U), "a request that could not be read is not a press");
    (void)State(dispatcher);
    Check(dispatcher.KeepServingAfterLostAnswer(1U), "a read after a press is a read");
}

} // namespace

namespace {
// ---- A session that runs on one camera (#460) ----
// The registered camera that the search did not find is stopped; the one that was found runs. What needs both cameras (the capture of the
// pair, the way back to automatic, the button 自動調整, the steps of the position) is refused with the sentence of one camera; what is for one
// camera (the focus of the camera that runs, the capture of that camera) is judged by that camera. With both cameras found the state is the
// one of a stage 2 that cannot say which cameras are missing, byte for byte.
const WpdAgentV3PressStatus& PressRowOf(const WpdAgentV3StatePayload& state, Press press) {
    const auto row = std::ranges::find(state.presses, press, &WpdAgentV3PressStatus::press);
    Check(row != state.presses.end(), "the table of presses has the press");
    return *row;
}

const WpdAgentV3FocusRow& FocusRowOf(const WpdAgentV3StatePayload& state, const std::string& alias) {
    const auto row = std::ranges::find(state.focus, alias, &WpdAgentV3FocusRow::alias);
    Check(row != state.focus.end(), "the state has the focus row of the camera");
    return *row;
}

template<class AnyDispatcher>
std::string StateWire(AnyDispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "wire-state";
    request.operation = WpdAgentV3Operation::State;
    return dispatcher.Handle(BuildWpdAgentV3Request(request));
}

// A session with the capture of the pair and of one camera and the focus entrance connected, over `Stage` (FakeStage2, or FakeStage2Absent with
// the cameras that were not found). Live runs; the first hold of the synthetic root is acknowledged.
template<class Stage>
class OneCameraSessionRig {
    Sandbox sandbox_;
    records::TrustedRecordRoot root_;

public:
    using StageSession = WpdCameraAgentV3Session<Stage>;
    using StageDispatcher = WpdCameraAgentV3Dispatcher<StageSession>;

    // `customize` changes the boundaries before the session is made (#463: the settings screen, the preparation, the focus busy state).
    // `rig_parts`: the boundary of the calibration carries the maker of the condition of a placement, as the build of the product does (#464
    // M-5); false makes the build without the parts of the calibration, where every press of the placement is refused. The maker is never
    // called here: the fake stage 2 changes its placement by itself.
    explicit OneCameraSessionRig(std::vector<std::string> absent = {},
        const std::function<void(WpdAgentStage3Boundaries<Stage>&)>& customize = {}, bool rig_parts = true)
        : root_(records::TrustedRecordRoot::ForKnownFolder()) {
        live.capture_transitions = true;
        WpdAgentStage3Boundaries<Stage> boundaries{root_, [] { return kRegistration; }};
        boundaries.capture_log = [this](std::string_view line) { diagnostics.emplace_back(line); };
        boundaries.capture_ready = [](Stage&) { return true; };
        boundaries.capture_ready_one_camera = [](Stage&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.freeze_capture = [this](Stage&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t) {
            ++pair_freezes;
            return std::optional{Job(id)};
        };
        boundaries.freeze_one_camera = [this](Stage&, const records::RunId& id, const std::vector<std::string>& aliases,
            std::string_view, WpdAgentStillClock::time_point, std::uint32_t, int target) {
            Check(aliases == kAliases, "the one-camera capture freezes the registered pair");
            ++one_camera_freezes;
            frozen_target = target;
            return std::optional{Job(id)};
        };
        boundaries.focus_busy = [](Stage&) { return false; };
        boundaries.focus_view = [](Stage&, const std::string& alias) {
            WpdAgentV3FocusRow row;
            row.alias = alias;
            row.auto_focus = {Press::AutoFocus, true, {}};
            row.focus_near = {Press::FocusNear, true, {}};
            row.focus_far = {Press::FocusFar, true, {}};
            row.status = WpdAgentV3FocusStatus::Idle;
            return row;
        };
        boundaries.reserve_focus = [this](Stage&, const std::string& alias, Press press) {
            reserved.push_back({alias, press});
            return true;
        };
        if (customize) customize(boundaries);
        // After `customize`, which may give a boundary of the calibration of its own (a probe): the parts go with whichever boundary is there.
        if (rig_parts && !boundaries.recalibration.rig_layout.provisional) {
            boundaries.recalibration.rig_layout.provisional = [](const a0::m2::experimental::LoadedFixedCompositeConditionV3&,
                                                                  std::string_view, const a0::m2::experimental::RigPlacement&) {
                return a0::m2::experimental::ProvisionalOutcome{};
            };
        }
        if (!rig_parts) boundaries.recalibration.rig_layout = {};
        session.emplace(boundaries, live);
        dispatcher.emplace(*session, 1, [] { return true; });
        // The hold of a new root is released while the cameras are stopped, as a person does it; Live starts after it (OneCameraRig).
        const auto initial = State(*dispatcher);
        Check(SendPress(*dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, ++sequence).success,
            "the synthetic root is acknowledged before the session of one camera");
        live.absent = std::move(absent);
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        live.frame_age_ms = 5U;
    }
    OneCameraSessionRig(const OneCameraSessionRig&) = delete;
    OneCameraSessionRig& operator=(const OneCameraSessionRig&) = delete;

    std::optional<Code> Send(Press press, std::string alias = {}) {
        const auto response = SendPress(*dispatcher, press, 0, ++sequence, std::move(alias));
        const auto* refusal = std::get_if<WpdAgentV3RefusalPayload>(&response.payload);
        if (response.success) return std::nullopt;
        Check(refusal != nullptr, "a refused press has a code");
        return refusal->code;
    }

    WpdAgentV3OneCameraCapture Answer() {
        WpdAgentV3Request ask;
        ask.request_id = "one-camera-answer";
        ask.operation = WpdAgentV3Operation::OneCameraCapture;
        const auto received = ParseWpdAgentV3Response(dispatcher->Handle(BuildWpdAgentV3Request(ask)),
            Expect::ForOneCameraCapture(ask.request_id, kAliases));
        const auto* answer = received.ok && received.response.success ? std::get_if<WpdAgentV3OneCameraCapture>(&received.response.payload) : nullptr;
        Check(answer != nullptr, "the answer of the operation oneCameraCapture is readable");
        return *answer;
    }

    WpdAgentV3Capture Settle() {
        live.finish_live_close = true;
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{3}; WpdAgentStillClock::now() < end;) {
            dispatcher->Tick();
            const auto state = State(*dispatcher);
            if (state.capture.status == WpdAgentV3CaptureStatus::Ended) return state.capture;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error("the capture did not end");
    }

    bool Logged(std::string_view part) const {
        return std::ranges::any_of(diagnostics, [part](const std::string& line) { return line.find(part) != std::string::npos; });
    }

    FakeLive live;
    std::optional<StageSession> session;
    std::optional<StageDispatcher> dispatcher;
    int frozen_target{-2};
    unsigned pair_freezes{}, one_camera_freezes{};
    std::vector<std::pair<std::string, Press>> reserved;
    std::vector<std::string> diagnostics;
    std::function<WpdAgentStillCaptureCompletion(const std::string&)> script;
    // Called by the worker of a capture with its control, before `script` (#463: a test holds the capture in a stage).
    std::function<void(WpdAgentStillCaptureControl&)> on_control;
    unsigned sequence{100};

private:
    WpdAgentStillCaptureJob Job(const records::RunId& id) {
        WpdAgentStillCaptureJob job;
        job.run = [this, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl& control) {
            if (on_control) on_control(control);
            return script(run);
        };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return job;
    }
};

void TestOneCameraSessionState() {
    namespace text = capture_stage_text;
    const std::string one_camera_reason(text::kOneCameraPressReasonText);
    const auto pair_row = [](const WpdAgentV3StatePayload& state) -> const WpdAgentV3PressStatus& { return PressRowOf(state, Press::CapturePair); };
    const auto has_row = [](const WpdAgentV3StatePayload& state, std::string_view kind, std::string_view row_text) {
        return std::ranges::any_of(state.capture.rows, [&](const WpdAgentV3Row& row) { return row.kind == kind && row.text == row_text; });
    };

    // Both cameras found: the state is the one of a stage 2 that cannot say which cameras are missing, byte for byte, and no sentence of one
    // camera is said anywhere.
    std::string plain_wire, absent_wire;
    {
        OneCameraSessionRig<FakeStage2> rig;
        plain_wire = StateWire(*rig.dispatcher);
    }
    {
        OneCameraSessionRig<FakeStage2Absent> rig;
        absent_wire = std::string(StateWire(*rig.dispatcher));
        const auto state = State(*rig.dispatcher);
        Check(absent_wire == plain_wire, "with both cameras found the state is byte for byte the state without the word of the missing cameras");
        Check(RowsOfKind(state.capture.rows, "cameraMissing") == 0U, "no row says that a camera is missing while both are found");
        Check(pair_row(state).allowed && state.capture.allowed.allowed && state.capture.allowed.reason.empty(),
            "the capture of the pair is allowed with both cameras found");
        Check(FocusRowOf(state, "CAM-A").auto_focus.allowed && FocusRowOf(state, "CAM-B").auto_focus.allowed, "both cameras can be focused");
        for (const auto& press : state.presses)
            Check(press.reason != one_camera_reason, "no press says the sentence of one camera while both cameras are found");
        const auto answer = rig.Answer();
        Check(answer.cameras.size() == 2 && answer.cameras[0].alias == "CAM-A" && answer.cameras[1].alias == "CAM-B" &&
            answer.cameras[0].capture_allowed && answer.cameras[1].capture_allowed, "the capture of one camera lists both cameras");
    }
    // The press table of a stage 2 that says nothing and of one that says that no camera is missing: every press, in a session of two
    // cameras that is stopped, runs or stops, is the same (all presses of the fixed table). A start under way is left out: its row counts
    // seconds from the clock.
    for (const auto camera : {WpdAgentCameraState::Stopped, WpdAgentCameraState::Live, WpdAgentCameraState::Stopping}) {
        std::string plain, with_word;
        {
            OneCameraSessionRig<FakeStage2> rig;
            rig.live.camera = camera;
            plain = StateWire(*rig.dispatcher);
        }
        {
            OneCameraSessionRig<FakeStage2Absent> rig;
            rig.live.camera = camera;
            with_word = StateWire(*rig.dispatcher);
        }
        Check(plain == with_word, "every press of the table is the same whether or not the stage 2 can say which cameras are missing");
    }

    // One camera found (each of the two in turn).
    for (const std::string present : {"CAM-A", "CAM-B"}) {
        const std::string missing = present == "CAM-A" ? "CAM-B" : "CAM-A";
        const std::string label = " (" + std::string(present == "CAM-A" ? "the first" : "the second") + " camera found)";
        const int target = present == "CAM-A" ? 0 : 1;
        OneCameraSessionRig<FakeStage2Absent> rig(std::vector<std::string>{missing});
        const auto state = State(*rig.dispatcher);

        // What needs both cameras is refused, with the sentence of one camera where Live is the reason; the table is the fixed one.
        Check(state.presses.size() == kWpdAgentV3Presses.size(), "the table of presses is the fixed table" + label);
        for (const auto press : {Press::ReturnToAutomatic, Press::AutoAdjust}) {
            const auto& row = PressRowOf(state, press);
            Check(!row.allowed && row.reason == one_camera_reason, "a press that needs both cameras says the sentence of one camera" + label);
        }
        Check(!PressRowOf(state, Press::StepPosition).allowed && PressRowOf(state, Press::StepPosition).reason == one_camera_reason,
            "the steps of the position are refused with the sentence of one camera" + label);
        // The capture of the pair: one value and one sentence on `capture.allowed` and on the row.
        Check(!pair_row(state).allowed && pair_row(state).reason == one_camera_reason && !state.capture.allowed.allowed &&
            state.capture.allowed.code == Code::CompositeNotReady && state.capture.allowed.reason == pair_row(state).reason,
            "the capture of the pair is refused with compositeNotReady and the sentence of one camera, on the row and on capture.allowed" + label);
        // The focus: the camera that was found can be focused, the other says that it was not found.
        Check(FocusRowOf(state, present).auto_focus.allowed && FocusRowOf(state, present).focus_near.allowed && FocusRowOf(state, present).focus_far.allowed,
            "the camera that was found can be focused" + label);
        Check(!FocusRowOf(state, missing).auto_focus.allowed && FocusRowOf(state, missing).auto_focus.reason == text::kCameraNotFoundText &&
            FocusRowOf(state, missing).focus_near.reason == text::kCameraNotFoundText && FocusRowOf(state, missing).focus_far.reason == text::kCameraNotFoundText,
            "the camera that was not found says so on its focus row" + label);
        Check(PressRowOf(state, Press::AutoFocus).allowed && PressRowOf(state, Press::FocusNear).allowed && PressRowOf(state, Press::FocusFar).allowed,
            "the focus presses are allowed by the camera that runs" + label);
        // The cameras, the level rows and the rows of the capture.
        Check(std::ranges::find(state.cameras, present, &WpdAgentCameraStatus::alias)->state == WpdAgentCameraState::Live &&
            std::ranges::find(state.cameras, missing, &WpdAgentCameraStatus::alias)->state == WpdAgentCameraState::Stopped &&
            std::ranges::find(state.cameras, missing, &WpdAgentCameraStatus::alias)->failure_text.empty(),
            "the camera that was not found is stopped with no failure sentence" + label);
        Check(std::ranges::find(state.level, missing, &WpdAgentV3LevelEntry::alias)->text == text::kCameraNotFoundText,
            "the level row of the camera that was not found says so" + label);
        Check(has_row(state, text::kCameraMissingRowKind, text::kCameraMissingRowText) && RowsOfKind(state.capture.rows, "cameraMissing") == 1U,
            "the capture rows say once that a camera was not found" + label);
        // No sentence names a camera, a path or a time.
        for (const auto& row : state.capture.rows) {
            Check(!WpdAgentV2TextMentionsCameraAlias(row.text) && IsWpdAgentV3DisplayText(row.text), "a row says no camera name, path or time" + label);
        }
        for (const auto& press : state.presses)
            Check(!WpdAgentV2TextMentionsCameraAlias(press.reason) && IsWpdAgentV3DisplayText(press.reason, true), "a press reason says no camera name" + label);

        // The capture of one camera lists the camera that was found only, and a press for the other one is refused.
        const auto answer = rig.Answer();
        Check(answer.cameras.size() == 1 && answer.cameras[0].alias == present && answer.cameras[0].capture_allowed &&
            answer.cameras[0].capture_reason.empty(), "the capture of one camera lists the camera that was found only" + label);
        // The presses that need both are refused with their codes, and the pair freezes nothing.
        Check(rig.Send(Press::CapturePair) == Code::CompositeNotReady, "a press of the capture of the pair is refused with compositeNotReady" + label);
        Check(rig.Send(Press::ReturnToAutomatic) == Code::LiveNotRunning && rig.Send(Press::AutoAdjust) == Code::LiveNotRunning,
            "the way back to automatic and the button 自動調整 are refused" + label);
        Check(rig.pair_freezes == 0U, "nothing is frozen for the pair" + label);
        // The focus press is taken for the camera that runs and refused for the other.
        Check(!rig.Send(Press::AutoFocus, present) && rig.reserved.size() == 1U && rig.reserved[0].first == present,
            "the focus press of the camera that was found is taken" + label);
        Check(rig.Send(Press::AutoFocus, missing) == Code::LiveNotRunning && rig.reserved.size() == 1U,
            "the focus press of the camera that was not found is refused and reserves nothing" + label);
        // The capture of the camera that was not found is refused and logged as such; the one of the camera that was found is taken.
        Check(rig.Send(Press::CaptureOne, missing) == Code::CompositeNotReady && rig.Logged("one_camera_target_absent") && rig.one_camera_freezes == 0U,
            "the capture of the camera that was not found is refused, logged, and freezes nothing" + label);
        rig.script = OneCameraCompletionOf(OneCameraEnd{target});
        Check(!rig.Send(Press::CaptureOne, present) && rig.one_camera_freezes == 1U && rig.frozen_target == target,
            "the capture of the camera that was found is taken for that camera" + label);
        const auto capture = rig.Settle();
        Check(capture.result && capture.result->images.size() == 1U && capture.result->images[0].camera_alias == present,
            "the result of the capture of one camera has the picture of that camera only" + label);
    }

    // Only the camera that was found counts for a start that is still on its way: the one that was found must run.
    {
        OneCameraSessionRig<FakeStage2Absent> rig(std::vector<std::string>{"CAM-B"});
        rig.live.camera = WpdAgentCameraState::Starting;
        const auto state = State(*rig.dispatcher);
        Check(!pair_row(state).allowed && state.capture.allowed.code == Code::LiveNotRunning,
            "while the camera that was found is still starting, the capture says that Live does not run");
        Check(!FocusRowOf(state, "CAM-A").auto_focus.allowed && rig.Send(Press::AutoFocus, "CAM-A") == Code::LiveNotRunning,
            "no focus press is taken while the camera that was found is starting");
    }
}
}  // namespace

// ---- #463: the press that exchanges the two sides, in the session of the Camera Agent ----
//
// The press sends nothing to a body: it is judged by the facts of the session and, when taken, changes the placement of the stage 2 session
// (a record, a serial, the lanes) and nothing else. A refusal is a code, never an exception, and changes nothing.

WpdAgentV3Request RigPressRequest(Press press, std::uint32_t rig_serial, unsigned sequence, const std::string& alias = {}) {
    WpdAgentV3Request request;
    request.request_id = "test-rig-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press = press;
    const auto id = std::to_string(sequence);
    request.press_id = std::string(32 - id.size(), '0') + id;
    request.seen_rig_layout_serial = rig_serial;
    if (press == Press::TurnCamera) request.camera_alias = alias;
    return request;
}

template<class AnyDispatcher>
WpdAgentV3Response SendRigPress(AnyDispatcher& dispatcher, Press press, std::uint32_t rig_serial, unsigned sequence, const std::string& alias = {}) {
    const auto request = RigPressRequest(press, rig_serial, sequence, alias);
    const auto received = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
    Check(received.ok, "dispatcher returned a valid answer to a press of the placement");
    return received.response;
}

template<class Rig>
void WaitForRig(Rig& rig, const std::function<bool()>& done, const std::string& what) {
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{3}; WpdAgentStillClock::now() < end;) {
        rig.dispatcher->Tick();
        if (done()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    throw std::runtime_error("did not come: " + what);
}

// What a press of the placement must leave as it was: the placement and its serial, the changes asked of the stage 2 session, the presses that
// reached it, the starts and stops of Live and the freezes of a capture.
struct RigLayoutMark {
    a0::m2::experimental::RigPlacement placement;
    std::uint64_t serial{};
    std::size_t changes{};
    unsigned stage2_presses{}, starts{}, stops{}, freezes{};
    friend bool operator==(const RigLayoutMark&, const RigLayoutMark&) = default;
};

template<class Rig>
RigLayoutMark MarkOf(const Rig& rig) {
    return {rig.live.rig_placement, rig.live.rig_serial, rig.live.rig_changes.size(), rig.live.stage2_presses, rig.live.start_count,
        rig.live.stop_count, rig.pair_freezes + rig.one_camera_freezes};
}

// A press of the placement that the session must refuse with `code`, and that changes nothing. `serial` is the one the press carries (the
// serial of the answer now by default).
template<class Rig>
void ExpectSwapRefused(Rig& rig, Code code, const std::string& what, std::optional<std::uint32_t> serial = std::nullopt) {
    const auto before = MarkOf(rig);
    const auto response = SendRigPress(*rig.dispatcher, Press::SwapSides,
        serial.value_or(static_cast<std::uint32_t>(rig.live.rig_serial)), ++rig.sequence);
    const auto* refusal = std::get_if<WpdAgentV3RefusalPayload>(&response.payload);
    Check(!response.success && refusal != nullptr && refusal->code == code && response.result_code != "AgentFailure",
        what + ": the press is refused with its code, not with a failure");
    Check(MarkOf(rig) == before, what + ": a refused press changes nothing and sends nothing");
}

using RigStageRig = OneCameraSessionRig<FakeStage2Rig>;

// Items 5 and 7 of the safety list: a press that is taken sends nothing to a body, and a press made on the answer before is stale.
void TestSwapSidesTakenSendsNothing() {
    namespace m2 = a0::m2::experimental;
    for (const bool live_running : {true, false}) {
        const std::string said = live_running ? "Live runs: " : "Live is stopped: ";
        RigStageRig rig;
        if (!live_running) {
            rig.live.camera = WpdAgentCameraState::Stopped;
            rig.live.start_allowed = true;
            rig.live.frame_age_ms.reset();
        }
        const auto before = MarkOf(rig);
        Check(before.placement == m2::RigPlacement{} && before.serial == 1U, said + "the session starts with today's placement");
        const auto taken = SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(before.serial), ++rig.sequence);
        Check(taken.success, said + "the press that exchanges the sides is taken");
        const auto after = MarkOf(rig);
        Check(after.placement == m2::SwapSides(m2::RigPlacement{}) && after.serial == 2U && after.changes == 1U,
            said + "the placement of the stage 2 session changed once, to the exchanged one");
        Check(after.stage2_presses == 0U && after.starts == before.starts && after.stops == before.stops && after.freezes == 0U,
            said + "the press sent nothing to a body: no Live start or stop, no press of stage 2, no capture frozen");
        Check(State(*rig.dispatcher).capture.status == WpdAgentV3CaptureStatus::None, said + "the press began no capture");

        // The press made on the answer before is stale: it changes nothing. The press on the new answer exchanges back.
        ExpectSwapRefused(rig, Code::SeenSerialChanged, said + "the serial of the answer before the exchange", 1U);
        const auto back = SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence);
        Check(back.success && rig.live.rig_placement == m2::RigPlacement{} && rig.live.rig_changes.size() == 2U && rig.live.stage2_presses == 0U,
            said + "the press on the new answer exchanges the sides back, and sends nothing");
    }
}

// One press of the placement: the press, the body of a TurnCamera and the direction of a turn.
struct RigStep {
    Press press{Press::SwapSides};
    std::string alias;
    WpdAgentV3TurnDirection direction{WpdAgentV3TurnDirection::Clockwise};
};

a0::m2::experimental::RigPlacement PlacementAfter(const a0::m2::experimental::RigPlacement& placement, const RigStep& step) {
    namespace m2 = a0::m2::experimental;
    const auto direction = step.direction == WpdAgentV3TurnDirection::Counterclockwise ? m2::TurnDirection::counterclockwise
                                                                                       : m2::TurnDirection::clockwise;
    if (step.press == Press::SwapSides) return m2::SwapSides(placement);
    if (step.press == Press::TurnBoth) return m2::TurnBoth(placement, direction);
    return m2::TurnCamera(placement, *m2::RigBodyOfAlias(step.alias), direction);
}

// The shortest row of presses from today's placement to `target` (breadth first over the seven presses a person can make).
std::vector<RigStep> PressesTo(const a0::m2::experimental::RigPlacement& target) {
    namespace m2 = a0::m2::experimental;
    using Direction = WpdAgentV3TurnDirection;
    const std::vector<RigStep> steps{{Press::SwapSides, {}, Direction::Clockwise}, {Press::TurnCamera, "CAM-A", Direction::Clockwise},
        {Press::TurnCamera, "CAM-A", Direction::Counterclockwise}, {Press::TurnCamera, "CAM-B", Direction::Clockwise},
        {Press::TurnCamera, "CAM-B", Direction::Counterclockwise}, {Press::TurnBoth, {}, Direction::Clockwise},
        {Press::TurnBoth, {}, Direction::Counterclockwise}};
    std::vector<std::pair<m2::RigPlacement, std::vector<RigStep>>> frontier{{m2::RigPlacement{}, {}}};
    std::vector<m2::RigPlacement> seen{m2::RigPlacement{}};
    for (std::size_t at = 0; at < frontier.size(); ++at) {
        const auto placement = frontier[at].first;
        const auto path = frontier[at].second;
        if (placement == target) return path;
        for (const auto& step : steps) {
            const auto next = PlacementAfter(placement, step);
            if (std::ranges::find(seen, next) != seen.end()) continue;
            seen.push_back(next);
            auto longer = path;
            longer.push_back(step);
            frontier.emplace_back(next, std::move(longer));
        }
    }
    throw std::runtime_error("a placement that the presses do not reach");
}

template<class AnyDispatcher>
WpdAgentV3Response SendRigStep(AnyDispatcher& dispatcher, const RigStep& step, std::uint32_t rig_serial, unsigned sequence) {
    auto request = RigPressRequest(step.press, rig_serial, sequence, step.alias);
    if (step.press != Press::SwapSides) request.turn_direction = step.direction;
    const auto received = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
    Check(received.ok, "dispatcher returned a valid answer to a press of the placement");
    return received.response;
}

template<class AnyDispatcher>
WpdAgentV3RigLayout ReadRigLayout(AnyDispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-rig-layout";
    request.operation = WpdAgentV3Operation::RigLayout;
    const auto read = ParseWpdAgentV3RigLayoutResponse(dispatcher.Handle(BuildWpdAgentV3Request(request)), request.request_id, kAliases);
    Check(read.ok && !read.refusal.has_value(), "the placement is read");
    return read.layout;
}

// The reason that the answer to rigLayout gives now for a refused exchange and turn (#464 M-7): the sentence of the scene, the same for both.
template<class Rig>
void ExpectRigReason(Rig& rig, std::string_view sentence, const std::string& what) {
    const auto layout = ReadRigLayout(*rig.dispatcher);
    Check(!layout.swap_sides.allowed && layout.swap_sides.reason == sentence && layout.turn.has_value() && *layout.turn == layout.swap_sides,
        what + ": the exchange and the turns are offered as refused, with the sentence of the scene");
}

// A turn press of the placement that the session must refuse with `code`, and that changes nothing.
template<class Rig>
void ExpectTurnRefused(Rig& rig, const RigStep& step, Code code, const std::string& what, std::optional<std::uint32_t> serial = std::nullopt) {
    const auto before = MarkOf(rig);
    const auto response = SendRigStep(*rig.dispatcher, step, serial.value_or(static_cast<std::uint32_t>(rig.live.rig_serial)), ++rig.sequence);
    const auto* refusal = std::get_if<WpdAgentV3RefusalPayload>(&response.payload);
    Check(!response.success && refusal != nullptr && refusal->code == code && response.result_code != "AgentFailure",
        what + ": the turn is refused with its code, not with a failure");
    Check(MarkOf(rig) == before, what + ": a refused turn changes nothing and sends nothing");
}

// Item 5 (stage 2 of #463): the twelve placements are reached from today's by the presses a person makes. Each press that is taken moves the
// serial by one and changes the placement of the stage 2 session to the one the press asks for, and sends nothing to a body; the answer to
// rigLayout then says each side's body, count and heading, and offers the turns exactly as the exchange. A turn is refused where the exchange
// is, with the same codes, and changes nothing. The exchange is still an unknown press in a session whose stage 2 has no placement.
void TestTurnsAreTakenAndSendNothing() {
    namespace m2 = a0::m2::experimental;
    for (std::size_t index = 0; index < kTwelvePlacements.size(); ++index) {
        const auto& target = kTwelvePlacements[index];
        const std::string said = "placement [" + std::to_string(index) + "]: ";
        RigStageRig rig;
        const auto start = MarkOf(rig);
        Check(ReadRigLayout(*rig.dispatcher).turn.has_value(), said + "the turns are offered with the placement");
        for (const auto& step : PressesTo(target)) {
            const auto before = MarkOf(rig);
            const auto expected = PlacementAfter(before.placement, step);
            const auto taken = SendRigStep(*rig.dispatcher, step, static_cast<std::uint32_t>(before.serial), ++rig.sequence);
            const auto after = MarkOf(rig);
            Check(taken.success && after.placement == expected && after.serial == before.serial + 1U && after.changes == before.changes + 1U,
                said + "a press that is taken changes the placement once, to the one it asks for, and moves the serial by one");
        }
        const auto end = MarkOf(rig);
        Check(end.placement == target, said + "the presses reach the placement");
        Check(end.stage2_presses == 0U && end.starts == start.starts && end.stops == start.stops && end.freezes == 0U,
            said + "the presses sent nothing to a body: no Live start or stop, no press of stage 2, no capture frozen");
        const auto layout = ReadRigLayout(*rig.dispatcher);
        const auto alias_at = [&](m2::RigSide side) { return std::string(m2::AliasAt(target, side)); };
        Check(layout.left.camera == alias_at(m2::RigSide::left) && layout.right.camera == alias_at(m2::RigSide::right) &&
                  layout.left.quarter_turns == static_cast<std::uint32_t>(target.left.turns.Count()) &&
                  layout.right.quarter_turns == static_cast<std::uint32_t>(target.right.turns.Count()) &&
                  layout.left.heading == "左: " + layout.left.camera && layout.right.heading == "右: " + layout.right.camera &&
                  layout.rig_layout_serial == static_cast<std::uint32_t>(end.serial),
            said + "rigLayout says each side's body, its own count and its heading, with the serial of the last change");
        Check(layout.turn.has_value() && *layout.turn == layout.swap_sides, said + "the turns are offered exactly as the exchange");
        Check(State(*rig.dispatcher).capture.status == WpdAgentV3CaptureStatus::None, said + "the presses began no capture");
    }
    {   // The refusals of a turn are the ones of the exchange, with the same codes, and change nothing.
        const RigStep turn_b{Press::TurnCamera, "CAM-B", WpdAgentV3TurnDirection::Clockwise};
        const RigStep turn_both{Press::TurnBoth, {}, WpdAgentV3TurnDirection::Counterclockwise};
        {
            RigStageRig rig;
            ExpectTurnRefused(rig, turn_b, Code::SeenSerialChanged, "a turn on the serial of an answer that is not the newest", 2U);
            ExpectTurnRefused(rig, turn_both, Code::SeenSerialChanged, "both turned on the serial of an answer that is not the newest", 2U);
        }
        for (const auto camera : {WpdAgentCameraState::Starting, WpdAgentCameraState::Stopping}) {
            RigStageRig rig;
            rig.live.camera = camera;
            ExpectTurnRefused(rig, turn_b, Code::CaptureRunning, "a turn while Live starts or stops");
            ExpectTurnRefused(rig, turn_both, Code::CaptureRunning, "both turned while Live starts or stops");
            // #464 M-7: the start and the stop of Live have a sentence of their own (sentence 4 is for a capture, a calibration and the settings).
            Check(ReadRigLayout(*rig.dispatcher).turn == WpdAgentV3RigLayoutChange{false, std::string(rig_layout_text::kChangeRefusedLiveDraft)},
                "the turns are offered as refused, with the sentence of the start and the stop of Live");
        }
        {
            SettingsProbe probe;
            RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
                boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
                boundaries.settings_write = probe.Boundary();
            });
            probe.busy = true;
            ExpectTurnRefused(rig, turn_b, Code::SettingsWriteHold, "a turn while the settings screen reads or writes");
            ExpectTurnRefused(rig, turn_both, Code::SettingsWriteHold, "both turned while the settings screen reads or writes");
            probe.busy = false;
            Check(SendRigStep(*rig.dispatcher, turn_both, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
                "both are turned again when the settings screen is idle");
        }
    }
    {
        OneCameraSessionRig<FakeStage2> rig;   // a stage 2 with no placement of the cameras
        const auto request = RigPressRequest(Press::SwapSides, 1, ++rig.sequence);
        Check(RefusalOfWire(*rig.dispatcher, BuildWpdAgentV3Request(request), request.request_id) == "UnknownPress",
            "the exchange of the sides is an unknown press where the stage 2 has no placement");
        Check(rig.live.start_count == 0U && rig.live.stop_count == 0U && rig.pair_freezes == 0U, "and nothing was sent");
    }
}

// Item 6 (M3): where the session holds the cameras or shows a result, the exchange is refused by code and nothing changes. Only the scenes that
// this fake stage can make: the preparation of the recording destination, a pair capture in each of its stages, the result on the screen,
// Live starting and stopping, a focus press under way, and the three ways the settings screen holds capture.
void TestSwapSidesIsRefusedWhereTheCamerasAreHeld() {
    {   // A pair capture, in each of its stages, and the result that stays on the screen after it.
        RigStageRig rig;
        std::mutex gate_mutex;
        std::condition_variable gate;
        bool release = false;
        std::atomic<WpdAgentStillCaptureControl*> held{nullptr};
        rig.on_control = [&held](WpdAgentStillCaptureControl& control) { held.store(&control); };
        rig.script = [&](const std::string& run) {
            std::unique_lock lock(gate_mutex);
            gate.wait_for(lock, std::chrono::seconds{5}, [&] { return release; });
            return SavedPairCompletion(run, {{"result", "原画像を保存しました"}});
        };
        Check(!rig.Send(Press::CapturePair), "a pair capture is taken");
        Check(State(*rig.dispatcher).capture.status == WpdAgentV3CaptureStatus::StoppingLive, "the capture waits for Live to close");
        ExpectSwapRefused(rig, Code::CaptureRunning, "while Live closes for a capture");
        // #464 M-7: Live stops here as well, and the capture's sentence 4 comes first.
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedReason, "while Live closes for a capture");
        rig.live.finish_live_close = true;
        WaitForRig(rig, [&] { return held.load() != nullptr; }, "the worker of the capture");
        Check(State(*rig.dispatcher).capture.status == WpdAgentV3CaptureStatus::Capturing, "the capture is shooting");
        ExpectSwapRefused(rig, Code::CaptureRunning, "while the capture shoots");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedReason, "while the capture shoots");
        held.load()->stage.store(WpdAgentV3CaptureStatus::Composing);
        Check(State(*rig.dispatcher).capture.status == WpdAgentV3CaptureStatus::Composing, "the capture is composing");
        ExpectSwapRefused(rig, Code::CaptureRunning, "while the capture composes");
        {
            const std::lock_guard lock(gate_mutex);
            release = true;
        }
        gate.notify_all();
        (void)rig.Settle();
        ExpectSwapRefused(rig, Code::CaptureRunning, "while the result of the capture is on the screen");
        // #464 M-7: the result waits for a person; the sentence says what to do, not that a capture runs.
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedResultDraft, "while the result of the capture is on the screen");
    }
    {   // A capture of one camera.
        RigStageRig rig;
        std::mutex gate_mutex;
        std::condition_variable gate;
        bool release = false;
        std::atomic<bool> started{false};
        rig.on_control = [&started](WpdAgentStillCaptureControl&) { started.store(true); };
        rig.script = OneCameraCompletionOf(OneCameraEnd{});
        const auto done = rig.script;
        rig.script = [&](const std::string& run) {
            std::unique_lock lock(gate_mutex);
            gate.wait_for(lock, std::chrono::seconds{5}, [&] { return release; });
            return done(run);
        };
        Check(!rig.Send(Press::CaptureOne, "CAM-A"), "a capture of one camera is taken");
        ExpectSwapRefused(rig, Code::CaptureRunning, "while Live closes for a capture of one camera");
        rig.live.finish_live_close = true;
        WaitForRig(rig, [&] { return started.load(); }, "the worker of the capture of one camera");
        ExpectSwapRefused(rig, Code::CaptureRunning, "while one camera is shot");
        {
            const std::lock_guard lock(gate_mutex);
            release = true;
        }
        gate.notify_all();
        (void)rig.Settle();
        ExpectSwapRefused(rig, Code::CaptureRunning, "while the result of one camera is on the screen");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedResultDraft, "while the result of one camera is on the screen");
    }
    {   // The cameras are being prepared for the import (the recording destination).
        std::mutex gate_mutex;
        std::condition_variable_any gate;
        bool release = false;
        RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            boundaries.prepare_recording_destination = [&](std::string_view, std::stop_token stop, WpdAgentStillClock::time_point) {
                std::unique_lock lock(gate_mutex);
                gate.wait_for(lock, stop, std::chrono::seconds{3}, [&] { return release; });
                return RecordingDestinationPreparationPairResult{
                    RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::PreparedCameraMemory},
                    RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory}};
            };
        });
        rig.live.camera = WpdAgentCameraState::Stopped;
        rig.live.start_allowed = true;
        rig.live.frame_age_ms.reset();
        Check(!rig.Send(Press::PrepareRecordingDestination), "the preparation of the recording destination is taken");
        ExpectSwapRefused(rig, Code::CaptureRunning, "while the recording destination is prepared");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedReason, "while the recording destination is prepared");
        {
            const std::lock_guard lock(gate_mutex);
            release = true;
        }
        gate.notify_all();
        WaitForRig(rig, [&] {
            WpdAgentV3Request ask;
            ask.request_id = "preparation-state";
            ask.operation = WpdAgentV3Operation::RecordingDestinationPreparation;
            const auto received = ParseWpdAgentV3Response(rig.dispatcher->Handle(BuildWpdAgentV3Request(ask)),
                Expect::ForRecordingDestinationPreparation(ask.request_id, kAliases));
            const auto* status = received.ok && received.response.success ?
                std::get_if<WpdAgentV3RecordingDestinationPreparation>(&received.response.payload) : nullptr;
            return status != nullptr && status->status != WpdAgentV3RecordingDestinationPreparationStatus::Running;
        }, "the end of the preparation");
    }
    {   // #304: the close of a camera after the preparation was not confirmed. No scene ends it (the cameras stay held until the camera agent
        // starts again), so the reason is the sentence of that, not sentence 4, whose "during" reads as if the change were possible later.
        RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            boundaries.prepare_recording_destination = [](std::string_view, std::stop_token, WpdAgentStillClock::time_point) {
                return RecordingDestinationPreparationPairResult{
                    RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::CloseUnconfirmed},
                    RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory}};
            };
        });
        rig.live.camera = WpdAgentCameraState::Stopped;
        rig.live.start_allowed = true;
        rig.live.frame_age_ms.reset();
        Check(!rig.Send(Press::PrepareRecordingDestination), "the preparation of the recording destination is taken");
        WaitForRig(rig, [&] {
            WpdAgentV3Request ask;
            ask.request_id = "preparation-close-state";
            ask.operation = WpdAgentV3Operation::RecordingDestinationPreparation;
            const auto received = ParseWpdAgentV3Response(rig.dispatcher->Handle(BuildWpdAgentV3Request(ask)),
                Expect::ForRecordingDestinationPreparation(ask.request_id, kAliases));
            const auto* status = received.ok && received.response.success ?
                std::get_if<WpdAgentV3RecordingDestinationPreparation>(&received.response.payload) : nullptr;
            return status != nullptr && status->status != WpdAgentV3RecordingDestinationPreparationStatus::Running;
        }, "the end of the preparation");
        ExpectSwapRefused(rig, Code::CaptureRunning, "after the close of a camera was not confirmed");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedCloseUnconfirmedDraft, "after the close of a camera was not confirmed");
    }
    {   // Live is starting or stopping: the cameras are changing.
        for (const auto camera : {WpdAgentCameraState::Starting, WpdAgentCameraState::Stopping}) {
            RigStageRig rig;
            rig.live.camera = camera;
            ExpectSwapRefused(rig, Code::CaptureRunning, camera == WpdAgentCameraState::Starting ? "while Live starts" : "while Live stops");
            ExpectRigReason(rig, rig_layout_text::kChangeRefusedLiveDraft, camera == WpdAgentCameraState::Starting ? "while Live starts" : "while Live stops");
        }
    }
    {   // A check of a hand step runs (the scene of the estimate, #464 M-7): refused with the same code, said with the sentence of the alignment.
        RigStageRig rig;
        rig.live.rig_hand_busy = true;
        ExpectSwapRefused(rig, Code::CaptureRunning, "while a check of a hand step runs");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedAlignmentDraft, "while a check of a hand step runs");
        rig.live.rig_hand_busy = false;
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            "the exchange is taken again when the check has ended");
    }
    {   // A focus press is under way.
        bool focus_busy = false;
        RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            boundaries.focus_busy = [&focus_busy](FakeStage2Rig&) { return focus_busy; };
        });
        focus_busy = true;
        ExpectSwapRefused(rig, Code::CaptureRunning, "while a focus press is under way");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedFocusDraft, "while a focus press is under way");
        focus_busy = false;
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            "the exchange is taken again when the focus press has ended");
    }
    // The settings screen: a read or a write that runs, a block the screen holds, and the record of an earlier write.
    {
        SettingsProbe probe;
        RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
            boundaries.settings_write = probe.Boundary();
        });
        // Busy only once the rig has released the first hold of its root: with a hold up and the screen busy, the state would say
        // settingsWriteHold where the reader requires cameraHold, and the state would not be valid.
        probe.busy = true;
        ExpectSwapRefused(rig, Code::SettingsWriteHold, "while the settings screen reads or writes");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedReason, "while the settings screen reads or writes");
        probe.busy = false;
        probe.holds_capture = true;
        ExpectSwapRefused(rig, Code::SettingsWriteHold, "while the settings screen holds capture");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedReason, "while the settings screen holds capture");
        probe.holds_capture = false;
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            "the exchange is taken again when the settings screen is idle");
    }
    {
        RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::optional<std::string_view>("incomplete"), true); };
        });
        ExpectSwapRefused(rig, Code::SettingsWriteHold, "while the record of an earlier write holds capture");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedReason, "while the record of an earlier write holds capture");
    }
}

// #464 M-2: the note of the record. While the record of the earlier placement could not be read, nothing is written, so a press that is
// taken is lost at the next start: sentence 5 is then followed by the draft that says so. Sentence 5 alone before any press; a readable record
// whose write failed keeps the draft of a write that failed, as before.
void TestRigRecordNoteAfterPressesThatAreNotKept() {
    {
        RigStageRig rig;
        rig.live.rig_record_unreadable = true;
        rig.live.rig_saved = false;
        Check(ReadRigLayout(*rig.dispatcher).record_note == rig_layout_text::kRecordUnreadableNote,
            "an unreadable record before any press: sentence 5 alone");
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            "the exchange is taken while the record cannot be read");
        const auto note = ReadRigLayout(*rig.dispatcher).record_note;
        Check(note == rig_layout_text::RecordUnreadableNoteAfterPress(), "after a press that was not written: sentence 5 and the draft");
        Check(note.rfind(rig_layout_text::kRecordUnreadableNote, 0) == 0U && note.find(rig_layout_text::kRecordNotKeptDraft) != std::string::npos,
            "sentence 5 is kept as it is, and the draft follows it");
        Check(IsWpdAgentV3DisplayText(note), "the note is a text that the pipe shows");
        const auto turned = SendRigStep(*rig.dispatcher, RigStep{Press::TurnBoth, {}, WpdAgentV3TurnDirection::Clockwise},
            static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence);
        Check(turned.success && ReadRigLayout(*rig.dispatcher).record_note == rig_layout_text::RecordUnreadableNoteAfterPress(),
            "a turn of both that was not written either keeps the same note");
    }
    {
        RigStageRig rig;
        rig.live.rig_saved = false;
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            "the exchange is taken while the record is readable");
        Check(ReadRigLayout(*rig.dispatcher).record_note == rig_layout_text::kRecordWriteFailedDraft,
            "a readable record whose write failed: the draft of a write that failed, as before");
        rig.live.rig_saved = true;
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success &&
                  ReadRigLayout(*rig.dispatcher).record_note.empty(),
            "a press that was written takes the note away");
    }
}

// Item 3 and 2: a hold of a body, the approval record and the exchange. The exchange neither reads nor writes them: the hold that stood
// stands (and is released by its own press), and the approval record keeps its bytes.
void TestSwapSidesLeavesHoldsAndApprovalAlone() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.capture_transitions = true;
    WpdAgentStage3Boundaries<FakeStage2Rig> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    // The product's build always carries the maker of the provisional condition (RigLayoutPartsOf); a build without it refuses the
    // change (TestRigLayoutIsRefusedInABuildWithoutTheParts), which is not what this scene is about.
    boundaries.recalibration.rig_layout.provisional = [](const a0::m2::experimental::LoadedFixedCompositeConditionV3&, std::string_view,
                                                          const a0::m2::experimental::RigPlacement&) {
        return a0::m2::experimental::ProvisionalOutcome{};
    };
    WpdCameraAgentV3Session<FakeStage2Rig> session(boundaries, live);
    WpdCameraAgentV3Dispatcher<WpdCameraAgentV3Session<FakeStage2Rig>> dispatcher(session, 1, [] { return true; });
    const auto approval = KnownSettings();
    const auto text = WpdAgentCaptureApprovalRecord(kRegistration, approval, approval);
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(text.begin(), text.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    const auto approval_before = records::ReadApprovedSettings(root);
    const auto holds_before = State(dispatcher).holds;
    Check(holds_before.size() == 1U && approval_before, "a new root stands with its first hold, and the approval record is written");

    Check(SendRigPress(dispatcher, Press::SwapSides, 1, 1).success, "the exchange is taken while a hold of a body stands");
    const auto holds_after = State(dispatcher).holds;
    Check(holds_after.size() == 1U && holds_after.front().hold_serial == holds_before.front().hold_serial &&
        holds_after.front().alias == holds_before.front().alias, "the hold stands on the same body, with the same serial");
    Check(records::ReadApprovedSettings(root) == approval_before, "the approval record has the same bytes");
    Check(live.stage2_presses == 0U && live.start_count == 0U && live.stop_count == 0U, "nothing was sent to a body");
    // A turn of both (stage 2 of #463) neither reads nor writes them either.
    Check(SendRigStep(dispatcher, RigStep{Press::TurnBoth, {}, WpdAgentV3TurnDirection::Clockwise}, 2, 2).success,
        "both bodies are turned while a hold of a body stands");
    const auto holds_turned = State(dispatcher).holds;
    Check(holds_turned.size() == 1U && holds_turned.front().hold_serial == holds_before.front().hold_serial &&
        holds_turned.front().alias == holds_before.front().alias && records::ReadApprovedSettings(root) == approval_before &&
        live.stage2_presses == 0U && live.start_count == 0U && live.stop_count == 0U,
        "after the turn the hold stands on the same body with the same serial, the approval record keeps its bytes, nothing was sent");
    Check(SendPress(dispatcher, Press::ReleaseCameraHold, holds_before.front().hold_serial, 3).success && State(dispatcher).holds.empty(),
        "the hold is released by its own press, as before");
}

// Items 1 and 11 of the safety list, at the session (stage 2 of #463): whichever of the 32 placements the stage 2 session holds, the press table
// and the capture of the pair are the ones of today's placement. The pair is frozen once with the registered aliases in their registered order
// (CAM-A, CAM-B), which is the order the shutters are sent in; the placement never reorders them, and adds no press of stage 2 and no start
// or stop to the capture's own one stop of Live: every placement sends exactly what today's placement sends. The placement is set on the fake
// stage 2 directly (no press of the placement), so that only the placement differs between the runs.
void TestPlacementLeavesThePressesAndThePairCaptureAlone() {
    namespace m2 = a0::m2::experimental;
    struct Seen {
        std::vector<std::string> presses;                    // press, allowed, reason
        bool capture_allowed{};
        std::vector<std::vector<std::string>> frozen;        // the aliases each freeze of the pair was given
        unsigned pair_freezes{};
        unsigned one_camera_freezes{};
        unsigned stage2_presses{};
        unsigned starts{};
        unsigned stops{};
        std::size_t rig_changes{};
        std::size_t result_images{};
        friend bool operator==(const Seen&, const Seen&) = default;
    };
    const auto run_with = [](const m2::RigPlacement& placement) {
        std::vector<std::vector<std::string>> frozen;
        RigStageRig rig({}, [&frozen](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            auto inner = boundaries.freeze_capture;
            boundaries.freeze_capture = [inner, &frozen](FakeStage2Rig& stage, const records::RunId& id, const std::vector<std::string>& aliases,
                std::string_view registration, WpdAgentStillClock::time_point deadline, std::uint32_t seen) {
                frozen.push_back(aliases);
                return inner(stage, id, aliases, registration, deadline, seen);
            };
        });
        rig.live.rig_placement = placement;
        Seen seen;
        const auto state = State(*rig.dispatcher);
        for (const auto& row : state.presses)
            seen.presses.push_back(std::to_string(static_cast<int>(row.press)) + (row.allowed ? "|allowed|" : "|refused|") + row.reason);
        seen.capture_allowed = state.capture.allowed.allowed;
        rig.script = [](const std::string& run) { return SavedPairCompletion(run, {{"result", "原画像を保存しました"}}); };
        Check(!rig.Send(Press::CapturePair), "the capture of the pair is taken in placement " + m2::RigPlacementJson(placement));
        const auto capture = rig.Settle();
        seen.result_images = capture.result ? capture.result->images.size() : 0U;
        seen.frozen = frozen;
        seen.pair_freezes = rig.pair_freezes;
        seen.one_camera_freezes = rig.one_camera_freezes;
        seen.stage2_presses = rig.live.stage2_presses;
        seen.starts = rig.live.start_count;
        seen.stops = rig.live.stop_count;
        seen.rig_changes = rig.live.rig_changes.size();
        return seen;
    };
    const auto today = run_with(m2::RigPlacement{});
    Check(today.frozen == std::vector<std::vector<std::string>>{kAliases} && today.pair_freezes == 1U && today.one_camera_freezes == 0U,
        "today's placement: the pair is frozen once, with CAM-A then CAM-B");
    Check(today.capture_allowed, "today's placement: the capture is allowed before the press");
    // The pair capture itself stops Live through stage 2 once (the session's StopLive before the freeze); that is the only press that reaches
    // stage 2, and it is the stop that FakeStage2 counts.
    Check(today.stops == 1U, "today's placement: Live is stopped once, by the capture's own stop");
    Check(today.stage2_presses == 1U, "today's placement: the capture's own stop is the only press that reaches stage 2");
    // The result stays on the screen, so Live is not started again when the capture ends (#449).
    Check(today.starts == 0U, "today's placement: Live is not started again while the result is on the screen");
    Check(today.rig_changes == 0U, "today's placement: the placement is not changed");
    Check(today.result_images == 2U, "today's placement: two originals come back");
    const auto all = AllPlacements();
    for (std::size_t index = 0; index < all.size(); ++index) {
        const auto seen = run_with(all[index]);
        const std::string said = "placement " + std::to_string(index) + " " + m2::RigPlacementJson(all[index]) + ": ";
        Check(seen.frozen == today.frozen, said + "the pair is frozen with the registered aliases in their registered order");
        Check(seen.presses == today.presses && seen.capture_allowed == today.capture_allowed,
            said + "every press of the table is allowed or refused with the same reason as in today's placement");
        Check(seen.pair_freezes == today.pair_freezes && seen.one_camera_freezes == today.one_camera_freezes,
            said + "the pair is frozen as often as in today's placement, and no single camera is frozen");
        Check(seen.stage2_presses == today.stage2_presses && seen.starts == today.starts && seen.stops == today.stops,
            said + "the presses of stage 2 and the starts and stops of Live are the ones of today's placement");
        Check(seen.rig_changes == today.rig_changes, said + "the placement is not changed by the capture");
        Check(seen.result_images == today.result_images, said + "the same originals come back as in today's placement");
        Check(seen == today, said + "the capture, the freezes, the presses of stage 2 and the starts and stops are the ones of today's placement");
    }
}

// #465 Q1 (M-4): the screen reads rigLayout every 100 ms. A read builds no full state of stage 2, and the record of an earlier settings write
// (up to 16 MB) is read again only once the decision kept from the last read is older than the age the session allows; within it the bytes
// of the answer are the same. A press of the placement reads the record afresh, and the answer then says what the press was judged by.
void TestRigLayoutReadsNeitherTheRecordNorTheWholeStateAgain() {
    unsigned record_reads = 0;
    bool record_blocks = false;
    auto now = WpdAgentStillClock::now();
    RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
        boundaries.settings_write_hold = [&record_reads, &record_blocks] {
            ++record_reads;
            return record_blocks ? SettingsWriteHoldsCapture(std::optional<std::string_view>("incomplete"), true)
                                 : SettingsWriteHoldsCapture(std::nullopt, true);
        };
        boundaries.clock = [&now] { return now; };
    });
    WpdAgentV3Request ask;
    ask.request_id = "test-rig-layout";
    ask.operation = WpdAgentV3Operation::RigLayout;
    const auto wire = BuildWpdAgentV3Request(ask);
    const auto states_before = rig.live.stage2_state_reads;
    const auto first = rig.dispatcher->Handle(wire);
    const auto reads_after_first = record_reads;
    Check(reads_after_first <= 1U, "the first read of the placement reads the record at most once");
    for (int read = 0; read < 20; ++read)
        Check(rig.dispatcher->Handle(wire) == first, "a read of the placement within the age gives the same bytes");
    Check(record_reads == reads_after_first, "twenty more reads of the placement within the age read the record no more");
    Check(rig.live.stage2_state_reads == states_before, "no read of the placement builds the full state of stage 2");
    const auto layout = ReadRigLayout(*rig.dispatcher);
    Check(layout.swap_sides.allowed && layout.swap_sides.reason.empty() && layout.turn.has_value() && *layout.turn == layout.swap_sides &&
              layout.calibrated && layout.line.empty(),
        "the answer is the one of today: the exchange and the turns are allowed, the placement is calibrated and no line is said");

    // Past the age, the next read reads the record once more.
    now += std::chrono::milliseconds{1001};
    const auto reads_before_age = record_reads;
    Check(rig.dispatcher->Handle(wire) == first && record_reads == reads_before_age + 1U,
        "past the age the record is read once more, and the bytes are the same");

    // A press reads the record afresh: an earlier write that holds capture refuses it, and the answer after it says the same refusal.
    record_blocks = true;
    ExpectSwapRefused(rig, Code::SettingsWriteHold, "while the record of an earlier write holds capture (read by the press)");
    const auto reads_after_press = record_reads;
    ExpectRigReason(rig, rig_layout_text::kChangeRefusedReason, "after the press read the record that holds capture");
    Check(record_reads == reads_after_press, "the answer after the press says what the press read, without reading the record again");

    // Once the record no longer holds capture and the age has passed, the answer allows the exchange again, as the press does.
    record_blocks = false;
    now += std::chrono::milliseconds{1001};
    Check(ReadRigLayout(*rig.dispatcher).swap_sides.allowed, "past the age the answer reads the record again and allows the exchange");
    Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
        "and the press is taken, as the answer says");
}

// #465 Q2 (L-3): after an exchange the view says the placement is not calibrated. A calibration that writes a new revision for it says so in
// its tick (condition_written, #304), whether the flow ends there (resume_live) or goes on to compose: the stage 3 session has stage 2 forget
// the condition it holds, so the next answer to rigLayout says it calibrated with no line, without a start of Live. Nothing is started,
// stopped or pressed on stage 2.
void TestRigLayoutFollowsACalibrationWithoutAStartOfLive() {
    for (const bool flow_ends : {true, false}) {
        const std::string said = flow_ends ? "written as the flow ends: " : "written while the flow goes on: ";
        RecalibrationProbe probe;
        bool advancing = false;
        unsigned advances = 0;
        RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            auto boundary = probe.Boundary();
            boundary.advancing = [&advancing] { return advancing; };
            boundary.advance = [&advancing, &advances, flow_ends](const WpdAgentRecalibrationSessionFacts&) {
                advancing = false;
                ++advances;
                WpdAgentRecalibrationAdvance tick;
                tick.resume_live = flow_ends;
                tick.condition_written = true;
                return tick;
            };
            boundaries.recalibration = std::move(boundary);
        });
        // The calibration runs with Live stopped.
        rig.live.camera = WpdAgentCameraState::Stopped;
        rig.live.start_allowed = true;
        rig.live.frame_age_ms.reset();
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            said + "the exchange is taken while Live is stopped");
        // The condition in force was not calibrated for the exchanged placement.
        rig.live.rig_calibrated = false;
        rig.live.rig_files_calibrated = false;
        const auto before = ReadRigLayout(*rig.dispatcher);
        Check(!before.calibrated && before.line == rig_layout_text::kNotCalibratedLine,
            said + "after the exchange the placement is said not calibrated");
        const auto mark = MarkOf(rig);

        // The calibration writes a new revision; the view keeps what it read until the tick that says so.
        rig.live.rig_files_calibrated = true;
        rig.dispatcher->Tick();
        Check(rig.live.rig_forgets == 0U && !ReadRigLayout(*rig.dispatcher).calibrated,
            said + "before the tick of the write the session asks nothing of stage 2, and the view says what it read");

        advancing = true;
        rig.dispatcher->Tick();
        Check(advances == 1U, said + "the write came in one tick");
        Check(rig.live.rig_forgets == 1U, said + "the tick of the write has stage 2 read the condition again");
        const auto after = ReadRigLayout(*rig.dispatcher);
        Check(after.calibrated && after.line.empty(), said + "the answer says calibrated and no line, without a start of Live");
        Check(MarkOf(rig) == mark && rig.live.camera == WpdAgentCameraState::Stopped,
            said + "Live was not started or stopped, no press reached stage 2 and the placement did not change");
    }
}

// #304 (L-3 follow-up): a calibration flow that ends without a write (abandoned by a press, or ended by its own tick with nothing written)
// does not have stage 2 forget the condition it holds: the view keeps saying what it read, and the session asks nothing of stage 2.
void TestRigLayoutKeepsTheConditionOfAnAbandonedCalibration() {
    // (1) The tick that ends the flow with nothing written (resume_live without condition_written).
    {
        RecalibrationProbe probe;
        bool advancing = false;
        unsigned advances = 0;
        RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            auto boundary = probe.Boundary();
            boundary.advancing = [&advancing] { return advancing; };
            boundary.advance = [&advancing, &advances](const WpdAgentRecalibrationSessionFacts&) {
                advancing = false;
                ++advances;
                WpdAgentRecalibrationAdvance tick;
                tick.resume_live = true;
                return tick;
            };
            boundaries.recalibration = std::move(boundary);
        });
        rig.live.camera = WpdAgentCameraState::Stopped;
        rig.live.start_allowed = true;
        rig.live.frame_age_ms.reset();
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            "abandoned by a tick: the exchange is taken while Live is stopped");
        rig.live.rig_calibrated = false;
        rig.live.rig_files_calibrated = false;
        const auto before = ReadRigLayout(*rig.dispatcher);
        advancing = true;
        rig.dispatcher->Tick();
        Check(advances == 1U, "abandoned by a tick: the flow ended in one tick");
        Check(rig.live.rig_forgets == 0U, "abandoned by a tick: nothing was written, so stage 2 is not asked to read the condition again");
        const auto after = ReadRigLayout(*rig.dispatcher);
        Check(!after.calibrated && after.line == before.line && after.line == rig_layout_text::kNotCalibratedLine,
            "abandoned by a tick: the view says what it read");
    }
    // (2) A Recalibration press that ends the flow (the person leaves it): a press never writes.
    {
        RecalibrationProbe probe;
        unsigned leaves = 0;
        RigStageRig rig({}, [&](WpdAgentStage3Boundaries<FakeStage2Rig>& boundaries) {
            auto boundary = probe.Boundary();
            boundary.press = [&probe, &leaves](const WpdAgentV3Request& request, const WpdAgentRecalibrationSessionFacts&,
                                 const WpdAgentRecalibrationBeginShot&) {
                probe.actions.push_back(request.recalibration_action);
                WpdAgentRecalibrationPressEnd end;
                if (request.recalibration_action == WpdAgentV3RecalibrationAction::Leave) {
                    ++leaves;
                    probe.open = false;
                    end.resume_live = true;
                } else {
                    end.refusal = WpdAgentV3PressCode::SeenSerialChanged;
                }
                return end;
            };
            boundaries.recalibration = std::move(boundary);
        });
        rig.live.camera = WpdAgentCameraState::Stopped;
        rig.live.start_allowed = true;
        rig.live.frame_age_ms.reset();
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            "abandoned by a press: the exchange is taken while Live is stopped");
        rig.live.rig_calibrated = false;
        rig.live.rig_files_calibrated = false;
        probe.open = true;
        const auto response = SendRecalibrationPress(*rig.dispatcher, WpdAgentV3RecalibrationAction::Leave, 8U, ++rig.sequence);
        Check(response.success && leaves == 1U, "abandoned by a press: the press that leaves the flow is taken");
        Check(rig.live.rig_forgets == 0U, "abandoned by a press: stage 2 is not asked to read the condition again");
        Check(!ReadRigLayout(*rig.dispatcher).calibrated, "abandoned by a press: the view says what it read");
    }
}

// #464 M-5: a build without the parts of the calibration (no maker of the condition of a placement) never takes a press of the placement. The
// answer to rigLayout is read as before (the sides, the counts, the headings, calibrated and no line) but offers the exchange and the turns
// as refused, with the sentence of that build; each press is refused with captureRunning, reaches no body and writes no record (stage 2 is
// not asked to change the placement), and the joined picture of today's placement stays. Whether Live runs or not.
void TestRigLayoutIsRefusedInABuildWithoutTheParts() {
    namespace m2 = a0::m2::experimental;
    const RigStep turn_b{Press::TurnCamera, "CAM-B", WpdAgentV3TurnDirection::Clockwise};
    const RigStep turn_both{Press::TurnBoth, {}, WpdAgentV3TurnDirection::Counterclockwise};
    for (const bool live_running : {true, false}) {
        const std::string said = live_running ? "without the parts, Live runs: " : "without the parts, Live is stopped: ";
        RigStageRig rig({}, {}, false);
        if (!live_running) {
            rig.live.camera = WpdAgentCameraState::Stopped;
            rig.live.start_allowed = true;
            rig.live.frame_age_ms.reset();
        }
        const auto before = ReadRigLayout(*rig.dispatcher);
        Check(before.left.camera == "CAM-A" && before.right.camera == "CAM-B" && before.left.quarter_turns == 0U &&
                  before.right.quarter_turns == 0U && before.left.heading == "左: CAM-A" && before.right.heading == "右: CAM-B" &&
                  before.calibrated && before.line.empty() && before.rig_layout_serial == 1U,
            said + "the placement is read as before: today's sides and counts, calibrated, no line");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedNoPartsDraft, said + "the answer says the sentence of the build without the parts");
        // The press on the serial of the answer now, and on a stale one: captureRunning, and nothing changes.
        ExpectSwapRefused(rig, Code::CaptureRunning, said + "the exchange");
        ExpectSwapRefused(rig, Code::CaptureRunning, said + "the exchange on a stale serial", 7U);
        ExpectTurnRefused(rig, turn_b, Code::CaptureRunning, said + "the turn of one body");
        ExpectTurnRefused(rig, turn_both, Code::CaptureRunning, said + "the turn of both bodies");
        Check(rig.live.rig_changes.empty() && rig.live.rig_placement == m2::RigPlacement{} && rig.live.rig_serial == 1U,
            said + "stage 2 was never asked to change the placement, so no record of a placement was written");
        Check(rig.live.stage2_presses == 0U && rig.pair_freezes == 0U && rig.one_camera_freezes == 0U,
            said + "nothing was sent to a body");
        const auto after = ReadRigLayout(*rig.dispatcher);
        Check(after.calibrated && after.line.empty() && after.left.camera == "CAM-A" && after.right.camera == "CAM-B" &&
                  after.rig_layout_serial == before.rig_layout_serial,
            said + "the joined picture of today's placement stays: calibrated, no line, the same sides and serial");
    }
    // The same rig with the parts (the build of the product) takes the press, as before.
    {
        RigStageRig rig;
        Check(ReadRigLayout(*rig.dispatcher).swap_sides.allowed, "with the parts the exchange is offered");
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success &&
                  rig.live.rig_changes.size() == 1U,
            "with the parts the exchange is taken, as before");
    }
}

// The press that undoes `step`: the exchange again, or the turn the other way.
RigStep UndoOf(const RigStep& step) {
    RigStep undo = step;
    if (step.press != Press::SwapSides) {
        undo.direction = step.direction == WpdAgentV3TurnDirection::Clockwise ? WpdAgentV3TurnDirection::Counterclockwise
                                                                              : WpdAgentV3TurnDirection::Clockwise;
    }
    return undo;
}

// #463: the line under the pictures when the joined picture cannot be made for the placement in force. A calibration for another placement stands
// behind it (the stage 2 session says `uncovered` only after it read the condition and found the placement to be another one), so the line is
// sentence 2 and, after a full stop, the way back (rigLayout.line is one text: the pipe holds no line break). Putting the placement back with
// the presses that undo the ones taken makes the placement calibrated and the line empty again, for every placement the presses reach. A
// placement that is drawn with a provisional condition keeps sentence 1 and says no way back; a build without the parts of the calibration
// (every press refused) says sentence 2 alone. Today's placement says nothing. No press sends anything to a body.
void TestRigLayoutSaysHowToGoBackWhenTheJoinedPictureCannotBeMade() {
    namespace m2 = a0::m2::experimental;
    const std::string approved(rig_layout_text::kCannotDrawLine);
    const std::string with_way_back = rig_layout_text::CannotDrawLineWithRestore();
    const auto press = [](RigStageRig& rig, const RigStep& step) {
        return SendRigStep(*rig.dispatcher, step, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence);
    };
    // What the answer says at `placement`, with the condition calibrated for today's placement and nothing drawn for another one.
    const auto expect_line = [&](RigStageRig& rig, const std::string& said) {
        const auto layout = ReadRigLayout(*rig.dispatcher);
        const bool own = rig.live.rig_placement == m2::RigPlacement{};
        Check(layout.calibrated == own, said + "the answer says calibrated at today's placement and at no other one");
        if (own) {
            Check(layout.line.empty(), said + "today's placement says no line");
        } else {
            Check(layout.line == with_way_back && layout.line.rfind(approved, 0) == 0U,
                said + "another placement says sentence 2, unchanged, and the way back after it");
        }
        return layout;
    };

    {   // What the owner's PC showed: both bodies turned once with one press, which leaves the placement of the calibration.
        RigStageRig rig;
        rig.live.rig_condition_placement = m2::RigPlacement{};
        const auto start = ReadRigLayout(*rig.dispatcher);
        Check(start.calibrated && start.line.empty(), "both turned once: today's placement is calibrated and says no line");
        const RigStep turn_both{Press::TurnBoth, {}, WpdAgentV3TurnDirection::Clockwise};
        Check(press(rig, turn_both).success, "both turned once: the press is taken");
        const auto turned = expect_line(rig, "both turned once: ");
        Check(turned.left.quarter_turns == 1U && turned.right.quarter_turns == 1U && turned.left.camera == "CAM-A" && turned.right.camera == "CAM-B",
            "both turned once: the answer says each body turned once, on its own side");
        Check(!turned.line.empty() && !turned.calibrated, "both turned once: the placement is not calibrated, the line is a sentence");
        // The way back is the press the line points to: both turned the other way.
        Check(press(rig, UndoOf(turn_both)).success, "both turned once: the press that undoes it is taken");
        const auto back = expect_line(rig, "both turned back: ");
        Check(back.calibrated && back.line.empty() && back.left.quarter_turns == 0U && back.right.quarter_turns == 0U,
            "both turned back: calibrated again and the line is empty");
        Check(rig.live.stage2_presses == 0U && rig.live.start_count == 0U && rig.live.stop_count == 0U && rig.pair_freezes == 0U,
            "both turned and back: nothing was sent to a body");
    }
    {   // Every placement of the twelve: each is reached by presses, says the way back, and the presses undone say calibrated and no line.
        for (std::size_t index = 0; index < kTwelvePlacements.size(); ++index) {
            const auto& target = kTwelvePlacements[index];
            if (target == m2::RigPlacement{}) continue;
            const std::string said = "placement [" + std::to_string(index) + "]: ";
            RigStageRig rig;
            rig.live.rig_condition_placement = m2::RigPlacement{};
            const auto path = PressesTo(target);
            for (const auto& step : path) {
                Check(press(rig, step).success, said + "a press of the way there is taken");
                expect_line(rig, said + "on the way there: ");
            }
            Check(rig.live.rig_placement == target, said + "the presses reach the placement");
            const auto there = ReadRigLayout(*rig.dispatcher);
            Check(!there.calibrated && there.line == with_way_back, said + "the placement is not calibrated and the line says the way back");
            for (auto step = path.rbegin(); step != path.rend(); ++step) {
                Check(press(rig, UndoOf(*step)).success, said + "a press that undoes the way there is taken");
                expect_line(rig, said + "on the way back: ");
            }
            const auto back = ReadRigLayout(*rig.dispatcher);
            Check(rig.live.rig_placement == m2::RigPlacement{} && back.calibrated && back.line.empty(),
                said + "the presses undone make the placement calibrated again, with no line");
            Check(rig.live.stage2_presses == 0U && rig.pair_freezes == 0U && rig.one_camera_freezes == 0U,
                said + "no press sent anything to a body");
        }
    }
    {   // A placement that is drawn with a provisional condition is not uncovered: sentence 1 as before, and no way back is said.
        RigStageRig rig;
        rig.live.rig_condition_placement = m2::RigPlacement{};
        rig.live.rig_other_placement_drawable = true;
        const RigStep turn_both{Press::TurnBoth, {}, WpdAgentV3TurnDirection::Clockwise};
        Check(press(rig, turn_both).success, "a placement that is drawn: the press is taken");
        const auto turned = ReadRigLayout(*rig.dispatcher);
        Check(!turned.calibrated && turned.line == rig_layout_text::kNotCalibratedLine,
            "a placement that is drawn: the line is sentence 1, with no way back");
        Check(press(rig, UndoOf(turn_both)).success, "a placement that is drawn: the press that undoes it is taken");
        const auto back = ReadRigLayout(*rig.dispatcher);
        Check(back.calibrated && back.line.empty(), "a placement that is drawn: back at today's placement it is calibrated with no line");
    }
    {   // A build without the parts of the calibration refuses every press: it does not say that the buttons bring the picture back.
        RigStageRig rig({}, {}, false);
        rig.live.rig_condition_placement = m2::RigPlacement{};
        rig.live.rig_placement = m2::TurnBoth(m2::RigPlacement{}, m2::TurnDirection::clockwise);
        const auto layout = ReadRigLayout(*rig.dispatcher);
        Check(!layout.calibrated && layout.line == approved,
            "without the parts: the line is sentence 2 alone, with no way back that no press could take");
        Check(layout.swap_sides.reason == rig_layout_text::kChangeRefusedNoPartsDraft, "without the parts: every press is offered as refused");
    }
}

// #304 (M-15 follow-up): the result of one body taken at a placement that is not today's, with that body turned, says that the original is
// saved as the body took it (kResultOriginalsAsShotDraft, a row of the kind "result"), through the session's own result of one camera. Today's
// placements and an upright body say nothing, and the rows of today's placements are the rows of a stage 2 that has no placement, byte for
// byte. A capture that saved no photograph says nothing either.
void TestOneCameraResultSaysTheOriginalStandsAsShot() {
    namespace m2 = a0::m2::experimental;
    const auto has_row = [](const WpdAgentV3Capture& capture) {
        return capture.result && std::ranges::count_if(capture.result->rows, [](const WpdAgentV3Row& row) {
            return row.kind == "result" && row.text == rig_layout_text::kResultOriginalsAsShotDraft;
        }) == 1;
    };
    const auto none = [](const WpdAgentV3Capture& capture) {
        return !capture.result || std::ranges::none_of(capture.result->rows, [](const WpdAgentV3Row& row) {
            return row.text == rig_layout_text::kResultOriginalsAsShotDraft;
        });
    };
    // The rows of a stage 2 without a placement, for each body: what today's placements must give, byte for byte.
    std::array<std::vector<WpdAgentV3Row>, 2> plain_rows;
    for (const int target : {0, 1}) {
        OneCameraSessionRig<FakeStage2> rig;
        rig.script = OneCameraCompletionOf(OneCameraEnd{target});
        Check(!rig.Send(Press::CaptureOne, target == 0 ? "CAM-A" : "CAM-B"), "without a placement: the capture of one body is taken");
        const auto capture = rig.Settle();
        Check(capture.result.has_value() && none(capture), "without a placement: no row says the original stands as shot");
        plain_rows[static_cast<std::size_t>(target)] = capture.result ? capture.result->rows : std::vector<WpdAgentV3Row>{};
    }
    std::vector<m2::RigPlacement> placements(kTwelvePlacements.begin(), kTwelvePlacements.end());
    // One body upright and the other turned, with A on the left and swapped.
    placements.push_back(m2::RigPlacement{{m2::RigBody::cam_a, m2::QuarterTurns::Check(0)}, {m2::RigBody::cam_b, m2::QuarterTurns::Check(2)}});
    placements.push_back(m2::RigPlacement{{m2::RigBody::cam_b, m2::QuarterTurns::Check(3)}, {m2::RigBody::cam_a, m2::QuarterTurns::Check(0)}});
    for (std::size_t index = 0; index < placements.size(); ++index) {
        const auto& placement = placements[index];
        for (const int target : {0, 1}) {
            const std::string alias = target == 0 ? "CAM-A" : "CAM-B";
            const std::string said = "placement [" + std::to_string(index) + "], " + alias + ": ";
            RigStageRig rig;
            rig.live.rig_placement = placement;
            rig.script = OneCameraCompletionOf(OneCameraEnd{target});
            Check(!rig.Send(Press::CaptureOne, alias), said + "the capture of one body is taken");
            const auto capture = rig.Settle();
            Check(capture.result.has_value() && capture.result->kind == WpdAgentV3ResultKind::OriginalsOnly,
                said + "the original of the body is saved");
            const bool turned = !m2::IsMountOrientationPlacement(placement) && m2::TurnsOf(placement, m2::RigBodyAtRegisteredIndex(
                static_cast<std::size_t>(target))).Count() != 0;
            if (turned) {
                Check(has_row(capture), said + "a turned body at a placement that is not today's says the original stands as shot, once");
                // The row comes after the sentences of the saved photograph and before nothing that names a pair.
                Check(capture.result && !capture.result->rows.empty() && capture.result->rows.front().text != rig_layout_text::kResultOriginalsAsShotDraft,
                    said + "the row follows the sentences of the saved photograph");
            } else {
                Check(none(capture), said + "today's placement or an upright body says nothing");
            }
            if (m2::IsMountOrientationPlacement(placement)) {
                Check(capture.result && SameRows(capture.result->rows, plain_rows[static_cast<std::size_t>(target)]),
                    said + "today's placement gives the rows of a stage 2 without a placement, byte for byte");
            }
        }
    }
    // A capture that saved no photograph says nothing, even with the body turned.
    {
        RigStageRig rig;
        rig.live.rig_placement = kTwelvePlacements[2];   // A on the left, both turned by one
        rig.script = OneCameraCompletionOf(OneCameraEnd{.target = 0, .end = WpdAgentOneCameraEnd::not_captured, .image = false});
        Check(!rig.Send(Press::CaptureOne, "CAM-A"), "not saved: the capture of one body is taken");
        const auto capture = rig.Settle();
        Check(none(capture), "not saved: no row says the original stands as shot");
    }
}

// #465 Q3 (#304 LOW): an estimate that was asked for and waits while Live is stopped and its sessions are closed cannot run until a person
// starts Live, and the next session asks for it again with the condition of the placement then. Then the exchange and the turns are not
// refused (no sentence of an alignment that would end by itself). While Live runs, while the session before still ends, or while the estimate
// is computed, the refusal stays the one of the alignment, with the same code.
void TestRigLayoutIsNotRefusedForAnEstimateOnlyKept() {
    using KeptRig = OneCameraSessionRig<FakeStage2RigWithView>;
    const auto view_of = [](LivePlacementActivity activity) {
        LivePlacementView view;
        view.activity = activity;
        return view;
    };
    const auto stop_live = [](KeptRig& rig) {
        rig.live.camera = WpdAgentCameraState::Stopped;
        rig.live.start_allowed = true;
        rig.live.frame_age_ms.reset();
    };
    {   // Kept for the next start: the exchange is offered and taken, and sends nothing; the request stays as it was.
        KeptRig rig;
        stop_live(rig);
        rig.live.rig_placement_view = view_of(LivePlacementActivity::requested);
        const auto layout = ReadRigLayout(*rig.dispatcher);
        Check(layout.swap_sides.allowed && layout.swap_sides.reason.empty() && layout.turn.has_value() && *layout.turn == layout.swap_sides,
            "an estimate only kept for the next start: the exchange and the turns are offered");
        const auto before = MarkOf(rig);
        Check(SendRigPress(*rig.dispatcher, Press::SwapSides, static_cast<std::uint32_t>(rig.live.rig_serial), ++rig.sequence).success,
            "an estimate only kept for the next start: the exchange is taken");
        const auto after = MarkOf(rig);
        Check(after.changes == before.changes + 1U && after.stage2_presses == before.stage2_presses && after.starts == before.starts &&
                  after.stops == before.stops && after.freezes == before.freezes,
            "the exchange sent nothing: no Live start or stop, no press of stage 2, no capture");
        Check(rig.live.rig_placement_view && rig.live.rig_placement_view->activity == LivePlacementActivity::requested,
            "the request of the estimate is left for the next start");
    }
    {   // Live runs: the estimate will run, so the refusal is the one of the alignment.
        KeptRig rig;
        rig.live.rig_placement_view = view_of(LivePlacementActivity::requested);
        ExpectSwapRefused(rig, Code::CaptureRunning, "while an estimate is asked for and Live runs");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedAlignmentDraft, "while an estimate is asked for and Live runs");
    }
    {   // Live is stopped but the session before still ends.
        KeptRig rig;
        stop_live(rig);
        rig.live.session_ending = true;
        rig.live.rig_placement_view = view_of(LivePlacementActivity::requested);
        ExpectSwapRefused(rig, Code::CaptureRunning, "while an estimate is asked for and the session before still ends");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedAlignmentDraft, "while an estimate is asked for and the session before still ends");
    }
    {   // The estimate is computed: it ends by itself.
        KeptRig rig;
        stop_live(rig);
        rig.live.rig_placement_view = view_of(LivePlacementActivity::estimating);
        ExpectSwapRefused(rig, Code::CaptureRunning, "while an estimate is computed with Live stopped");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedAlignmentDraft, "while an estimate is computed with Live stopped");
    }
    {   // A check of a hand step still refuses, whatever the estimate.
        KeptRig rig;
        stop_live(rig);
        rig.live.rig_placement_view = view_of(LivePlacementActivity::requested);
        rig.live.rig_hand_busy = true;
        ExpectSwapRefused(rig, Code::CaptureRunning, "while a check of a hand step runs and an estimate is only kept");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedAlignmentDraft, "while a check of a hand step runs and an estimate is only kept");
    }
    {   // #304 LOW: hand steps wait or are not drawn while Live is stopped, its sessions are closed, nothing ends and no estimate is computed.
        // They stay until the next start of Live, so the sentence does not say that the alignment ends by itself; the code stays the same.
        KeptRig rig;
        stop_live(rig);
        rig.live.rig_hand_waits = true;
        ExpectSwapRefused(rig, Code::CaptureRunning, "while hand steps wait for the next start of Live");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedAlignmentUntilLiveDraft, "while hand steps wait for the next start of Live");
        const auto before = MarkOf(rig);
        ExpectSwapRefused(rig, Code::CaptureRunning, "while hand steps wait for the next start of Live, once more");
        const auto after = MarkOf(rig);
        Check(after.changes == before.changes && after.stage2_presses == before.stage2_presses && after.starts == before.starts &&
                  after.stops == before.stops && after.freezes == before.freezes,
            "the refusal for hand steps that wait sent nothing and changed nothing");
    }
    {   // The same waiting steps while Live runs end by themselves: the sentence of the alignment.
        KeptRig rig;
        rig.live.rig_hand_waits = true;
        ExpectSwapRefused(rig, Code::CaptureRunning, "while hand steps wait and Live runs");
        ExpectRigReason(rig, rig_layout_text::kChangeRefusedAlignmentDraft, "while hand steps wait and Live runs");
    }
}

namespace {
// ---- #426 (ADR-0044): the capture that borrows the Live View sessions that stay open, in the session of the Camera Agent ----
//
// At the press of a capture the stage 3 session asks stage 2 to pause its Live View workers (capture_hold_begin) and stops nothing. Once
// stage 2 answers that they are paused with Live View on (capture_closed: Held), the sessions are lent to the job (take_loan) and its
// worker is launched. The worker gives the sessions back when its camera transaction is over and says so; the loan is ended then by the
// stop and close of Live View (capture_loan_end, then capture_closed until Closed), while the worker may still compose. A capture that
// cannot borrow is taken the way of before in the same press, and its result says so. An Agent without the boundaries does what it did.
//
// Nothing here uses a camera: stage 2, the job and the worker are scripts of this file. The script of stage 2 keeps the made-up Live as
// the product's stage 2 keeps its cameras: a stop that it begins leaves them stopping until the test lets the close finish.

enum class LoanWay { pair, one_camera, mat, drawing };
constexpr std::array<LoanWay, 4> kLoanWays{LoanWay::pair, LoanWay::one_camera, LoanWay::mat, LoanWay::drawing};

std::string LoanWayName(LoanWay way) {
    switch (way) {
    case LoanWay::pair: return "a pair capture";
    case LoanWay::one_camera: return "a one-camera capture";
    case LoanWay::mat: return "a calibration shot of the mat";
    case LoanWay::drawing: return "a calibration shot of the drawing";
    }
    return "a capture";
}

bool IsCalibrationWay(LoanWay way) { return way == LoanWay::mat || way == LoanWay::drawing; }

// The sentence of the row "liveClosedCapture" as each kind of capture says it, byte for byte (tests/capture_stage_text_tests.cpp holds
// the text module to the same three sentences).
const std::string kClosedWayTextPair =
    "今回はライブを止めてから撮影しました。ピントが動いた可能性があります。写真を確かめ、ぼけていれば［撮り直す］を押し、映像が戻ってから AF を押して、もう一度［撮影］を押してください。";
const std::string kClosedWayTextOneCamera =
    "今回はライブを止めてから撮影しました。ピントが動いた可能性があります。写真を確かめ、ぼけていれば［撮り直す］を押し、映像が戻ってから AF を押して、もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください。";
const std::string kClosedWayTextCalibration =
    "今回はライブを止めてから撮影しました。ピントが動いた可能性があります。写真を確かめ、ぼけていれば、「ライブを始める」で映像を出してから AF を押して、校正の画面に戻って、もう一度撮影してください。";

const std::string& ClosedWayText(LoanWay way) {
    return way == LoanWay::pair ? kClosedWayTextPair : way == LoanWay::one_camera ? kClosedWayTextOneCamera : kClosedWayTextCalibration;
}

// One line of the capture log against what is expected of it. The expected line is written without its head "capture_pair ". A '#' in
// it stands for a number of one to six digits (the milliseconds of the hold), a '*' for any text; one of them at most.
bool LogLineIs(const std::string& line, std::string_view expected) {
    const std::string full = "capture_pair " + std::string(expected);
    const auto mark = full.find_first_of("#*");
    if (mark == std::string::npos) return line == full;
    const auto head = std::string_view(full).substr(0, mark);
    const auto tail = std::string_view(full).substr(mark + 1);
    if (line.size() < head.size() + tail.size() || !line.starts_with(head) || !line.ends_with(tail)) return false;
    if (full[mark] == '*') return true;
    const auto middle = std::string_view(line).substr(head.size(), line.size() - head.size() - tail.size());
    return !middle.empty() && middle.size() <= 6U && std::ranges::all_of(middle, [](char c) { return c >= '0' && c <= '9'; });
}

bool HasLogLine(const std::vector<std::string>& lines, std::string_view expected) {
    return std::ranges::any_of(lines, [expected](const std::string& line) { return LogLineIs(line, expected); });
}

// The whole capture log of one capture, line for line. The message of a failure holds the lines that were written (fixed words only).
// #426: every line about the hold, the loan and the close of Live View that the session really wrote must also be a line that the
// diagnostic file keeps (its shape and its head); tests/agent_diagnostics_tests.cpp holds the same lines written by hand.
void CheckLogLines(const std::vector<std::string>& lines, const std::vector<std::string_view>& expected, const std::string& what) {
    for (const auto& line : lines) {
        if (!line.starts_with("capture_pair stage=live_")) continue;
        if (!records::IsDiagnosticLine(line) || !records::IsKeptDiagnosticLine(line))
            throw std::runtime_error(what + ": the diagnostic file would not keep this line of the capture log: [" + line + "]");
    }
    bool same = lines.size() == expected.size();
    for (std::size_t index = 0; same && index < lines.size(); ++index) same = LogLineIs(lines[index], expected[index]);
    if (same) return;
    std::string message = what + ": the capture log is not the one expected:";
    for (const auto& line : lines) message += " [" + line + "]";
    throw std::runtime_error(message);
}

// The last line of a pair capture and of a one-camera capture. A calibration shot ends in the calibration and writes no such line.
constexpr std::string_view kLoanFinishConfirmed = "stage=finish camera_side=* close_unconfirmed=0";
constexpr std::string_view kLoanFinishUnconfirmed = "stage=finish camera_side=* close_unconfirmed=1";

std::vector<std::string_view> WithFinish(std::vector<std::string_view> lines, LoanWay way, std::string_view finish = kLoanFinishConfirmed) {
    if (!IsCalibrationWay(way)) lines.push_back(finish);
    return lines;
}

// The worker of a capture as the job holds it. Its copy can be made to fail: the session copies the worker of the job when it launches
// it, so a copy that throws is a worker that cannot be launched.
class LoanWorkerCall {
public:
    LoanWorkerCall(const bool* copy_fails, std::function<WpdAgentStillCaptureCompletion(WpdAgentStillCaptureControl&)> work)
        : copy_fails_(copy_fails), work_(std::move(work)) {}
    LoanWorkerCall(const LoanWorkerCall& other) : copy_fails_(other.copy_fails_), work_(other.work_) {
        if (*copy_fails_) throw std::runtime_error("the worker cannot be launched");
    }
    LoanWorkerCall(LoanWorkerCall&&) = default;
    WpdAgentStillCaptureCompletion operator()(CameraHoldSession&, WpdAgentStillCaptureControl& control) const { return work_(control); }

private:
    const bool* copy_fails_;
    std::function<WpdAgentStillCaptureCompletion(WpdAgentStillCaptureControl&)> work_;
};

struct LoanRigOptions {
    // Which of the five boundaries of the borrowed capture are installed. An Agent borrows only with all five.
    bool hold_begin{true};
    bool hold_cancel{true};
    bool loan_end{true};
    bool loan_abort{true};
    bool closed{true};
    // Whether the job that the freeze gives can take a loan.
    bool job_lends{true};
    // Whether the session has the recalibration (the two calibration shots need it).
    bool calibration{false};
};

LoanRigOptions LoanOptionsFor(LoanWay way) {
    LoanRigOptions options;
    options.calibration = IsCalibrationWay(way);
    return options;
}

// What the script of stage 2 answers while the hold is waited for: the workers are paused with Live View on; not yet; the hold ended
// without a loan and stage 2 began the stop and close of before in its place (a worker did not pause in time, or Live View was off on a
// body); Live View ended by itself.
enum class HoldAnswer { held, waiting, gives_up, live_ends };

class LoanRig {
    // The storage and its root come first, so that they outlive the session that uses them.
    Sandbox sandbox_;
    records::TrustedRecordRoot root_;
    enum class Phase { none, holding, lent, closing };
    LoanRigOptions options_;
    Phase phase_{Phase::none};
    bool launch_refused_{false};

public:
    explicit LoanRig(LoanRigOptions options = {}) : root_(records::TrustedRecordRoot::ForKnownFolder()), options_(options) {
        live.capture_transitions = true;
        WpdAgentStage3Boundaries<FakeStage2> boundaries{root_, [] { return kRegistration; }};
        boundaries.capture_log = [this](std::string_view line) { lines.emplace_back(line); };
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.capture_ready = [](FakeStage2&) { return true; };
        boundaries.capture_ready_one_camera = [](FakeStage2&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.freeze_capture = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t) { return std::optional{Job(id.Str(), LoanWay::pair)}; };
        boundaries.freeze_one_camera = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t, int) { return std::optional{Job(id.Str(), LoanWay::one_camera)}; };
        if (options.calibration) {
            boundaries.freeze_calibration_capture = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>&,
                std::string_view, WpdAgentStillClock::time_point, std::uint32_t, WpdAgentCapturePurpose purpose) {
                return std::optional{Job(id.Str(), purpose == WpdAgentCapturePurpose::calibration_mat ? LoanWay::mat : LoanWay::drawing)};
            };
            // The made-up calibration of the tests above, which also begins the shot of the drawing here.
            auto boundary = probe.Boundary();
            auto press_of_probe = boundary.press;
            boundary.press = [this, press_of_probe](const WpdAgentV3Request& request, const WpdAgentRecalibrationSessionFacts& facts,
                                 const WpdAgentRecalibrationBeginShot& begin_shot) {
                if (request.recalibration_action != WpdAgentV3RecalibrationAction::ShootDrawing)
                    return press_of_probe(request, facts, begin_shot);
                probe.actions.push_back(request.recalibration_action);
                probe.shot_refusal = begin_shot(WpdAgentCapturePurpose::calibration_drawing);
                WpdAgentRecalibrationPressEnd end;
                end.refusal = probe.shot_refusal;
                return end;
            };
            boundaries.recalibration = std::move(boundary);
        }
        boundaries.before_capture_restart = [this] { ++restarts; };
        if (options.hold_begin) {
            boundaries.capture_hold_begin = [this](FakeStage2&) -> bool {
                ++begins;
                if (begin_throws) throw std::runtime_error("do-not-return-this-path");
                if (!begin_possible) return false;
                phase_ = Phase::holding;
                return true;
            };
        }
        if (options.hold_cancel) {
            boundaries.capture_hold_cancel = [this](FakeStage2&) {
                ++cancels;
                phase_ = Phase::closing;
                BeginStop();
            };
        }
        if (options.loan_end) {
            boundaries.capture_loan_end = [this](FakeStage2&, bool resume) -> bool {
                ++loan_ends;
                resume_words.push_back(resume);
                if (lent.load()) ++loan_ends_while_lent;
                if (loan_end_throws) throw std::runtime_error("do-not-return-this-path");
                phase_ = Phase::closing;
                BeginStop();
                return false;
            };
        }
        if (options.loan_abort) {
            boundaries.capture_loan_abort = [this](FakeStage2&) {
                ++aborts;
                if (abort_throws) throw std::runtime_error("do-not-return-this-path");
                phase_ = Phase::none;
                BeginStop();
            };
        }
        if (options.closed) boundaries.capture_closed = [this](FakeStage2&) { return Closed(); };
        session.emplace(boundaries, live);
        dispatcher.emplace(*session, 1, [] { return true; });
        const auto initial = State(*dispatcher);
        Check(SendPress(*dispatcher, Press::ReleaseCameraHold, initial.holds.front().hold_serial, ++sequence).success,
            "the synthetic root is acknowledged before the capture");
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
    }
    // A worker that still waits at a gate is let go before the session is destroyed.
    ~LoanRig() {
        transaction_gate.store(true);
        compose_gate.store(true);
    }
    LoanRig(const LoanRig&) = delete;
    LoanRig& operator=(const LoanRig&) = delete;

    // The press of a capture of this way, from a Live View that runs; the answer of the press. The log starts anew with it.
    WpdAgentV3Response Begin(LoanWay way) {
        if (IsCalibrationWay(way)) {
            if (!probe.open) {
                Check(SendRecalibrationPress(*dispatcher, WpdAgentV3RecalibrationAction::Open, 0, ++sequence).success,
                    "the calibration opens");
            }
            probe.ended.reset();
            probe.ended_rows.clear();
        }
        lines.clear();
        worker_composing.store(false);
        switch (way) {
        case LoanWay::pair: return SendPress(*dispatcher, Press::CapturePair, 0, ++sequence);
        case LoanWay::one_camera: return SendPress(*dispatcher, Press::CaptureOne, 0, ++sequence, kAliases.front());
        case LoanWay::mat: return SendRecalibrationPress(*dispatcher, WpdAgentV3RecalibrationAction::ShootMat, 8, ++sequence);
        case LoanWay::drawing: return SendRecalibrationPress(*dispatcher, WpdAgentV3RecalibrationAction::ShootDrawing, 8, ++sequence);
        }
        throw std::logic_error("unknown way of a capture");
    }

    void Tick() { dispatcher->Tick(); }

    void TickUntil(const std::function<bool()>& done, const std::string& what) {
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{5}; WpdAgentStillClock::now() < end;) {
            dispatcher->Tick();
            if (done()) return;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error(what + ": it did not come");
    }

    // The tick of the session itself, with no dispatcher around it: a throw that leaves it fails the test.
    void TickSessionUntil(const std::function<bool()>& done, const std::string& what) {
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{5}; WpdAgentStillClock::now() < end;) {
            bool threw = false;
            try { session->Tick(); } catch (...) { threw = true; }
            Check(!threw, what + ": a throw left the tick of the session");
            if (done()) return;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error(what + ": it did not come");
    }

    // Whether the capture of this way has ended: its result is shown, or (a calibration shot) its end has reached the calibration.
    bool Ended(LoanWay way) {
        if (IsCalibrationWay(way)) return probe.ended.has_value();
        return State(*dispatcher).capture.status == WpdAgentV3CaptureStatus::Ended;
    }

    // Lets the close of Live View finish and ticks until the capture has ended. The capture of the state then.
    WpdAgentV3Capture Settle(LoanWay way, const std::string& what) {
        live.finish_live_close = true;
        TickUntil([&] { return Ended(way); }, what + ": the capture ends");
        return State(*dispatcher).capture;
    }

    std::vector<WpdAgentV3Row> ResultRows() {
        const auto capture = State(*dispatcher).capture;
        Check(capture.status == WpdAgentV3CaptureStatus::Ended && capture.result.has_value(), "the capture shows its result");
        return capture.result->rows;
    }

    // A stop of the capture that arrives while the session is inside a boundary (the wait or the lend): the press of the session itself,
    // which only marks the capture. Whether it was taken is kept for the test (a check that throws here would be swallowed).
    void StopFromInside() {
        WpdAgentV3Request request;
        request.request_id = "test-press";
        request.operation = WpdAgentV3Operation::Press;
        request.press = Press::StopLive;
        inside_stop_taken = !session->Press(request).has_value();
    }

    // Live View runs again: by the start after the capture, or else by a press of StartLive that must be taken (no close is left
    // unconfirmed and no worker is left paused).
    void MakeLive(const std::string& what) {
        if (live.camera == WpdAgentCameraState::Live) return;
        Check(SendPress(*dispatcher, Press::StartLive, 0, ++sequence).success && live.camera == WpdAgentCameraState::Live,
            what + ": Live View can be started again by hand");
    }

    // ---- what a test sets ----
    FakeLive live;
    RecalibrationProbe probe;
    HoldAnswer answer{HoldAnswer::held};
    bool begin_possible{true};
    bool take_lends{true};
    bool begin_throws{false}, closed_throws{false}, take_throws{false}, loan_end_throws{false}, abort_throws{false};
    // The close after a hold or a loan is answered as failed, or as a Live View that had ended by itself.
    bool close_fails{false};
    bool close_live_ended{false};
    // The worker cannot be launched after the lend.
    bool launch_fails{false};
    // The worker marks a fault of a borrowed session; it does not say that its camera transaction is over.
    bool worker_fault{false};
    bool says_transaction_ended{true};
    // The worker waits here before its camera transaction is over, and before it ends (where a pair capture composes).
    std::atomic<bool> transaction_gate{true};
    std::atomic<bool> compose_gate{true};
    // How long the worker still takes to end after its second gate (a worker that is told to end does not end at once).
    std::chrono::milliseconds end_delay{0};
    // Called once, inside the wait right before it answers Held, and inside the lend right before it answers true.
    std::function<void()> on_held;
    std::function<void()> on_take;
    // The completion of the worker for the run; without it, a capture of the way that handed its shutters over.
    std::function<WpdAgentStillCaptureCompletion(const std::string&)> script;

    // ---- what a test reads ----
    unsigned begins{}, cancels{}, loan_ends{}, aborts{}, takes{}, returns{}, finishes{}, restarts{};
    unsigned closed_polls{}, polls_while_lent{}, loan_ends_while_lent{};
    std::vector<bool> resume_words;
    std::atomic<unsigned> workers{}, workers_done{};
    std::atomic<bool> lent{false};
    std::atomic<bool> worker_composing{false};
    // What the last worker saw when it started: whether the sessions were lent, the state of the made-up cameras, a stop of the capture.
    std::atomic<int> worker_saw_lent{-1};
    std::atomic<int> worker_saw_live{-1};
    std::atomic<bool> worker_saw_stop{false};
    bool inside_stop_taken{false};
    std::vector<std::string> lines;
    unsigned sequence{100};

    std::optional<Session> session;
    std::optional<Dispatcher> dispatcher;

    // A capture of the way that handed its shutters over and saved what it took.
    static WpdAgentStillCaptureCompletion Sent(const std::string& run, LoanWay way) {
        if (way == LoanWay::one_camera) return OneCameraCompletionOf(OneCameraEnd{})(run);
        auto completion = PairCompletionOf(run);
        if (IsCalibrationWay(way)) {
            completion.calibration.emplace();
            completion.calibration->purpose =
                way == LoanWay::mat ? WpdAgentCapturePurpose::calibration_mat : WpdAgentCapturePurpose::calibration_drawing;
            completion.calibration->end = WpdAgentCalibrationShotEnd::complete;
        }
        return completion;
    }

    // A capture of the way that handed no shutter over.
    static WpdAgentStillCaptureCompletion NotSent(const std::string& run, LoanWay way) {
        WpdAgentStillCaptureCompletion completion;
        completion.result.run_id = run;
        completion.result.choices = {WpdAgentV3Choice::Retake};
        completion.result.rows = RowsOf(capture_stage_text::DescribeResult(capture_stage_text::ResultReason::StoppedBeforeCapture));
        if (way == LoanWay::one_camera) completion.one_camera = WpdAgentOneCameraShot{0, WpdAgentOneCameraEnd::not_captured};
        completion.may_restart = true;
        return completion;
    }

private:
    // The stop of Live View as stage 2 begins it: the cameras stop, and the close is over once the test lets it finish.
    void BeginStop() {
        if (live.camera != WpdAgentCameraState::Live) return;
        ++live.stop_count;
        live.camera = WpdAgentCameraState::Stopping;
        live.start_allowed = false;
    }

    WpdAgentCaptureCloseProgress Closed() {
        using Progress = WpdAgentCaptureCloseProgress;
        ++closed_polls;
        if (closed_throws) throw std::runtime_error("do-not-return-this-path");
        if (phase_ == Phase::holding) {
            if (answer == HoldAnswer::waiting) return Progress::Waiting;
            if (answer == HoldAnswer::held) {
                if (on_held) {
                    const auto hook = std::move(on_held);
                    on_held = nullptr;
                    hook();
                }
                return Progress::Held;
            }
            if (answer == HoldAnswer::live_ends) {
                phase_ = Phase::none;
                live.camera = WpdAgentCameraState::Stopped;
                live.start_allowed = true;
                return Progress::LiveEnded;
            }
            phase_ = Phase::closing;
            BeginStop();
        }
        if (phase_ == Phase::lent) {
            // Between the lend and the end of the loan stage 2 still answers the hold.
            ++polls_while_lent;
            return Progress::Held;
        }
        if (close_fails) return Progress::Failed;
        if (close_live_ended) return Progress::LiveEnded;
        return live.camera == WpdAgentCameraState::Stopped ? Progress::Closed : Progress::Waiting;
    }

    static void WaitAt(const std::atomic<bool>& gate, const WpdAgentStillCaptureControl& control) {
        const auto limit = WpdAgentStillClock::now() + std::chrono::seconds{10};
        while (!gate.load() && !control.ending.load() && WpdAgentStillClock::now() < limit)
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }

    // The worker of a capture. It notes what it starts with, runs its camera transaction (the first gate), gives the sessions back and
    // says so, and ends after the second gate.
    WpdAgentStillCaptureCompletion Work(const std::string& run, LoanWay way, WpdAgentStillCaptureControl& control) {
        worker_saw_lent.store(lent.load() ? 1 : 0);
        worker_saw_live.store(static_cast<int>(live.camera));
        const bool stopped = control.stop_requested.load() || control.ending.load();
        worker_saw_stop.store(stopped);
        ++workers;
        if (worker_fault) control.live_fault[0].store(true);
        WaitAt(transaction_gate, control);
        if (lent.exchange(false) && says_transaction_ended) control.transaction_ended.store(true);
        if (way == LoanWay::pair) control.stage.store(WpdAgentV3CaptureStatus::Composing);
        worker_composing.store(true);
        WaitAt(compose_gate, control);
        if (end_delay.count() > 0) std::this_thread::sleep_for(end_delay);
        auto completion = stopped ? NotSent(run, way) : script ? script(run) : Sent(run, way);
        ++workers_done;
        return completion;
    }

    WpdAgentStillCaptureJob Job(std::string run, LoanWay way) {
        WpdAgentStillCaptureJob job;
        job.run = LoanWorkerCall{&launch_refused_,
            [this, run, way](WpdAgentStillCaptureControl& control) { return Work(run, way, control); }};
        job.finish = [this](const WpdAgentStillCaptureCompletion&) { ++finishes; };
        if (options_.job_lends) {
            job.take_loan = [this]() -> bool {
                ++takes;
                if (take_throws) throw std::runtime_error("do-not-return-this-path");
                if (!take_lends) return false;
                lent.store(true);
                phase_ = Phase::lent;
                launch_refused_ = launch_fails;
                if (on_take) {
                    const auto hook = std::move(on_take);
                    on_take = nullptr;
                    hook();
                }
                return true;
            };
            job.return_loan = [this] {
                ++returns;
                lent.store(false);
                launch_refused_ = false;
            };
        }
        return job;
    }
};

// The rows that say that the capture was taken with Live View stopped first, where the session leaves them for the way: in the result
// of a pair capture or of a one-camera capture, and in the rows that it hands to the calibration with the end of a shot.
void CheckClosedWayRow(LoanRig& rig, LoanWay way, bool expected, const std::string& what) {
    const auto rows = IsCalibrationWay(way) ? rig.probe.ended_rows : rig.ResultRows();
    const auto count = RowsOfKind(rows, "liveClosedCapture");
    if (!expected) {
        Check(count == 0U, what + ": no row says that Live View was stopped first");
        return;
    }
    const auto place = PlaceOfKind(rows, "liveClosedCapture");
    Check(count == 1U && place >= 0 && rows[static_cast<std::size_t>(place)].text == ClosedWayText(way),
        what + ": the result says once, in the sentence of its kind of capture, that Live View was stopped first");
}

// The next press after what a test looked at is taken and borrows the sessions: no hold was left open, nothing is latched, and the
// process did not fall back to the way of before.
void CheckNextCaptureBorrows(LoanRig& rig, LoanWay way, const std::string& what) {
    rig.answer = HoldAnswer::held;
    rig.begin_possible = true;
    rig.take_lends = true;
    rig.launch_fails = false;
    rig.says_transaction_ended = true;
    rig.on_held = nullptr;
    rig.on_take = nullptr;
    rig.script = nullptr;
    rig.MakeLive(what);
    const auto takes = rig.takes;
    const auto workers = rig.workers.load();
    Check(rig.Begin(way).success, what + ": the next press is taken");
    rig.Settle(way, what + ", the next capture");
    Check(rig.takes == takes + 1 && rig.workers.load() == workers + 1 && rig.worker_saw_lent.load() == 1 &&
        HasLogLine(rig.lines, "stage=live_loan way=borrowed hold_ms=# d1a2_before=1"),
        what + ": the next capture borrows the sessions");
    CheckClosedWayRow(rig, way, false, what + ", the next capture");
}

// F01/F02 of the borrowed way and T6 in its stage 1 form, for every kind of capture: the press stops nothing; the sessions are lent
// only when the workers are paused; nothing is asked of stage 2 while the camera transaction runs; the stop and close of Live View
// begins when the transaction is over, while the worker still composes; the capture ends when both the worker and that close are over,
// and then has the tail of every capture.
void BorrowedCapture(LoanWay way) {
    const auto what = LoanWayName(way) + " that borrows the sessions";
    LoanRig rig(LoanOptionsFor(way));
    rig.answer = HoldAnswer::waiting;
    rig.transaction_gate.store(false);
    rig.compose_gate.store(false);
    Check(rig.Begin(way).success, what + ": the press is taken");
    Check(rig.begins == 1 && rig.takes == 0 && rig.live.stop_count == 0 && rig.live.camera == WpdAgentCameraState::Live,
        what + ": the press asks the workers to pause and stops nothing");
    {
        const auto capture = State(*rig.dispatcher).capture;
        Check(capture.status == WpdAgentV3CaptureStatus::StoppingLive && capture.rows.size() == 1 &&
            capture.rows.front().kind == "progress" && capture.rows.front().text == "映像を一時止めて、撮影の準備をしています",
            what + ": while the hold is waited for, the status is the one of before and the row says the hold");
    }
    for (int tick = 0; tick < 3; ++tick) rig.Tick();
    Check(rig.takes == 0 && rig.workers.load() == 0 && rig.live.stop_count == 0 && rig.closed_polls >= 3,
        what + ": nothing is lent and no worker runs before the workers are paused");
    if (way == LoanWay::pair) Refused(SendPress(*rig.dispatcher, Press::CapturePair, 0, ++rig.sequence), Code::CaptureRunning);

    rig.answer = HoldAnswer::held;
    rig.Tick();
    Check(rig.takes == 1 && rig.live.stop_count == 0 && rig.live.camera == WpdAgentCameraState::Live,
        what + ": the sessions are lent with Live View on, and nothing is stopped");
    rig.TickUntil([&] { return rig.workers.load() == 1; }, what + ": the worker starts");
    Check(rig.worker_saw_lent.load() == 1 && rig.worker_saw_live.load() == static_cast<int>(WpdAgentCameraState::Live),
        what + ": the worker starts with the sessions lent and Live View on");
    for (int tick = 0; tick < 3; ++tick) rig.Tick();
    Check(rig.loan_ends == 0 && rig.polls_while_lent == 0 && rig.live.stop_count == 0,
        what + ": while the camera transaction runs, the loan is not ended and stage 2 is not asked");
    {
        const auto capture = State(*rig.dispatcher).capture;
        Check(capture.status == WpdAgentV3CaptureStatus::Capturing && capture.rows.size() == 1 &&
            capture.rows.front().text == (way == LoanWay::one_camera ? "1 台に撮影を送っています" : "2 台に撮影を送っています"),
            what + ": while the worker has the sessions, the capture says what it says on the way of before");
    }

    rig.transaction_gate.store(true);
    rig.TickUntil([&] { return rig.loan_ends == 1 && rig.worker_composing.load(); }, what + ": the loan is ended after the transaction");
    Check(rig.workers_done.load() == 0 && rig.finishes == 0 && rig.live.stop_count == 1 && rig.resume_words == std::vector<bool>{false} &&
        rig.loan_ends_while_lent == 0,
        what + ": the stop and close begins once, with no resume, when the sessions are back and while the worker still runs");
    rig.live.finish_live_close = true;
    for (int tick = 0; tick < 3; ++tick) rig.Tick();
    Check(HasLogLine(rig.lines, "stage=live_close_after outcome=confirmed") && rig.finishes == 0 && rig.live.start_count == 0 &&
        !rig.Ended(way),
        what + ": a close that is confirmed while the worker still runs neither ends the capture nor starts Live View");

    rig.compose_gate.store(true);
    rig.TickUntil([&] { return rig.Ended(way); }, what + ": the capture ends");
    CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
        "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
        "stage=live_loan outcome=closing reason=transaction_ended", "stage=live_close_after outcome=confirmed"}, way), what);
    Check(rig.finishes == 1 && rig.workers.load() == 1 && rig.loan_ends == 1 && rig.live.stop_count == 1 && rig.cancels == 0 &&
        rig.aborts == 0 && rig.returns == 0 && rig.polls_while_lent == 0,
        what + ": one worker, one end of the loan, one stop; no hold is withdrawn or aborted, and the host gives nothing back itself");
    if (IsCalibrationWay(way)) {
        Check(rig.probe.ended->end == WpdAgentCalibrationShotEnd::complete && rig.restarts == 0 && rig.live.start_count == 0,
            what + ": the shot reaches the calibration as it ended, and Live View is started only on the calibration's word");
    } else {
        Check(rig.restarts == 1 && rig.live.start_count == 1, what + ": Live View is started once after the capture, as after every capture");
    }
    CheckClosedWayRow(rig, way, false, what);
}

void TestBorrowedCaptureOfEveryKind() {
    for (const auto way : kLoanWays) BorrowedCapture(way);
}

// A worker that ends before the close after its loan is confirmed: the loan is ended because the worker ended, the capture waits for
// the close and says that Live View is being stopped, and only then shows its result and starts Live View.
void TestLoanCloseIsWaitedForAfterTheWorker() {
    const std::string what = "a borrowed capture whose worker ends before the close";
    LoanRig rig;
    rig.says_transaction_ended = false;
    Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
    rig.TickUntil([&] { return rig.workers_done.load() == 1 && rig.loan_ends == 1; }, what + ": the loan is ended when the worker has ended");
    for (int tick = 0; tick < 3; ++tick) rig.Tick();
    const auto waiting = State(*rig.dispatcher).capture;
    Check(waiting.status != WpdAgentV3CaptureStatus::Ended && !waiting.result && waiting.rows.size() == 1 &&
        waiting.rows.front().text == "ライブを止めています" && rig.finishes == 0 && rig.live.start_count == 0 && rig.live.stop_count == 1,
        what + ": the result waits for the close, and the row says that Live View is being stopped");
    const auto capture = rig.Settle(LoanWay::pair, what);
    CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested", "stage=live_hold outcome=held hold_ms=#",
        "stage=live_loan way=borrowed hold_ms=# d1a2_before=1", "stage=live_loan outcome=closing reason=worker_ended",
        "stage=live_close_after outcome=confirmed", kLoanFinishConfirmed}, what);
    Check(capture.result && capture.result->images.size() == 2 && rig.finishes == 1 && rig.restarts == 1 && rig.live.start_count == 1 &&
        rig.loan_ends == 1,
        what + ": the result of the worker is kept and Live View is started once");
}

// A stop that is pressed when the worker has ended and only the close after the loan is waited for has nothing left to stop: the press
// is not offered and is refused, and the capture ends exactly as it does without the press, the start of Live View after it included.
// (A one-camera capture: its worker never says that it composes, so only the ended worker can refuse the stop.)
void TestStopIsRefusedWhileOnlyTheLoanCloseIsWaitedFor() {
    const std::string what = "a stop while only the close after the loan is waited for";
    LoanRig rig;
    rig.says_transaction_ended = false;
    Check(rig.Begin(LoanWay::one_camera).success, what + ": the press is taken");
    rig.TickUntil([&] { return rig.workers_done.load() == 1 && rig.loan_ends == 1; }, what + ": the loan is ended when the worker has ended");
    for (int tick = 0; tick < 3; ++tick) rig.Tick();
    {
        const auto state = State(*rig.dispatcher);
        const auto stop = std::ranges::find(state.presses, Press::StopLive, &WpdAgentV3PressStatus::press);
        Check(state.capture.status != WpdAgentV3CaptureStatus::Ended && !state.capture.result && rig.finishes == 0 &&
            stop != state.presses.end() && !stop->allowed,
            what + ": the capture waits for the close and does not offer the stop");
    }
    Refused(SendPress(*rig.dispatcher, Press::StopLive, 0, ++rig.sequence), Code::LiveNotRunning);
    const auto capture = rig.Settle(LoanWay::one_camera, what);
    CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested", "stage=live_hold outcome=held hold_ms=#",
        "stage=live_loan way=borrowed hold_ms=# d1a2_before=1", "stage=live_loan outcome=closing reason=worker_ended",
        "stage=live_close_after outcome=confirmed", kLoanFinishConfirmed}, what);
    Check(capture.result && rig.finishes == 1 && rig.restarts == 1 && rig.live.start_count == 1 && rig.live.stop_count == 1 &&
        rig.loan_ends == 1 && rig.cancels == 0 && rig.aborts == 0,
        what + ": the result of the worker is kept and Live View is started once, as without the press");
}

// T6 in its stage 1 form: however a capture that borrowed ends, its loan is ended once by the stop and close of Live View (never by a
// resume), and after that the capture has the tail of every capture. A fault of a borrowed session, a close that is not confirmed and a
// Live View that had ended by itself make every later capture of the process stop Live View first; only the close that is not
// confirmed latches, and it keeps the result.
void TestLoanEndsByStopAndCloseOnEveryEnd() {
    const std::string finish_complete = "stage=finish camera_side=" + std::string(WpdAgentV3CameraSideName(WpdAgentV3CameraSide::Complete)) +
        " result=" + std::string(WpdAgentV3ResultKindName(WpdAgentV3ResultKind::OriginalsOnly)) + " close_unconfirmed=";
    {
        const std::string what = "a borrowed capture whose end does not permit a start of Live View";
        LoanRig rig;
        rig.script = [](const std::string& run) {
            auto completion = PairCompletionOf(run);
            completion.may_restart = false;
            return completion;
        };
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        const auto capture = rig.Settle(LoanWay::pair, what);
        Check(HasLogLine(rig.lines, "stage=live_close_after outcome=confirmed") && rig.loan_ends == 1 && rig.live.stop_count == 1 &&
            rig.resume_words == std::vector<bool>{false} && rig.aborts == 0 && rig.cancels == 0,
            what + ": the loan is ended once by the stop and close");
        Check(capture.result && capture.result->images.size() == 2 && rig.restarts == 0 && rig.live.start_count == 0,
            what + ": the result is the worker's, and Live View is not started after a capture that does not permit it");
        CheckNextCaptureBorrows(rig, LoanWay::pair, what);
    }
    {
        const std::string what = "a borrowed capture that sent no shutter";
        LoanRig rig;
        rig.script = [](const std::string& run) { return LoanRig::NotSent(run, LoanWay::pair); };
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        const auto capture = rig.Settle(LoanWay::pair, what);
        Check(HasLogLine(rig.lines, "stage=live_close_after outcome=confirmed") && rig.loan_ends == 1 && rig.live.stop_count == 1 &&
            rig.resume_words == std::vector<bool>{false},
            what + ": the loan is ended once by the stop and close, also when no shutter was sent");
        Check(capture.result && capture.result->camera_side == WpdAgentV3CameraSide::NotSent && rig.restarts == 1 && rig.live.start_count == 1,
            what + ": Live View is started once after it, as after every capture that permits it");
        CheckClosedWayRow(rig, LoanWay::pair, false, what);
    }
    {
        const std::string what = "a borrowed capture with a fault on a borrowed session";
        LoanRig rig;
        rig.worker_fault = true;
        rig.says_transaction_ended = false;
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        const auto capture = rig.Settle(LoanWay::pair, what);
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=live_loan outcome=fallback_set reason=fault", "stage=live_loan outcome=closing reason=worker_ended",
            "stage=live_close_after outcome=confirmed", kLoanFinishConfirmed}, what);
        Check(capture.result && capture.result->images.size() == 2 && rig.loan_ends == 1 && rig.live.stop_count == 1 && rig.restarts == 1,
            what + ": the result is kept, the loan is ended by the stop and close, and Live View is started");
        // From here the process takes every capture with Live View stopped first, and says so.
        rig.worker_fault = false;
        const auto begins = rig.begins;
        Check(rig.Begin(LoanWay::pair).success, what + ": the next press is taken");
        rig.Settle(LoanWay::pair, what + ", the next capture");
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_loan way=closed_fallback reason=process_fallback",
            "stage=live_stop outcome=requested", "stage=live_close outcome=confirmed", kLoanFinishConfirmed},
            what + ", the next capture");
        Check(rig.begins == begins && rig.takes == 1, what + ": after the fault no hold is asked for again");
        CheckClosedWayRow(rig, LoanWay::pair, true, what + ", the next capture");
    }
    {
        const std::string what = "a borrowed capture whose close is not confirmed";
        LoanRig rig;
        rig.close_fails = true;
        rig.says_transaction_ended = false;
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        const auto capture = rig.Settle(LoanWay::pair, what);
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=live_loan outcome=closing reason=worker_ended", "stage=live_loan outcome=fallback_set reason=close_unconfirmed",
            "stage=live_close_after outcome=failed", kLoanFinishUnconfirmed}, what);
        Check(rig.lines.back() == "capture_pair " + finish_complete + "1" && capture.result &&
            capture.result->camera_side == WpdAgentV3CameraSide::Complete && capture.result->images.size() == 2,
            what + ": the result of the worker is kept");
        Check(rig.restarts == 0 && rig.live.start_count == 0 &&
            SendPress(*rig.dispatcher, Press::StartLive, 0, ++rig.sequence).result_code == "AgentFailure" && !rig.dispatcher->Shutdown(),
            what + ": Live View is not started, by itself or by hand, and the shutdown is reported as unsafe");
    }
    {
        const std::string what = "a borrowed capture after which Live View had ended by itself";
        LoanRig rig;
        rig.close_live_ended = true;
        rig.says_transaction_ended = false;
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        const auto capture = rig.Settle(LoanWay::pair, what);
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=live_loan outcome=closing reason=worker_ended", "stage=live_loan outcome=fallback_set reason=live_ended",
            "stage=live_close_after outcome=live_ended", kLoanFinishConfirmed}, what);
        Check(capture.result && capture.result->images.size() == 2 && rig.restarts == 0 && rig.live.start_count == 0,
            what + ": the result is kept and Live View is not started by the capture");
        // Nothing is latched: Live View can be started by hand, and the next capture stops it first.
        rig.close_live_ended = false;
        rig.Tick();
        rig.MakeLive(what);
        Check(rig.Begin(LoanWay::pair).success, what + ": the next press is taken");
        rig.Settle(LoanWay::pair, what + ", the next capture");
        Check(HasLogLine(rig.lines, "stage=live_loan way=closed_fallback reason=process_fallback") && rig.begins == 1,
            what + ": the next capture is taken with Live View stopped first");
    }
}

// T7: a capture that cannot borrow is taken with Live View stopped and closed first, in the same press, and says so in its result.
enum class ClosedReason { not_held, not_lent, hold_refused, no_loan, process_fallback };

void ClosedWayCapture(LoanWay way, ClosedReason reason) {
    const char* word = reason == ClosedReason::not_held ? "not_held" : reason == ClosedReason::not_lent ? "not_lent" :
        reason == ClosedReason::hold_refused ? "hold_refused" : reason == ClosedReason::no_loan ? "no_loan" : "process_fallback";
    const auto what = LoanWayName(way) + " taken with Live View closed (" + word + ")";
    auto options = LoanOptionsFor(way);
    if (reason == ClosedReason::no_loan) options.job_lends = false;
    LoanRig rig(options);
    switch (reason) {
    case ClosedReason::not_held: rig.answer = HoldAnswer::gives_up; break;
    case ClosedReason::not_lent: rig.take_lends = false; break;
    case ClosedReason::hold_refused: rig.begin_possible = false; break;
    case ClosedReason::no_loan: break;
    case ClosedReason::process_fallback:
        // A capture before, of the same kind, on which a borrowed session had a fault.
        rig.worker_fault = true;
        Check(rig.Begin(way).success, what + ": the press of the capture before is taken");
        rig.Settle(way, what + ", the capture before");
        Check(HasLogLine(rig.lines, "stage=live_loan outcome=fallback_set reason=fault"), what + ": the capture before sets the fallback");
        rig.worker_fault = false;
        rig.MakeLive(what);
        break;
    }
    const auto begins = rig.begins;
    const auto takes = rig.takes;
    const auto loan_ends = rig.loan_ends;
    const auto stops = rig.live.stop_count;
    const auto workers = rig.workers.load();
    Check(rig.Begin(way).success, what + ": the press is taken, never refused");
    rig.Settle(way, what);
    switch (reason) {
    case ClosedReason::not_held:
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_loan way=closed_fallback reason=not_held hold_ms=#", "stage=live_close outcome=confirmed"}, way), what);
        Check(rig.begins == begins + 1 && rig.takes == takes && rig.loan_ends == loan_ends,
            what + ": the hold was asked, nothing was lent, and stage 2 began the stop itself");
        break;
    case ClosedReason::not_lent:
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=closed_fallback reason=not_lent hold_ms=# d1a2_before=1",
            "stage=live_close outcome=confirmed"}, way), what);
        Check(rig.begins == begins + 1 && rig.takes == takes + 1 && rig.loan_ends == loan_ends + 1 && rig.loan_ends_while_lent == 0,
            what + ": the hold was answered, the lend was refused, and the hold was ended by the stop and close");
        break;
    case ClosedReason::hold_refused:
    case ClosedReason::no_loan:
    case ClosedReason::process_fallback: {
        const std::string fallback = std::string("stage=live_loan way=closed_fallback reason=") + word;
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", fallback, "stage=live_stop outcome=requested",
            "stage=live_close outcome=confirmed"}, way), what);
        Check(rig.begins == begins + (reason == ClosedReason::hold_refused ? 1U : 0U) && rig.takes == takes && rig.loan_ends == loan_ends,
            what + ": nothing was lent, and the press stopped Live View as before");
        break;
    }
    }
    Check(rig.workers.load() == workers + 1 && rig.worker_saw_lent.load() == 0 &&
        rig.worker_saw_live.load() == static_cast<int>(WpdAgentCameraState::Stopped) && rig.live.stop_count == stops + 1 &&
        rig.cancels == 0 && rig.aborts == 0 && !rig.lent.load(),
        what + ": Live View was stopped once, and the worker started with nothing lent after the close was confirmed");
    CheckClosedWayRow(rig, way, true, what);
    if (!IsCalibrationWay(way)) {
        Check(rig.live.camera == WpdAgentCameraState::Live && rig.live.start_count >= 1,
            what + ": Live View is started after the capture, as after every capture (nothing is latched)");
    }
    // A process that fell back stays so, and a job that cannot lend cannot lend the next time either.
    if (reason == ClosedReason::process_fallback || reason == ClosedReason::no_loan) return;
    // The way of before in one press is no fallback of the process: the next capture borrows again.
    CheckNextCaptureBorrows(rig, way, what);
}

void TestClosedWayInTheSamePress() {
    for (const auto way : kLoanWays) {
        for (const auto reason : {ClosedReason::not_held, ClosedReason::not_lent, ClosedReason::hold_refused, ClosedReason::no_loan,
                 ClosedReason::process_fallback})
            ClosedWayCapture(way, reason);
    }
    {
        // The row is for a capture that handed a shutter over: one that sent nothing says nothing of the way it was taken.
        const std::string what = "a capture on the way of before that sent no shutter";
        LoanRig rig;
        rig.begin_possible = false;
        rig.script = [](const std::string& run) { return LoanRig::NotSent(run, LoanWay::pair); };
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.Settle(LoanWay::pair, what);
        Check(HasLogLine(rig.lines, "stage=live_loan way=closed_fallback reason=hold_refused"), what + ": it was taken the way of before");
        CheckClosedWayRow(rig, LoanWay::pair, false, what);
    }
    {
        // A borrowed capture, then one that cannot borrow, then a borrowed one again: each press decides for itself.
        const std::string what = "a capture that cannot borrow between two that can";
        LoanRig rig;
        Check(rig.Begin(LoanWay::pair).success, what + ": the first press is taken");
        rig.Settle(LoanWay::pair, what + ", the first capture");
        Check(rig.takes == 1 && HasLogLine(rig.lines, "stage=live_loan way=borrowed hold_ms=# d1a2_before=1"),
            what + ": the first capture borrows");
        CheckClosedWayRow(rig, LoanWay::pair, false, what + ", the first capture");
        rig.answer = HoldAnswer::gives_up;
        rig.MakeLive(what);
        Check(rig.Begin(LoanWay::pair).success, what + ": the second press is taken");
        rig.Settle(LoanWay::pair, what + ", the second capture");
        Check(rig.takes == 1 && rig.worker_saw_lent.load() == 0 &&
            HasLogLine(rig.lines, "stage=live_loan way=closed_fallback reason=not_held hold_ms=#"),
            what + ": the second capture is taken with Live View closed and nothing lent");
        CheckClosedWayRow(rig, LoanWay::pair, true, what + ", the second capture");
        CheckNextCaptureBorrows(rig, LoanWay::pair, what);
        Check(rig.begins == 3 && rig.takes == 2 && rig.loan_ends == 2 && rig.live.stop_count == 3 && rig.restarts == 3,
            what + ": three holds asked, two loans, one stop and one start for each capture");
    }
}

// The row of a capture taken with Live View stopped first obeys the limit of the rows as the warning of unapproved settings does: it
// stands once, right after the leading rows that are never dropped; a full list gives up its last row that may be dropped, never the
// notice of the hold; a capture that borrowed keeps its rows as the worker gave them.
void TestClosedWayRowObeysTheRowLimit() {
    const std::string_view kind = "liveClosedCapture";
    Check(capture_stage_text::kLiveClosedCaptureRowKind == kind, "the kind of the row is the one of the screen");
    const auto fillers = [](std::size_t count) {
        std::vector<WpdAgentV3Row> rows{{"result", "原画像を保存しました"}};
        for (std::size_t index = 0; index < count; ++index)
            rows.push_back({"reason", "補足の行です（" + std::to_string(index + 1) + "）"});
        rows.push_back({"holdNotice", "撮影の後、カメラの知らせを最後まで読めませんでした。"});
        return rows;
    };
    const auto full = fillers(kWpdAgentV3MaxRows - 2);
    Check(full.size() == kWpdAgentV3MaxRows, "the list of rows of the case is full");
    const auto script = [&full](const std::string& run) {
        auto completion = SavedPairCompletion(run, full);
        completion.may_restart = true;
        return completion;
    };
    {
        const std::string what = "a full result of a capture taken with Live View closed";
        LoanRig rig;
        rig.begin_possible = false;
        rig.script = script;
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.Settle(LoanWay::pair, what);
        const auto rows = rig.ResultRows();
        Check(rows.size() == kWpdAgentV3MaxRows && rows[0].kind == "result" && rows[1].kind == kind && rows[1].text == kClosedWayTextPair &&
            RowsOfKind(rows, kind) == 1U,
            what + ": the list stays at the limit and the row stands once, right after the result row");
        Check(RowsOfKind(rows, "holdNotice") == 1U && rows.back().kind == "holdNotice" &&
            RowsOfKind(rows, "reason") == kWpdAgentV3MaxRows - 3 &&
            std::ranges::none_of(rows, [](const WpdAgentV3Row& row) { return row.text == "補足の行です（14）"; }),
            what + ": the last row that may be dropped gives way, and only it; the notice of the hold stays");
    }
    {
        const std::string what = "a full result of a capture that borrowed";
        LoanRig rig;
        rig.script = script;
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.Settle(LoanWay::pair, what);
        const auto rows = rig.ResultRows();
        Check(RowsOfKind(rows, kind) == 0U && rows.size() == kWpdAgentV3MaxRows &&
            std::ranges::equal(rows, full, [](const WpdAgentV3Row& a, const WpdAgentV3Row& b) { return a.kind == b.kind && a.text == b.text; }),
            what + ": it has no such row and keeps its rows");
    }

    // The helpers of the session alone.
    namespace detail = wpd_agent_v3_session_detail;
    const std::pair<WpdAgentCapturePurpose, const std::string*> forms[] = {
        {WpdAgentCapturePurpose::pair, &kClosedWayTextPair}, {WpdAgentCapturePurpose::one_camera, &kClosedWayTextOneCamera},
        {WpdAgentCapturePurpose::calibration_mat, &kClosedWayTextCalibration},
        {WpdAgentCapturePurpose::calibration_drawing, &kClosedWayTextCalibration}};
    for (const auto& [purpose, sentence] : forms) {
        const auto row = detail::LiveClosedCaptureRow(purpose);
        Check(row.kind == kind && row.text == *sentence, "the row has its kind and the sentence of its kind of capture");
        WpdAgentV3Result result;
        result.rows = {{"result", "原画像を保存しました"}, {"unconfirmed", "未確認"}, {"reason", "補足の行です"}, {"holdNotice", "知らせ"}};
        detail::AddLiveClosedCaptureRow(result, purpose);
        detail::AddLiveClosedCaptureRow(result, purpose);
        Check(result.rows.size() == 5U && RowsOfKind(result.rows, kind) == 1U && result.rows[2].kind == kind && result.rows[2].text == *sentence &&
            result.rows[3].kind == "reason" && result.rows[4].kind == "holdNotice",
            "the row is added once, after the leading rows that are never dropped and before every other row");
    }
    WpdAgentV3Result kept_only;
    kept_only.rows.assign(kWpdAgentV3MaxRows, WpdAgentV3Row{"calibration", "校正の行"});
    kept_only.rows[0] = {"result", "原画像を保存しました"};
    kept_only.rows.back() = {"holdNotice", "知らせ"};
    const auto before = kept_only.rows.size();
    detail::AddLiveClosedCaptureRow(kept_only, WpdAgentCapturePurpose::pair);
    Check(kept_only.rows.size() == before && RowsOfKind(kept_only.rows, kind) == 0U,
        "a full list with nothing that may be dropped gets no row and loses nothing");

    // A version of the composite remade from the saved photos carries the row over, once and unchanged: the photographs are the same.
    Check(detail::IsCarriedCaptureRowKind(kind), "the row is carried to a version remade from the saved photos");
    WpdAgentV3Result shown;
    shown.rows = {{"result", "つないだ画像を保存しました"}, {std::string(kind), kClosedWayTextPair}, {"reason", "補足の行です"}};
    WpdAgentV3Result remade;
    remade.rows = {{"result", "つないだ画像を保存しました"}, {"revision", "2 版"}, {"reason", "作り直しの行です"}};
    detail::CarryCaptureRows(shown, remade);
    detail::CarryCaptureRows(shown, remade);
    Check(remade.rows.size() == 4U && RowsOfKind(remade.rows, kind) == 1U && remade.rows[2].kind == kind &&
        remade.rows[2].text == kClosedWayTextPair && remade.rows[3].kind == "reason",
        "the remade version says the row once, after its leading rows, in the same sentence");
}

// What one capture of an Agent that does not borrow left: its log, the rows it showed and the starts of Live View after it.
struct CaptureOfBeforeSeen {
    std::vector<std::string> lines;
    std::vector<WpdAgentV3Row> rows;
    unsigned restarts{};
};

// T9: an Agent that does not install the five boundaries takes every capture as before: the press stops Live View, the log has the
// lines of before and no other, no hold is asked for, a job that could lend is not asked, and the result has no row of the way. The
// same when any one of the five is missing.
void TestNoBoundaryIsTheCaptureOfBefore() {
    const auto all_missing = [](LoanWay way) {
        auto options = LoanOptionsFor(way);
        options.hold_begin = options.hold_cancel = options.loan_end = options.loan_abort = options.closed = false;
        return options;
    };
    const auto capture_of_before = [](LoanRigOptions options, LoanWay way, const std::string& what) {
        LoanRig rig(options);
        Check(rig.Begin(way).success, what + ": the press is taken");
        const auto pressed = State(*rig.dispatcher).capture;
        Check(rig.live.stop_count == 1 && rig.live.camera == WpdAgentCameraState::Stopping &&
            pressed.status == WpdAgentV3CaptureStatus::StoppingLive && pressed.rows.size() == 1 &&
            pressed.rows.front().text == "ライブを止めています",
            what + ": the press stops Live View and says so");
        rig.Tick();
        Check(rig.workers.load() == 0, what + ": the worker waits for the closed sessions");
        rig.Settle(way, what);
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_stop outcome=requested",
            "stage=live_close outcome=confirmed"}, way), what);
        Check(rig.begins == 0 && rig.cancels == 0 && rig.loan_ends == 0 && rig.aborts == 0 && rig.takes == 0 && rig.returns == 0 &&
            rig.polls_while_lent == 0 && !rig.lent.load(),
            what + ": no hold is asked for, and the job is not asked to take a loan");
        Check(rig.workers.load() == 1 && rig.worker_saw_lent.load() == 0 &&
            rig.worker_saw_live.load() == static_cast<int>(WpdAgentCameraState::Stopped) && rig.live.stop_count == 1 && rig.finishes == 1,
            what + ": one worker, started after the close was confirmed, and one stop");
        CheckClosedWayRow(rig, way, false, what);
        return CaptureOfBeforeSeen{rig.lines, IsCalibrationWay(way) ? rig.probe.ended_rows : rig.ResultRows(), rig.restarts};
    };
    for (const auto way : kLoanWays) {
        const auto name = LoanWayName(way) + " without the boundaries";
        // The reference: no boundary, and a job that cannot lend (the Agent of before).
        auto reference_options = all_missing(way);
        reference_options.job_lends = false;
        const auto reference = capture_of_before(reference_options, way, name);
        Check(reference.restarts == (IsCalibrationWay(way) ? 0U : 1U), name + ": Live View is started after the capture as before");
        const auto same = [&](const LoanRigOptions& options, const std::string& what) {
            const auto seen = capture_of_before(options, way, what);
            Check(seen.lines == reference.lines && SameRows(seen.rows, reference.rows) && seen.restarts == reference.restarts,
                what + ": the log, the rows and the start of Live View are the ones of the Agent of before");
        };
        same(all_missing(way), name + ", with a job that could lend");
        if (way != LoanWay::pair) continue;
        for (int missing = 0; missing < 5; ++missing) {
            auto options = LoanOptionsFor(way);
            (missing == 0 ? options.hold_begin : missing == 1 ? options.hold_cancel : missing == 2 ? options.loan_end :
                missing == 3 ? options.loan_abort : options.closed) = false;
            same(options, name + ", with one of the five boundaries missing (" + std::to_string(missing) + ")");
        }
    }
}

// T11: a stop that comes while the hold is waited for, at the answer Held, or right after the lend and before the worker, and a worker
// that cannot be launched after the lend. Each ends the hold or the loan by the stop and close of Live View (one stop, polled to its
// end), leaves nothing latched and no worker paused, and the next press is taken and borrows again. No shutter is handed over.
enum class StopCase { during_wait, at_held, after_lend, launch_failure };

void StoppedBorrowedCapture(LoanWay way, StopCase stop) {
    const char* word = stop == StopCase::during_wait ? "a stop while the hold is waited for" : stop == StopCase::at_held
        ? "a stop at the answer of the hold" : stop == StopCase::after_lend ? "a stop right after the lend" : "a worker that cannot be launched";
    const auto what = LoanWayName(way) + ", " + word;
    LoanRig rig(LoanOptionsFor(way));
    switch (stop) {
    case StopCase::during_wait: rig.answer = HoldAnswer::waiting; break;
    case StopCase::at_held: rig.on_held = [&rig] { rig.StopFromInside(); }; break;
    case StopCase::after_lend:
        rig.on_take = [&rig] { rig.StopFromInside(); };
        rig.says_transaction_ended = false;
        break;
    case StopCase::launch_failure: rig.launch_fails = true; break;
    }
    Check(rig.Begin(way).success, what + ": the press is taken");
    if (stop == StopCase::during_wait) {
        rig.Tick();
        Check(SendPress(*rig.dispatcher, Press::StopLive, 0, ++rig.sequence).success && rig.cancels == 0,
            what + ": the stop is taken while the hold is waited for");
    }
    rig.Settle(way, what);
    if (stop == StopCase::at_held || stop == StopCase::after_lend)
        Check(rig.inside_stop_taken, what + ": the stop is taken");
    switch (stop) {
    case StopCase::during_wait:
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=withdrawn hold_ms=#", "stage=live_close outcome=confirmed",
            "stage=worker outcome=skipped reason=stop_or_deadline"}, way), what);
        break;
    case StopCase::at_held:
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_hold outcome=withdrawn hold_ms=#", "stage=live_close outcome=confirmed",
            "stage=worker outcome=skipped reason=stop_or_deadline"}, way), what);
        break;
    case StopCase::after_lend:
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=live_loan outcome=closing reason=worker_ended", "stage=live_close_after outcome=confirmed"}, way), what);
        break;
    case StopCase::launch_failure:
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=worker outcome=failed reason=launch", "stage=live_loan outcome=closing reason=worker_ended",
            "stage=live_close_after outcome=confirmed"}, way), what);
        break;
    }
    const bool withdrawn = stop == StopCase::during_wait || stop == StopCase::at_held;
    Check(rig.cancels == (withdrawn ? 1U : 0U) && rig.loan_ends == (withdrawn ? 0U : 1U) && rig.takes == (withdrawn ? 0U : 1U) &&
        rig.aborts == 0 && rig.live.stop_count == 1 && rig.loan_ends_while_lent == 0 && rig.polls_while_lent == 0 && !rig.lent.load(),
        what + ": the hold or the loan is ended once by the stop and close, and nothing stays lent");
    Check(rig.workers.load() == (stop == StopCase::after_lend ? 1U : 0U) && rig.returns == (stop == StopCase::launch_failure ? 1U : 0U),
        what + ": a worker runs only when it was launched, and the host gives the sessions back only for a worker that was not");
    if (stop == StopCase::after_lend)
        Check(rig.worker_saw_stop.load() && rig.worker_saw_lent.load() == 1, what + ": the worker that was launched starts with the stop");
    Check(rig.restarts == 0 && rig.live.start_count == 0 && rig.finishes == 1,
        what + ": the frozen view is released once, and Live View is not started by a capture that was stopped or had no worker");
    if (IsCalibrationWay(way)) {
        Check(rig.probe.ended->end == WpdAgentCalibrationShotEnd::failed, what + ": the shot reaches the calibration as failed");
    } else {
        const auto capture = State(*rig.dispatcher).capture;
        Check(capture.result && capture.result->camera_side == WpdAgentV3CameraSide::NotSent && capture.result->images.empty(),
            what + ": the result is the one of a capture that sent no shutter");
    }
    CheckClosedWayRow(rig, way, false, what);
    CheckNextCaptureBorrows(rig, way, what);
}

void TestStopsOfABorrowedCapture() {
    for (const auto way : kLoanWays) {
        for (const auto stop : {StopCase::during_wait, StopCase::at_held, StopCase::after_lend, StopCase::launch_failure})
            StoppedBorrowedCapture(way, stop);
    }
}

// T13: Live View that ends by itself while the hold is waited for. The capture stopped nothing and sent nothing: it ends as one that
// was stopped before its shutter, no close is left unconfirmed, nothing is withdrawn or aborted, and the process does not fall back.
void TestLiveEndingDuringTheHold() {
    for (const auto way : kLoanWays) {
        const auto what = LoanWayName(way) + " whose Live View ends during the hold";
        LoanRig rig(LoanOptionsFor(way));
        rig.answer = HoldAnswer::live_ends;
        Check(rig.Begin(way).success, what + ": the press is taken");
        rig.Settle(way, what);
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=live_ended"}, way), what);
        Check(rig.cancels == 0 && rig.aborts == 0 && rig.loan_ends == 0 && rig.takes == 0 && rig.workers.load() == 0 &&
            rig.live.stop_count == 0 && rig.restarts == 0 && rig.finishes == 1,
            what + ": the capture stops nothing, lends nothing and runs no worker");
        if (IsCalibrationWay(way)) {
            Check(rig.probe.ended->end == WpdAgentCalibrationShotEnd::failed, what + ": the shot reaches the calibration as failed");
        } else {
            const auto capture = State(*rig.dispatcher).capture;
            Check(capture.result && capture.result->camera_side == WpdAgentV3CameraSide::NotSent,
                what + ": the result is the one of a capture that sent no shutter");
        }
        CheckClosedWayRow(rig, way, false, what);
        // StartLive is taken (nothing is latched), and the next capture asks for the hold again.
        CheckNextCaptureBorrows(rig, way, what);
        Check(rig.begins == 2, what + ": the next capture asks for the hold again");
    }
}

// T14: a boundary of the borrowed capture that throws. A throw never leaves the tick of the session; a hold that could not be asked
// or lent turns into the way of before; a wait that throws while the workers are paused ends the hold by the stop at once; a throw
// around the end of a loan keeps the result of the worker and leaves the close unconfirmed.
void TestThrowingLoanBoundaries() {
    {
        const std::string what = "a request of the hold that throws";
        LoanRig rig;
        rig.begin_throws = true;
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.live.finish_live_close = true;
        rig.TickSessionUntil([&] { return rig.Ended(LoanWay::pair); }, what);
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_loan way=closed_fallback reason=hold_refused",
            "stage=live_stop outcome=requested", "stage=live_close outcome=confirmed", kLoanFinishConfirmed}, what);
        CheckClosedWayRow(rig, LoanWay::pair, true, what);
    }
    {
        const std::string what = "a lend that throws";
        LoanRig rig;
        rig.take_throws = true;
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.live.finish_live_close = true;
        rig.TickSessionUntil([&] { return rig.Ended(LoanWay::pair); }, what);
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=closed_fallback reason=not_lent hold_ms=# d1a2_before=1",
            "stage=live_close outcome=confirmed", kLoanFinishConfirmed}, what);
        Check(rig.loan_ends == 1 && rig.live.stop_count == 1 && rig.worker_saw_lent.load() == 0 && rig.restarts == 1,
            what + ": the hold is ended by the stop and close and the capture is taken with nothing lent");
        CheckClosedWayRow(rig, LoanWay::pair, true, what);
    }
    for (const bool abort_throws : {false, true}) {
        const std::string what = abort_throws ? "a wait for the hold that throws, with an abort that throws" : "a wait for the hold that throws";
        LoanRig rig;
        rig.answer = HoldAnswer::waiting;
        rig.abort_throws = abort_throws;
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.Tick();
        rig.closed_throws = true;
        rig.TickSessionUntil([&] { return rig.Ended(LoanWay::pair); }, what);
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested", "stage=live_close outcome=failed",
            "stage=live_hold outcome=aborted", kLoanFinishUnconfirmed}, what);
        Check(rig.aborts == 1 && rig.cancels == 0 && rig.takes == 0 && rig.workers.load() == 0 && rig.restarts == 0,
            what + ": the hold is ended by the stop at once, so that no worker stays paused, and nothing is lent");
        const auto capture = State(*rig.dispatcher).capture;
        Check(capture.result && capture.result->camera_side == WpdAgentV3CameraSide::NotSent,
            what + ": the result is the one of a capture that sent no shutter");
        Check(SendPress(*rig.dispatcher, Press::StartLive, 0, ++rig.sequence).result_code == "AgentFailure" && !rig.dispatcher->Shutdown(),
            what + ": the close is left unconfirmed");
    }
    for (const bool at_the_end : {true, false}) {
        // The end of the loan throws, or the wait after it does (the sessions are back with stage 2, whose workers are still paused).
        const std::string what = at_the_end ? "an end of the loan that throws" : "a wait after the loan that throws";
        LoanRig rig;
        rig.says_transaction_ended = false;
        if (at_the_end) rig.loan_end_throws = true;
        else rig.on_take = [&rig] { rig.closed_throws = true; };
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.live.finish_live_close = true;
        rig.TickSessionUntil([&] { return rig.Ended(LoanWay::pair); }, what);
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=live_loan outcome=closing reason=worker_ended", "stage=live_loan outcome=fallback_set reason=close_unconfirmed",
            "stage=live_close_after outcome=failed", kLoanFinishUnconfirmed}, what);
        const auto capture = State(*rig.dispatcher).capture;
        Check(capture.result && capture.result->camera_side == WpdAgentV3CameraSide::Complete && capture.result->images.size() == 2 &&
            rig.loan_ends == 1 && rig.finishes == 1 && rig.restarts == 0,
            what + ": the result of the worker is kept, the loan is ended once, and Live View is not started");
        if (!at_the_end) Check(rig.live.stop_count == 1, what + ": the stop of Live View was begun once");
        Check(SendPress(*rig.dispatcher, Press::StartLive, 0, ++rig.sequence).result_code == "AgentFailure" && !rig.dispatcher->Shutdown(),
            what + ": the close is left unconfirmed");
    }
}

// T15: the ending of the process. A hold that is waited for and a loan whose worker still has the sessions are ended by the stop of
// Live View at once, before the worker is waited for. During the composing of a capture that borrowed, the stop was begun when the
// camera transaction was over, so the shutdown has nothing to abort and does not wait for the composing to stop the cameras.
void TestShutdownOfABorrowedCapture() {
    for (const auto way : kLoanWays) {
        const auto what = LoanWayName(way) + ", the shutdown while the hold is waited for";
        LoanRig rig(LoanOptionsFor(way));
        rig.answer = HoldAnswer::waiting;
        Check(rig.Begin(way).success, what + ": the press is taken");
        rig.Tick();
        Check(rig.dispatcher->Shutdown(), what + ": the shutdown closes");
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=shutdown outcome=stopping", "stage=live_hold outcome=aborted"}, way), what);
        Check(rig.aborts == 1 && rig.cancels == 0 && rig.takes == 0 && rig.workers.load() == 0 && rig.live.stop_count == 1 &&
            rig.finishes == 1 && rig.restarts == 0,
            what + ": the hold is ended by the stop at once and no worker runs");
    }
    for (const auto way : kLoanWays) {
        const auto what = LoanWayName(way) + ", the shutdown while the worker has the sessions";
        LoanRig rig(LoanOptionsFor(way));
        rig.transaction_gate.store(false);
        Check(rig.Begin(way).success, what + ": the press is taken");
        rig.TickUntil([&] { return rig.workers.load() == 1; }, what + ": the worker starts");
        Check(rig.dispatcher->Shutdown(), what + ": the shutdown closes");
        CheckLogLines(rig.lines, WithFinish({"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=shutdown outcome=stopping", "stage=live_loan outcome=fallback_set reason=aborted",
            "stage=live_hold outcome=aborted"}, way), what);
        Check(rig.aborts == 1 && rig.loan_ends == 0 && rig.returns == 0 && rig.workers_done.load() == 1 && !rig.lent.load() &&
            rig.live.stop_count == 1 && rig.finishes == 1 && rig.restarts == 0,
            what + ": the loan is ended by the stop at once, the worker is waited for and gives the sessions back itself");
    }
    {
        const std::string what = "the shutdown while a capture that borrowed composes";
        LoanRig rig;
        rig.compose_gate.store(false);
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.TickUntil([&] { return rig.loan_ends == 1 && rig.worker_composing.load(); }, what + ": the loan is ended after the transaction");
        Check(rig.live.stop_count == 1 && rig.workers_done.load() == 0,
            what + ": the stop of Live View was begun before the shutdown, while the worker composes");
        Check(rig.dispatcher->Shutdown(), what + ": the shutdown closes");
        const std::string finish = "stage=finish camera_side=" + std::string(WpdAgentV3CameraSideName(WpdAgentV3CameraSide::Complete)) +
            " result=" + std::string(WpdAgentV3ResultKindName(WpdAgentV3ResultKind::OriginalsOnly)) + " close_unconfirmed=0";
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=live_loan outcome=closing reason=transaction_ended", "stage=shutdown outcome=stopping", finish}, what);
        Check(rig.aborts == 0 && rig.cancels == 0 && rig.loan_ends == 1 && rig.live.stop_count == 1 && rig.workers_done.load() == 1 &&
            rig.finishes == 1 && rig.restarts == 0,
            what + ": nothing is aborted, no second stop is sent, and the result of the worker is kept");
    }
    {
        // The close after the loan was not confirmed while the worker still composes. That says nothing about the worker: the shutdown
        // waits for it within its budget all the same and keeps its result. Only the close makes the shutdown unsafe.
        const std::string what = "the shutdown while a capture whose close after the loan was not confirmed composes";
        LoanRig rig;
        rig.close_fails = true;
        rig.compose_gate.store(false);
        rig.end_delay = std::chrono::milliseconds{50};
        Check(rig.Begin(LoanWay::pair).success, what + ": the press is taken");
        rig.TickUntil([&] { return rig.worker_composing.load() && HasLogLine(rig.lines, "stage=live_close_after outcome=failed"); },
            what + ": the close after the loan is not confirmed while the worker composes");
        Check(rig.workers_done.load() == 0 && rig.finishes == 0, what + ": the worker still composes");
        Check(!rig.dispatcher->Shutdown(), what + ": the shutdown is reported as unsafe, for the close that was not confirmed");
        CheckLogLines(rig.lines, {"stage=request outcome=accepted", "stage=live_hold outcome=requested",
            "stage=live_hold outcome=held hold_ms=#", "stage=live_loan way=borrowed hold_ms=# d1a2_before=1",
            "stage=live_loan outcome=closing reason=transaction_ended", "stage=live_loan outcome=fallback_set reason=close_unconfirmed",
            "stage=live_close_after outcome=failed", "stage=shutdown outcome=stopping", kLoanFinishUnconfirmed}, what);
        Check(rig.workers_done.load() == 1 && rig.finishes == 1 && rig.aborts == 0 && rig.cancels == 0 && rig.loan_ends == 1 &&
            rig.live.stop_count == 1 && rig.restarts == 0,
            what + ": the worker is waited for and its result is kept; the shutdown does not time out on a worker that still ends");
    }
}
}  // namespace

int main(int argc, char** argv) {
    try {
        Check(argc == 2, "expected the source folder");
        TestSession();
        TestFocusSession();
    TestProductFocusEntrance();
    TestPreparationWaitsForFocus();
        TestSettingsPairApproval();
        TestRecordingDestinationPreparation();
        TestRecordingDestinationShutdown();
        TestCaptureDispatch();
        TestUnapprovedRowSurvivesTheRowLimit();
        TestSettingsWriteClearsTheReadSettings();
        TestDifferingPairWarnsWithoutApproval();
        TestImmutableRecords();
        TestSourceBoundaries(argv[1]);
        TestAfterCapturePlacement();
        TestAutoAdjust();
        TestSeamViewDispatch();
        TestSeamViewOfTheSession();
        TestCameraSettingsConditions();
        TestSessionsClosedWhileStageTwoEnds();
        TestReleaseWithAFailedCamera();
        TestCameraSettingsBusy();
        TestCameraSettingsPanelStands();
        TestCameraSettingsLive();
        TestCameraSettingsCloseWhileStageTwoEnds();
        TestCameraSettingsClose();
        TestCameraSettingsWire();
        TestOneCameraCapture();
        TestOneCameraSessionState();
        TestFullDiskRefusesBeforeAnythingChanges();
        TestFullDiskIsTheLastReason();
        TestLittleRoomWarnsAndGoesOn();
        TestUnknownRoomStopsNothing();
        TestRoomIsReadOnceASecondForTheState();
        TestRecalibrationOff();
        TestRecalibrationSession();
        TestCaptureBeginThatThrowsEndsTheFreeze();
        TestProductAfAreaEntrance(argv[1]);
        TestProductAfAreaRefusals(argv[1]);
        TestProductAfAreaHolds(argv[1]);
        TestProductAfAreaEmptyEntrance(argv[1]);
        TestSendsEndedOrdinary();
        TestSendsEndedAfterCapture();
        TestSendsEndedAfterPreparation();
        TestSendsEndedWaitsForEveryKindOfWork();
        TestSendsEndedWaitsForACalibrationShot();
        TestSendsEndedAfterStageOneBlock();
        TestPreparationReasonFollowsTheClose();
        TestSendsEndedDispatch(argv[1]);
        TestCompositeOverlapDispatch(argv[1]);
        TestV3DispatcherToleratesLostReadAnswers();
        TestSwapSidesTakenSendsNothing();
        TestTurnsAreTakenAndSendNothing();
        TestSwapSidesIsRefusedWhereTheCamerasAreHeld();
        TestRigRecordNoteAfterPressesThatAreNotKept();
        TestSwapSidesLeavesHoldsAndApprovalAlone();
        TestPlacementLeavesThePressesAndThePairCaptureAlone();
        TestRigLayoutReadsNeitherTheRecordNorTheWholeStateAgain();
        TestRigLayoutFollowsACalibrationWithoutAStartOfLive();
        TestRigLayoutKeepsTheConditionOfAnAbandonedCalibration();
        TestRigLayoutIsRefusedInABuildWithoutTheParts();
        TestRigLayoutSaysHowToGoBackWhenTheJoinedPictureCannotBeMade();
        TestOneCameraResultSaysTheOriginalStandsAsShot();
        TestRigLayoutIsNotRefusedForAnEstimateOnlyKept();
        TestBorrowedCaptureOfEveryKind();
        TestLoanCloseIsWaitedForAfterTheWorker();
        TestLoanEndsByStopAndCloseOnEveryEnd();
        TestClosedWayInTheSamePress();
        TestClosedWayRowObeysTheRowLimit();
        TestNoBoundaryIsTheCaptureOfBefore();
        TestStopsOfABorrowedCapture();
        TestLiveEndingDuringTheHold();
        TestThrowingLoanBoundaries();
        TestShutdownOfABorrowedCapture();
        TestStopIsRefusedWhileOnlyTheLoanCloseIsWaitedFor();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 session contracts: " << error.what() << '\n';
        return 1;
    }
}
