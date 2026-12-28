// The v3 session of the camera agent with its optional part `calibration` (the one-button recalibration, #351, #439), called directly and
// through its dispatcher with a made-up stage 2 session and made-up boundaries: no camera, no pipe, no window, and every file in a temporary
// folder. What is fixed here:
//  - T5 (R0 §3.3): the presses of the rest of the program in each of the nine steps of the flow, one table, each cell named when it fails: the
//    answer to the press, the row of the fixed table of presses and capture.allowed; and the other way round, a Recalibration press while the
//    settings screen reads or writes, while a pair capture runs and while a recording destination preparation holds the cameras;
//  - T4 (R0 §5.2): what each purpose of a capture does when it is captured (composed, measured for the level, given to the live view), which
//    ends are a capture result (a calibration shot never is; the decided composite and the composite of a drawing that only a deadline stopped
//    are), the row `calibration` of those composites, and the four rows that the limit of the rows never drops;
//  - with the calibration at idle, in the guide and while the flow waits for the drawing, a pair capture is answered as by the session without
//    it (the hello, the state on a new root, with Live, under a settings write hold, while the capture runs and when it has ended: the presses,
//    the cameras, the capture, the holds and the settings; the result; Live);
//  - with empty boundaries of the desk, the flow never opens;
//  - the facts of the flow: each field that says something is in the way, set alone, gives its own refusal;
//  - the flow through the session with the desk of the product (MakeWpdAgentRecalibrationOver): the presses, the choices and when Live is
//    started again; every answer is one that the v3 reader accepts; in the guide and while the flow waits for the drawing, the two presses that
//    hold the cameras are refused with captureRunning and the calibration's sentence;
//  - the start of Live View that is kept for a result (#449) against what is in its way (the settings screen, a recording destination
//    preparation, a hold, an open calibration): the press that puts the result away sends nothing then and the start is not kept for later,
//    and the calibration is not opened from such a result;
//  - the rows of the way in against the position and the condition;
//  - the wrapper that the session gives the pair capture's job (WithComposedOnUncheckedMark), with a made-up job that hands its completion a run:
//    a composite made while the calibration in force is unchecked carries the row, the record and the log line of the development window's pair
//    capture, with the mark fixed when the capture was pressed. The made-up job hands the run itself, so this says nothing of whether the real
//    pair capture hands its run to the completion (agent_stage4_live_agreement_tests.cpp holds that).
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_over.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "agent_recalibration_compose.hpp"
#include "record_root_test_seam.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <mutex>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
using namespace a0::phase0::experimental;
using Code = WpdAgentV3PressCode;
using Press = WpdAgentV3Press;
using Phase = WpdAgentV3CalibrationPhase;
using Action = WpdAgentV3RecalibrationAction;
using Expect = WpdAgentV3ResponseExpectation;

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};
const std::string kRegistration(64, 'a');
const std::string kCondition(64, 'd');
const std::string kOtherCondition(64, 'f');
const std::string kOriginalSha(64, 'c');

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class Sandbox final {
public:
    Sandbox() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = parent_ / ("a0-agent-calibration-" + std::to_string(stamp));
        Check(fs::create_directory(directory_), "test storage is exclusive");
        records::test_seam::SetKnownFolderBase(directory_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }
    ~Sandbox() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-agent-calibration-")) {
            std::error_code ignored;
            fs::remove_all(directory_, ignored);
        }
    }
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;
    [[nodiscard]] const fs::path& Path() const noexcept { return directory_; }

private:
    fs::path parent_;
    fs::path directory_;
};

// The made-up stage 2 session: two cameras that go live, stop and close when the test says, and the condition it read at the last start.
struct FakeLive {
    WpdAgentCameraState camera{WpdAgentCameraState::Stopped};
    bool start_allowed{true};
    std::optional<AgentCondition> condition;
    unsigned stop_count{}, start_count{};
    // The position the made-up live view says it is drawn with (none: no condition is drawn).
    WpdAgentV2PlacementSource placement{WpdAgentV2PlacementSource::None};
    std::uint32_t placement_serial{};
    // The cameras that the search at the start of the running session did not find (#460). Empty: both were found.
    std::vector<std::string> absent;
};

// A made-up condition as the reader gives it. Through ConditionInForce the session reads only the code, the digest of the file and the revision
// number of it (RecalibrationFacts), so the profile that goes with it is made up too: two pinhole cameras side by side that map the document
// by the identity, over a raster of 100 x 100 pixels. It is there only because DocumentRenderParameters has no default constructor, so a loaded
// condition cannot be left without one.
a0::m2::experimental::LoadedFixedCompositeConditionV3 MadeUpLoadedCondition() {
    namespace render = a0::m2::render;
    const render::OutputRaster raster{render::DocumentRegionUm{0, 0, 10000, 10000}, 254, 100, 100};
    const render::Matrix3 identity{1, 0, 0, 0, 1, 0, 0, 0, 1};
    const render::CameraProjection camera{render::CameraIntrinsics(1000, 1000, 50, 50), render::LensDistortion(0, 0, 0, 0, 0), identity};
    const render::DocumentRenderParameters parameters{raster, camera, camera, a0::m2::StitchLayout::camera_a_left_camera_b_right,
        render::Resampling::bilinear};
    return a0::m2::experimental::LoadedFixedCompositeConditionV3{a0::m2::experimental::FixedCompositeConditionV3{}, std::string{},
        a0::m2::experimental::FixedCompositeProfileBinding{parameters, std::string("synthetic"), std::string(64, 'e'), std::string(64, 'f')}};
}

AgentCondition ConditionOf(const std::string& sha256, std::uint32_t sequence) {
    AgentCondition condition;
    condition.code = AgentConditionCode::read;
    auto loaded = MadeUpLoadedCondition();
    loaded.condition.revision.sequence = sequence;
    loaded.file_sha256 = sha256;
    condition.source.loaded_v3 = std::move(loaded);
    condition.sha256 = sha256;
    return condition;
}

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
            state.cameras.push_back(camera);
            state.level.push_back({alias, "カメラ", WpdAgentV2LevelMark::None, "水準器"});
        }
        const bool running = live_.camera == WpdAgentCameraState::Live;
        state.presses = {{WpdAgentV2Press::StartLive, live_.start_allowed, live_.start_allowed ? "" : "ライブを開始できません"},
            {WpdAgentV2Press::StopLive, running, running ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, running, running ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.step_cameras = {{"CAM-B", "右の映像"}};
        state.placement = {live_.placement, live_.placement_serial};
        // A condition that is drawn has a composite that is drawn (the capture's readiness reads it); none has none.
        if (live_.placement != WpdAgentV2PlacementSource::None) {
            state.composite.status = WpdAgentV2CompositeStatus::Drawn;
            state.composite.frame_number = 1;
        }
        // A session that runs on one camera (#460), as the stage 2 session of the product says it: the cameras that were not found are
        // stopped and say so on their level row, the steps of the position say the sentence of one camera, and the composite says why it is
        // not made. Nothing changes while `live.absent` is empty.
        if (const auto absent = AbsentAliases(); !absent.empty()) {
            for (auto& camera : state.cameras) {
                if (std::ranges::find(absent, camera.alias) != absent.end()) camera.state = WpdAgentCameraState::Stopped;
            }
            for (auto& level : state.level) {
                if (std::ranges::find(absent, level.alias) != absent.end()) level.text = std::string(capture_stage_text::kCameraNotFoundText);
            }
            for (auto& press : state.presses) {
                if (press.press != WpdAgentV2Press::StepPosition) continue;
                press.allowed = false;
                press.reason = std::string(capture_stage_text::kOneCameraPressReasonText);
            }
            state.composite.rows.push_back({"status", std::string(capture_stage_text::kOneCameraCompositeStatusText)});
        }
        return state;
    }
    // The cameras that the search did not find, only while the session is not stopped (as the stage 1 session says them: starting, running
    // or stopping). Once the cameras are stopped no camera is said to be missing.
    std::vector<std::string> AbsentAliases() {
        return live_.camera == WpdAgentCameraState::Stopped ? std::vector<std::string>{} : live_.absent;
    }
    bool Press(const WpdAgentV2Request& request) {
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
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() {
        return WpdAgentV2Rejection::CompositeFrameUnavailable;
    }
    void Tick() {
        if (live_.camera == WpdAgentCameraState::Stopping) {
            live_.camera = WpdAgentCameraState::Stopped;
            live_.start_allowed = true;
        }
    }
    void RequestStop() {}
    void StopAndClose() {}
    [[nodiscard]] std::optional<AgentCondition> ConditionInForce() const { return live_.condition; }

    FakeLive& live_;
};

// How the next calibration shots end (the test sets it before the press; the capture's worker takes it).
struct ShotScript {
    std::mutex mutex;
    std::deque<WpdAgentCalibrationShotEnd> ends;
    std::string condition_sha256{kCondition};
    WpdAgentCalibrationShotEnd Next() {
        std::lock_guard lock(mutex);
        if (ends.empty()) return WpdAgentCalibrationShotEnd::complete;
        const auto end = ends.front();
        ends.pop_front();
        return end;
    }
};

// The completion of a pair capture as the made-up capture gives it: a run with two originals and no composite.
WpdAgentStillCaptureCompletion PairCompletion(const records::RunId& id) {
    WpdAgentStillCaptureCompletion completion;
    completion.result.run_id = id.Str();
    completion.result.choices = {WpdAgentV3Choice::Retake};
    completion.result.camera_side = WpdAgentV3CameraSide::Complete;
    for (auto& row : capture_stage_text::DescribeResult(capture_stage_text::ResultReason::NoCondition))
        if (row.kind == "result") completion.result.rows.push_back({std::string(row.kind), std::move(row.text)});
    completion.may_restart = true;
    return completion;
}

// The completion of a one-camera capture as the made-up capture gives it: the photograph of CAM-A is saved (one original, no composite).
WpdAgentStillCaptureCompletion OneCameraCompletion(const records::RunId& id) {
    WpdAgentStillCaptureCompletion completion;
    completion.result.run_id = id.Str();
    completion.result.choices = {WpdAgentV3Choice::Retake};
    completion.result.camera_side = WpdAgentV3CameraSide::Complete;
    completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
    completion.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30}};
    completion.one_camera = WpdAgentOneCameraShot{0, WpdAgentOneCameraEnd::saved};
    completion.may_restart = true;
    return completion;
}

// The text of the row `result` that PairCompletion gives (a failed shot gives it to the calibration as the reason).
std::string PairResultRowText() {
    for (auto& row : capture_stage_text::DescribeResult(capture_stage_text::ResultReason::NoCondition))
        if (row.kind == "result") return std::move(row.text);
    throw std::runtime_error("the result of no condition has a row of the result");
}

// A calibration shot as the made-up capture gives it: the run folder is made in the test root and the originals are named only.
WpdAgentStillCaptureCompletion CalibrationCompletion(const records::TrustedRecordRoot& root, const records::RunId& id,
    WpdAgentCapturePurpose purpose, WpdAgentCalibrationShotEnd end, const std::string& condition_sha256) {
    WpdAgentStillCaptureCompletion completion = PairCompletion(id);
    completion.may_restart = false;
    const auto run = records::RecordRun::CreateExclusive(root, id);
    completion.run = run;
    WpdAgentCalibrationShot shot;
    shot.purpose = purpose;
    shot.end = end;
    shot.registration_digest = kRegistration;
    shot.condition_sha256 = condition_sha256;
    if (end != WpdAgentCalibrationShotEnd::failed) {
        shot.run = run;
        for (std::size_t i = 0; i < 2; ++i)
            shot.originals[i] = {kAliases[i], run.Path() / "capture" / kAliases[i] / "original.jpg", kOriginalSha, 100};
        shot.past_deadline = end == WpdAgentCalibrationShotEnd::stopped_after_originals;
        if (shot.past_deadline) {
            completion.result.camera_side = WpdAgentV3CameraSide::Deadline;
            completion.result.record.past_deadline = true;
        }
    }
    completion.calibration = std::move(shot);
    return completion;
}

WpdAgentStage3Boundaries<FakeStage2> Stage3Boundaries(const records::TrustedRecordRoot& root, ShotScript& script, std::atomic<unsigned>& shots,
    bool& settings_blocked) {
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [&settings_blocked] {
        return SettingsWriteHoldsCapture(settings_blocked ? std::optional<std::string_view>("incomplete synthetic record") : std::nullopt, true);
    };
    boundaries.capture_ready = [](FakeStage2&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.before_capture_restart = [] {};
    boundaries.freeze_capture = [](FakeStage2& stage, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) -> std::optional<WpdAgentStillCaptureJob> {
        WpdAgentStillCaptureJob job;
        job.run = [id](CameraHoldSession&, WpdAgentStillCaptureControl&) { return PairCompletion(id); };
        job.finish = [&stage](const WpdAgentStillCaptureCompletion&) { (void)stage; };
        return job;
    };
    boundaries.freeze_calibration_capture = [root, &script, &shots](FakeStage2&, const records::RunId& id, const std::vector<std::string>&,
        std::string_view digest, WpdAgentStillClock::time_point, std::uint32_t serial,
        WpdAgentCapturePurpose purpose) -> std::optional<WpdAgentStillCaptureJob> {
        Check(digest == kRegistration && serial == 0, "a calibration shot freezes with the registration and P's own serial");
        ++shots;
        WpdAgentStillCaptureJob job;
        job.run = [root, id, purpose, &script](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            return CalibrationCompletion(root, id, purpose, script.Next(), script.condition_sha256);
        };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return job;
    };
    return boundaries;
}

struct DeskFakes {
    std::atomic<unsigned> mark_reads{}, job_sinks{}, confirm_sinks{};
    bool lifetime_ok{true};
    std::uint64_t seeds{};
};

WpdAgentRecalibrationBoundaries DeskBoundaries(DeskFakes& fakes, const fs::path& settings) {
    WpdAgentRecalibrationBoundaries boundaries;
    // The job's sink is refused here, so the job ends at once as one that cannot be used: the flow is what is looked at, not the job.
    boundaries.job_sink = [&fakes](const records::RecordRun&) -> std::unique_ptr<RecalibrationRecordSink> {
        ++fakes.job_sinks;
        return nullptr;
    };
    boundaries.confirm_sink = [&fakes](const records::RecordRun&, const std::string&) -> std::unique_ptr<RecalibrationConfirmSink> {
        ++fakes.confirm_sinks;
        return nullptr;
    };
    boundaries.read_mark = [&fakes] {
        ++fakes.mark_reads;
        return RecalibrationMarkState::unchecked;
    };
    // The revision in force in the settings is the one that the session reads (kCondition), as when no other tool wrote since: the mark that
    // the desk reads is then the session's. A scene that needs another answer sets its own reader.
    boundaries.read_condition = []() -> std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3> {
        auto loaded = MadeUpLoadedCondition();
        loaded.file_sha256 = kCondition;
        return loaded;
    };
    boundaries.compose_pair = a0::phase0::experimental::RecalibrationTestCompose();
    boundaries.settings_read_folder = settings;
    boundaries.hash = [](const std::vector<unsigned char>&) { return std::string(64, 'e'); };
    boundaries.lifetime_permits = [&fakes] { return fakes.lifetime_ok; };
    boundaries.utc_now = [] {
        return std::format("{:%Y-%m-%dT%H:%M:%SZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
    };
    boundaries.seed = [&fakes] { return 1000 + fakes.seeds++; };
    return boundaries;
}

// The stage 3 boundaries with the desk of the product behind the boundary of the recalibration (what the dedicated build gives).
WpdAgentStage3Boundaries<FakeStage2> WithDesk(WpdAgentStage3Boundaries<FakeStage2> boundaries, WpdAgentRecalibrationBoundaries desk) {
    boundaries.recalibration = MakeWpdAgentRecalibrationOver(std::move(desk));
    return boundaries;
}

using V3Session = WpdCameraAgentV3Session<FakeStage2>;
using V3Dispatcher = WpdCameraAgentV3Dispatcher<V3Session>;

std::string PressId() {
    static unsigned sequence = 0;
    const auto id = std::to_string(++sequence);
    return std::string(32 - id.size(), '0') + id;
}

// A press with the fields its kind asks for: a step names the step camera, a focus press a camera, the presses with a seen serial carry it, the
// release and the approval carry serials the state never gave (they are refused for their own reasons), the settings screen is opened.
WpdAgentV3Request PressOf(Press press, std::uint32_t seen_serial = 0) {
    WpdAgentV3Request request;
    request.request_id = "test-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press = press;
    switch (press) {
    case Press::StepPosition:
        request.camera_alias = "CAM-B";
        request.seen_serial = seen_serial;
        break;
    case Press::AutoFocus:
    case Press::FocusNear:
    case Press::FocusFar:
    case Press::MoveAfArea: request.camera_alias = "CAM-A"; break;
    // The presses on the merged picture name no camera: they act on both.
    case Press::MoveAfAreaJoined:
    case Press::CapturePair:
    case Press::ReturnToAutomatic:
    case Press::AutoAdjust: request.seen_serial = seen_serial; break;
    case Press::CaptureOne:
        request.camera_alias = "CAM-A";
        request.seen_serial = seen_serial;
        break;
    case Press::ReleaseCameraHold: request.seen_hold_serial = 1; break;
    case Press::ApproveCaptureSettings: request.seen_settings_serial = 1; break;
    // The placement of the cameras (#463): the serial of the answer on the screen, and the body that a turn names.
    case Press::SwapSides:
    case Press::TurnBoth: request.seen_rig_layout_serial = 1; break;
    case Press::TurnCamera:
        request.seen_rig_layout_serial = 1;
        request.camera_alias = "CAM-A";
        break;
    case Press::CameraSettings:
        request.settings_action = WpdAgentV3CameraSettingsAction::OpenPanel;
        request.seen_panel_serial = 1;
        request.seen_view_serial = 1;
        break;
    default: break;
    }
    return request;
}

WpdAgentV3Request RecalibrationOf(Action action, std::uint32_t seen_flow_serial = 0, std::uint32_t seen_outcome_id = 0) {
    WpdAgentV3Request request;
    request.request_id = "test-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press = Press::Recalibration;
    request.recalibration_action = action;
    if (WpdAgentV3RecalibrationActionNamesFlow(action)) request.seen_flow_serial = seen_flow_serial;
    if (WpdAgentV3RecalibrationActionNamesOutcome(action)) request.seen_outcome_id = seen_outcome_id;
    return request;
}

// ---- Through the dispatcher: every answer is one that the v3 reader accepts ----

WpdAgentV3StatePayload State(V3Dispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-state";
    request.operation = WpdAgentV3Operation::State;
    const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)), Expect::ForState(request.request_id, kAliases));
    Check(response.ok && response.response.success, "the state is one that the v3 reader accepts");
    return std::get<WpdAgentV3StatePayload>(response.response.payload);
}

WpdAgentV3Calibration CalibrationOf(V3Dispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-calibration";
    request.operation = WpdAgentV3Operation::Calibration;
    const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)), Expect::ForCalibration(request.request_id));
    Check(response.ok && response.response.success, "the answer to calibration is one that the v3 reader accepts");
    return std::get<WpdAgentV3Calibration>(response.response.payload);
}

// A press through the dispatcher: nullopt when accepted, else the code of PressNotAllowed.
std::optional<Code> Send(V3Dispatcher& dispatcher, WpdAgentV3Request request) {
    request.request_id = "test-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press_id = PressId();
    const auto wire = dispatcher.Handle(BuildWpdAgentV3Request(request));
    Check(wire.find(kRegistration) == std::string::npos && wire.find(kCondition) == std::string::npos,
        "no digest of the registration or the condition enters the pipe");
    const auto received = ParseWpdAgentV3Response(wire, Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
    Check(received.ok, "the press answer is one that the v3 reader accepts");
    if (received.response.success) return std::nullopt;
    const auto* refusal = std::get_if<WpdAgentV3RefusalPayload>(&received.response.payload);
    Check(refusal && refusal->code, "a refused press is PressNotAllowed with a code");
    return refusal->code;
}

std::vector<Action> ActionsOf(const WpdAgentV3Calibration& calibration) {
    std::vector<Action> actions;
    for (const auto& choice : calibration.choices) actions.push_back(choice.action);
    return actions;
}

const WpdAgentV3CalibrationChoice& ChoiceOf(const WpdAgentV3Calibration& calibration, Action action) {
    for (const auto& choice : calibration.choices)
        if (choice.action == action) return choice;
    throw std::runtime_error("the choice is not offered");
}

template<class Predicate>
void TickUntil(V3Dispatcher& dispatcher, Predicate predicate, const char* message) {
    for (int i = 0; i < 1000; ++i) {
        dispatcher.Tick();
        Check(!dispatcher.SessionFaulted(), "the session does not fault in a tick");
        if (predicate()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    throw std::runtime_error(message);
}

// The first hold of a new record root is released while both sessions are closed, then Live is started.
void ReleaseFirstHoldAndStart(V3Dispatcher& dispatcher, FakeLive& live) {
    const auto state = State(dispatcher);
    Check(state.holds.size() == 1, "a new root has the first hold");
    auto release = PressOf(Press::ReleaseCameraHold);
    release.seen_hold_serial = state.holds.front().hold_serial;
    Check(!Send(dispatcher, release), "the first hold is released");
    Check(State(dispatcher).holds.empty(), "the first hold is gone");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
}

// ---- Called on the session itself (the T5 table): the state as the session makes it, the press as the session answers it ----

std::optional<WpdAgentV3StatePayload> StateOf(V3Session& session) {
    auto state = session.State();
    if (auto* payload = std::get_if<WpdAgentV3StatePayload>(&state)) return std::move(*payload);
    return std::nullopt;   // AgentFailure: the session refused its own state
}

std::optional<Code> Direct(V3Session& session, WpdAgentV3Request request) {
    request.press_id = PressId();
    return session.Press(request);
}

template<class Predicate>
void TickSessionUntil(V3Session& session, Predicate predicate, const char* message) {
    for (int i = 0; i < 1000; ++i) {
        session.Tick();
        if (predicate()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    throw std::runtime_error(message);
}

void ReleaseFirstHold(V3Session& session, FakeLive& live) {
    const auto state = StateOf(session);
    Check(state && state->holds.size() == 1, "a new root has the first hold");
    auto release = PressOf(Press::ReleaseCameraHold);
    release.seen_hold_serial = state->holds.front().hold_serial;
    Check(!Direct(session, release), "the first hold is released");
    const auto after = StateOf(session);
    Check(after && after->holds.empty(), "the first hold is gone");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
}

// =====================================================================================================================
// T5: the presses of the rest of the program in each step of the flow (R0 §3.3, V3 document "校正の途中のほかの押下")
// =====================================================================================================================

// A boundary of the calibration held at the step the test sets. Its answers to the other presses are the product's: the flow's judgement
// (RecalibrationJudgeOtherPress) of the kind the session gives, with the code and the sentence that WpdAgentRecalibrationOver gives them. Its own
// press only begins the shot the test asks for, through the session's capture path. The desk itself is held by the flow scene below, by
// agent_recalibration_rows_tests.cpp and by recalibration_flow_tests.cpp; this boundary lets every step be reached without the desk's workers.
struct PinnedCalibration {
    RecalibrationPhase phase{RecalibrationPhase::idle};
    unsigned presses{}, pair_jobs{};
    std::vector<WpdAgentRecalibrationPressKind> kinds;
    // The condition that the session gave to the calibration with each pair capture's job (what the live session draws the capture with).
    std::vector<std::string> pair_job_conditions;

    WpdAgentRecalibrationBoundary Boundary() {
        WpdAgentRecalibrationBoundary boundary;
        boundary.state = [this](const WpdAgentRecalibrationSessionFacts&) {
            WpdAgentV3Calibration calibration;
            calibration.phase = wpd_agent_recalibration_pipe_detail::PipePhaseOf(phase);
            calibration.entry_rows = {{"text", RecalibrationEntryWhenText()}};
            return calibration;
        };
        boundary.press = [this](const WpdAgentV3Request& request, const WpdAgentRecalibrationSessionFacts&,
                             const WpdAgentRecalibrationBeginShot& begin_shot) {
            ++presses;
            WpdAgentRecalibrationPressEnd end;
            const bool mat = request.recalibration_action == Action::ShootMat;
            if (mat || request.recalibration_action == Action::ShootDrawing) {
                end.refusal = begin_shot(mat ? WpdAgentCapturePurpose::calibration_mat : WpdAgentCapturePurpose::calibration_drawing);
                if (!end.refusal) phase = mat ? RecalibrationPhase::capturing_mat : RecalibrationPhase::capturing_drawing;
            }
            return end;
        };
        boundary.shot_ended = [](WpdAgentCalibrationShot, std::vector<WpdAgentV3Row>, const WpdAgentRecalibrationSessionFacts&) { return false; };
        boundary.advancing = [] { return false; };
        boundary.advance = [](const WpdAgentRecalibrationSessionFacts&) { return WpdAgentRecalibrationAdvance{}; };
        boundary.other_press = [this](WpdAgentRecalibrationPressKind kind) -> std::optional<WpdAgentRecalibrationRefusal> {
            namespace names = wpd_agent_recalibration_pipe_detail;
            kinds.push_back(kind);
            const auto refusal = RecalibrationJudgeOtherPress(phase, wpd_agent_recalibration_over_detail::OtherPressOf(kind));
            const auto code = names::PressCodeOf(refusal);
            if (!code) return std::nullopt;
            return WpdAgentRecalibrationRefusal{*code,
                wpd_agent_still_capture_detail::FitPipeTextOrEmpty(names::RefusalSentenceOf(refusal, RecalibrationShot::mat))};
        };
        boundary.holds_live = [this] {
            return phase == RecalibrationPhase::composing || phase == RecalibrationPhase::computing || phase == RecalibrationPhase::result ||
                phase == RecalibrationPhase::committing;
        };
        boundary.composing = [this] { return phase == RecalibrationPhase::composing; };
        boundary.mark_pair_job = [this](WpdAgentStillCaptureJob job, std::string_view condition_sha256) {
            ++pair_jobs;
            pair_job_conditions.emplace_back(condition_sha256);
            return job;
        };
        boundary.stop = [] {};
        boundary.wait = [] {};
        return boundary;
    }
};

// The settings screen as a boundary of records: whether it reads or writes, and how often a press reached it.
struct SettingsFake {
    using Clock = WpdAgentSettingsWriteBoundary::Clock;
    bool busy{};
    // The panel stands where the Live area was, and a camera of the settings screen could not be closed. Both are off unless a scene sets
    // them, so every other scene has the screen it had.
    bool panel{};
    bool close_failed{};
    unsigned presses{};

    WpdAgentSettingsWriteBoundary Boundary() {
        WpdAgentSettingsWriteBoundary boundary;
        boundary.state = [](const WpdAgentSettingsWriteConditions&) { return WpdAgentV3CameraSettings{}; };
        boundary.press = [this](const WpdAgentV3Request&, const WpdAgentSettingsWriteConditions&, Clock::time_point) {
            ++presses;
            return WpdAgentSettingsWritePress{};
        };
        boundary.live_stop_taken = [](Clock::time_point) {};
        boundary.advance = [](const WpdAgentSettingsWriteConditions&, Clock::time_point) {};
        boundary.clear_view = [] {};
        boundary.panel_open = [this] { return panel; };
        boundary.busy = [this] { return busy; };
        boundary.holds_capture = [this] { return busy; };
        boundary.close_failed = [this] { return close_failed; };
        boundary.busy_text = [] { return std::string("設定の読み書きの途中です。終わるまで、ほかの操作はできません。"); };
        boundary.lifetime_permits = [](std::chrono::milliseconds) { return true; };
        boundary.stop = [] {};
        boundary.wait_closed = [](std::chrono::milliseconds) { return true; };
        return boundary;
    }
};

// A recording destination preparation that holds both cameras until the test opens the gate (or the session asks it to stop).
struct PreparationGate {
    std::mutex mutex;
    std::condition_variable_any opened;
    bool open{false};
    std::atomic<unsigned> calls{};

    RecordingDestinationPreparationPairResult Run(std::stop_token stop) {
        ++calls;
        std::unique_lock lock(mutex);
        (void)opened.wait(lock, stop, [this] { return open; });
        return RecordingDestinationPreparationPairResult{
            RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory},
            RecordingDestinationPreparationResult{RecordingDestinationPreparationStatus::AlreadyCameraMemory}};
    }
    void Open() {
        {
            std::lock_guard lock(mutex);
            open = true;
        }
        opened.notify_all();
    }
};

// How often each of the three freezes of the table's boundaries was called (the session picks one by the purpose of the capture).
struct FreezeCounts {
    unsigned pair{}, calibration{}, one_camera{};
};
FreezeCounts g_freezes;

// The boundaries of the table: a capture that can be taken (a pair, and the two calibration shots, each completing), the settings screen and
// the recording destination preparation (both offered, so that both presses that hold the cameras can be pressed), and the return to automatic
// (never taken: no position is set by hand here). `settings_blocked`: the record of the settings writes holds the capture while it is true.
WpdAgentStage3Boundaries<FakeStage2> TableBoundaries(const records::TrustedRecordRoot& root, SettingsFake& settings, PreparationGate& gate,
    const bool& settings_blocked) {
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [&settings_blocked] {
        return SettingsWriteHoldsCapture(settings_blocked ? std::optional<std::string_view>("incomplete synthetic record") : std::nullopt, true);
    };
    boundaries.return_to_automatic = [](FakeStage2&, std::uint32_t) { return false; };
    boundaries.capture_ready = [](FakeStage2&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.before_capture_restart = [] {};
    boundaries.freeze_capture = [](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) -> std::optional<WpdAgentStillCaptureJob> {
        ++g_freezes.pair;
        WpdAgentStillCaptureJob job;
        job.run = [id](CameraHoldSession&, WpdAgentStillCaptureControl&) { return PairCompletion(id); };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return job;
    };
    boundaries.freeze_calibration_capture = [root](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t, WpdAgentCapturePurpose purpose) -> std::optional<WpdAgentStillCaptureJob> {
        ++g_freezes.calibration;
        WpdAgentStillCaptureJob job;
        job.run = [root, id, purpose](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            return CalibrationCompletion(root, id, purpose, WpdAgentCalibrationShotEnd::complete, kCondition);
        };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return job;
    };
    // The capture of one camera is offered by both sessions of the table, so that CaptureOne is judged in every step as CapturePair is.
    boundaries.freeze_one_camera = [](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t, int) -> std::optional<WpdAgentStillCaptureJob> {
        ++g_freezes.one_camera;
        WpdAgentStillCaptureJob job;
        job.run = [id](CameraHoldSession&, WpdAgentStillCaptureControl&) { return OneCameraCompletion(id); };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return job;
    };
    boundaries.prepare_recording_destination = [&gate](std::string_view, std::stop_token stop, WpdAgentStillClock::time_point) {
        return gate.Run(stop);
    };
    boundaries.settings_write = settings.Boundary();
    return boundaries;
}

WpdAgentStage3Boundaries<FakeStage2> WithPinned(WpdAgentStage3Boundaries<FakeStage2> boundaries, PinnedCalibration& pinned) {
    boundaries.recalibration = pinned.Boundary();
    return boundaries;
}

// Two sessions side by side on two roots: `on` with the pinned calibration, `off` the same session without it (the standard Agent). Both have
// released their first hold and run Live, unless the rig is made with `release_first_hold` false (both on a new root, Live stopped).
// `settings_blocked` holds the capture of both through the record of the settings writes while it is true.
struct TableRig {
    PinnedCalibration pinned;
    bool settings_blocked{false};
    SettingsFake settings_on, settings_off;
    PreparationGate gate_on, gate_off;
    Sandbox on_sandbox;
    records::TrustedRecordRoot on_root{records::TrustedRecordRoot::ForKnownFolder()};
    FakeLive on_live;
    Sandbox off_sandbox;
    records::TrustedRecordRoot off_root{records::TrustedRecordRoot::ForKnownFolder()};
    FakeLive off_live;
    V3Session on;
    V3Session off;

    explicit TableRig(bool release_first_hold = true)
        : on(WithPinned(TableBoundaries(on_root, settings_on, gate_on, settings_blocked), pinned), on_live),
          off(TableBoundaries(off_root, settings_off, gate_off, settings_blocked), off_live) {
        on_live.condition = ConditionOf(kCondition, 3);
        off_live.condition = ConditionOf(kCondition, 3);
        if (release_first_hold) {
            ReleaseFirstHold(on, on_live);
            ReleaseFirstHold(off, off_live);
        }
        pinned.kinds.clear();
    }
    // A preparation still held by its gate would keep the sessions' worker (and so this rig) from ever ending.
    ~TableRig() {
        gate_on.Open();
        gate_off.Open();
    }
    TableRig(const TableRig&) = delete;
    TableRig& operator=(const TableRig&) = delete;

    void StopLiveOfBoth() {
        for (auto* live : {&on_live, &off_live}) {
            live->camera = WpdAgentCameraState::Stopped;
            live->start_allowed = true;
        }
    }
};

// What R0 §3.3 says of a press in a step, in its own words.
enum class Rule {
    own,               // the press's own v3 rules: the same answer and the same row as the session without the calibration
    stop_capture,      // StopLive while a shot is taken: taken, as during any capture (V3 document, StopLive during a capture)
    capture_running,   // captureRunning with the sentence of a capture that runs, as during any capture
    calibrating,       // captureRunning with the calibration's sentence
};

enum class Column { fixed, stop_live, holds_cameras };

// The table of R0 §3.3. Columns: the fixed 11 but StopLive (and MoveAfArea), StopLive, CameraSettings and
// PrepareRecordingDestination. StopLive while the flow composes, computes, waits for a decision or writes is v3's rule with Live stopped
// (liveNotRunning, stage 2's row): `own` there is compared with the session without the calibration in the same Live.
struct OtherPressRow {
    RecalibrationPhase phase;
    const char* name;
    Rule fixed;
    Rule stop_live;
    Rule holds_cameras;
};
const std::array<OtherPressRow, 9> kOtherPressTable{{
    {RecalibrationPhase::idle, "idle", Rule::own, Rule::own, Rule::own},
    {RecalibrationPhase::guide, "guide", Rule::own, Rule::own, Rule::calibrating},
    {RecalibrationPhase::capturing_mat, "capturingMat", Rule::capture_running, Rule::stop_capture, Rule::capture_running},
    {RecalibrationPhase::awaiting_drawing, "awaitingDrawing", Rule::own, Rule::own, Rule::calibrating},
    {RecalibrationPhase::capturing_drawing, "capturingDrawing", Rule::capture_running, Rule::stop_capture, Rule::capture_running},
    {RecalibrationPhase::computing, "computing", Rule::calibrating, Rule::own, Rule::calibrating},
    {RecalibrationPhase::result, "result", Rule::calibrating, Rule::own, Rule::calibrating},
    {RecalibrationPhase::committing, "committing", Rule::calibrating, Rule::own, Rule::calibrating},
    {RecalibrationPhase::composing, "composing", Rule::capture_running, Rule::own, Rule::capture_running},
}};

// The column of a press and its kind for the calibration (R0 §3.3: stop_live, holds_cameras, other), written here from the document.
Column ColumnOf(Press press) {
    if (press == Press::StopLive) return Column::stop_live;
    if (press == Press::CameraSettings || press == Press::PrepareRecordingDestination) return Column::holds_cameras;
    // The placement of the cameras is changed in no phase of a calibration (#463): the column that an open calibration always refuses.
    if (press == Press::SwapSides || press == Press::TurnCamera || press == Press::TurnBoth) return Column::holds_cameras;
    return Column::fixed;
}

WpdAgentRecalibrationPressKind KindOf(Press press) {
    switch (ColumnOf(press)) {
    case Column::stop_live: return WpdAgentRecalibrationPressKind::stop_live;
    case Column::holds_cameras: return WpdAgentRecalibrationPressKind::holds_cameras;
    case Column::fixed: return WpdAgentRecalibrationPressKind::other;
    }
    throw std::logic_error("unknown column");
}

Rule RuleOf(const OtherPressRow& row, Press press) {
    switch (ColumnOf(press)) {
    case Column::stop_live: return row.stop_live;
    case Column::holds_cameras: return row.holds_cameras;
    case Column::fixed: return row.fixed;
    }
    throw std::logic_error("unknown column");
}

std::string CaptureRunningSentence() {
    const auto found = std::ranges::find(capture_stage_text::kPressRefusals, WpdAgentV3PressCodeName(Code::CaptureRunning),
        &capture_stage_text::Refusal::code);
    Check(found != capture_stage_text::kPressRefusals.end(), "captureRunning has a sentence in the table of the earlier presses");
    return std::string(found->text);
}

std::string CalibratingSentence() {
    const auto sentence = RecalibrationPressRefusalText("calibrating");
    Check(sentence.has_value() && !sentence->empty(), "calibrating has the calibration's sentence");
    return *sentence;
}

std::string CodeName(const std::optional<Code>& code) {
    return code ? std::string(WpdAgentV3PressCodeName(*code)) : std::string("taken");
}

// One step of the table: the rig is brought to the step, the state is read once, then every press is pressed once (the presses that change
// something last: StopLive, then CapturePair). Every cell that does not hold is written to `failures` with its step and its press.
void RunOtherPressRow(const OtherPressRow& row, std::vector<std::string>& failures) {
    const auto fail = [&](std::string_view press, const std::string& what) {
        failures.push_back(std::string(row.name) + " " + std::string(press) + ": " + what);
    };
    TableRig rig;
    const bool shot = row.phase == RecalibrationPhase::capturing_mat || row.phase == RecalibrationPhase::capturing_drawing;
    const bool holds_live = row.phase == RecalibrationPhase::computing || row.phase == RecalibrationPhase::result ||
        row.phase == RecalibrationPhase::committing || row.phase == RecalibrationPhase::composing;
    if (shot) {
        // A shot is begun the way the flow begins it: from the guide (the mat) or from the wait for the drawing, through the capture path.
        const bool mat = row.phase == RecalibrationPhase::capturing_mat;
        rig.pinned.phase = mat ? RecalibrationPhase::guide : RecalibrationPhase::awaiting_drawing;
        const auto refused = Direct(rig.on, RecalibrationOf(mat ? Action::ShootMat : Action::ShootDrawing, 1));
        const auto purpose = mat ? WpdAgentCapturePurpose::calibration_mat : WpdAgentCapturePurpose::calibration_drawing;
        if (refused || rig.pinned.phase != row.phase || rig.on.CapturePurpose() != purpose) {
            fail("Recalibration", "the shot was not begun through the capture path (" + CodeName(refused) + ")");
            return;
        }
    } else {
        rig.pinned.phase = row.phase;
        // While the flow composes, computes, waits for a decision or writes, Live is stopped (the drawing's shot stopped it).
        if (holds_live) rig.StopLiveOfBoth();
    }
    const auto plain = CaptureRunningSentence();
    const auto calibrating = CalibratingSentence();

    // The state: the fixed table of presses, capture.allowed and the capture.
    const auto on_state = StateOf(rig.on);
    const auto off_state = StateOf(rig.off);
    if (!on_state || !off_state) {
        fail("state", "the session refused its own state (AgentFailure)");
        return;
    }
    if (on_state->presses.size() != kWpdAgentV3Presses.size() || off_state->presses.size() != kWpdAgentV3Presses.size()) {
        fail("state", "the table of presses does not have the fixed 11 rows");
        return;
    }
    for (std::size_t i = 0; i < kWpdAgentV3Presses.size(); ++i) {
        const auto press = kWpdAgentV3Presses[i];
        const auto name = WpdAgentV3PressName(press);
        const auto& got = on_state->presses[i];
        if (got.press != press) {
            fail(name, "the row is not in the place of the fixed table");
            continue;
        }
        switch (RuleOf(row, press)) {
        case Rule::own:
            if (got.allowed != off_state->presses[i].allowed || got.reason != off_state->presses[i].reason)
                fail(name, "the row is not the one of the session without the calibration");
            break;
        case Rule::stop_capture:
            if (!got.allowed || !got.reason.empty()) fail(name, "the row does not allow stopping the shot");
            break;
        case Rule::capture_running:
            if (got.allowed || got.reason != plain) fail(name, "the row does not say the sentence of a capture that runs");
            break;
        case Rule::calibrating:
            if (got.allowed || got.reason != calibrating) fail(name, "the row does not say the calibration's sentence");
            break;
        }
    }
    const auto& allowed = on_state->capture.allowed;
    switch (row.fixed) {
    case Rule::own:
        if (allowed.allowed != off_state->capture.allowed.allowed || allowed.code != off_state->capture.allowed.code ||
            allowed.reason != off_state->capture.allowed.reason)
            fail("capture.allowed", "not the one of the session without the calibration");
        if (on_state->capture.status != off_state->capture.status) fail("capture.status", "not the one of the session without the calibration");
        break;
    case Rule::stop_capture:
    case Rule::capture_running:
        if (allowed.allowed || allowed.code != Code::CaptureRunning || allowed.reason != plain)
            fail("capture.allowed", "not captureRunning with the sentence of a capture that runs");
        break;
    case Rule::calibrating:
        if (allowed.allowed || allowed.code != Code::CaptureRunning || allowed.reason != calibrating)
            fail("capture.allowed", "not captureRunning with the calibration's sentence");
        break;
    }
    if (shot && (on_state->capture.status == WpdAgentV3CaptureStatus::None || on_state->capture.status == WpdAgentV3CaptureStatus::Ended))
        fail("capture.status", "the shot is not a capture that runs");
    if (row.phase == RecalibrationPhase::composing) {
        const auto progress = capture_stage_text::DescribeProgress(capture_stage_text::Progress::Composing);
        const bool says = std::ranges::any_of(on_state->capture.rows, [&](const WpdAgentV3Row& capture_row) {
            return capture_row.kind == progress.kind && capture_row.text == progress.text;
        });
        if (on_state->capture.status != WpdAgentV3CaptureStatus::Composing || !says || !on_state->holds.empty())
            fail("capture.status", "the desk's composing is not said as a pair capture's composing (R0 decision 3)");
    } else if (holds_live && (on_state->capture.status != WpdAgentV3CaptureStatus::None || on_state->capture.result)) {
        fail("capture.status", "a step of the flow that holds the cameras' place is a capture");
    }

    // The presses. The side-effect-free ones first; StopLive and CapturePair last (they change Live or begin a capture).
    const std::array order{Press::StartLive, Press::StepPosition, Press::ReturnToAutomatic, Press::ReleaseCameraHold,
        Press::ApproveCaptureSettings, Press::AutoFocus, Press::FocusNear, Press::FocusFar, Press::AutoAdjust, Press::CameraSettings,
        Press::PrepareRecordingDestination, Press::SwapSides, Press::TurnCamera, Press::TurnBoth, Press::StopLive, Press::CaptureOne,
        Press::CapturePair};
    for (const auto press : order) {
        const auto name = WpdAgentV3PressName(press);
        const auto rule = RuleOf(row, press);
        const auto request = PressOf(press);
        const auto settings_before = rig.settings_on.presses;
        rig.pinned.kinds.clear();
        std::optional<Code> got;
        try {
            got = Direct(rig.on, request);
        } catch (const std::exception& error) {
            fail(name, std::string("the press threw: ") + error.what());
            continue;
        }
        if (got && !IsWpdAgentV3PressCodeOf(press, *got)) fail(name, "answered with a code the press may not carry: " + CodeName(got));
        // The kind the session asked the calibration for (the session's one switch, CalibrationKindOf). A press that a capture refuses first
        // never asks; every press outside a capture does.
        if (!rig.pinned.kinds.empty() && rig.pinned.kinds.back() != KindOf(press)) fail(name, "the calibration was asked in another kind");
        if (!shot && rig.pinned.kinds.empty()) fail(name, "the calibration was not asked about the press");
        switch (rule) {
        case Rule::own: {
            std::optional<Code> twin;
            try {
                twin = Direct(rig.off, request);
            } catch (const std::exception& error) {
                fail(name, std::string("the press threw in the session without the calibration: ") + error.what());
                break;
            }
            if (got != twin) fail(name, "answered " + CodeName(got) + ", the session without the calibration " + CodeName(twin));
            if (press == Press::StopLive && holds_live && got != Code::LiveNotRunning) fail(name, "Live is stopped: liveNotRunning");
            break;
        }
        case Rule::stop_capture:
            if (got) fail(name, "stopping the shot was refused with " + CodeName(got));
            break;
        case Rule::capture_running:
        case Rule::calibrating:
            if (got != Code::CaptureRunning) fail(name, "answered " + CodeName(got) + ", not captureRunning");
            if (press == Press::CameraSettings && rig.settings_on.presses != settings_before) fail(name, "the settings screen was reached");
            break;
        }
    }
    if (rig.gate_on.calls.load() != 0) fail("PrepareRecordingDestination", "a preparation was begun");

    // MoveAfArea is not offered by this Agent: the reader refuses it as an unknown press, and the code the table gives it must be one it may
    // carry when its part comes. CaptureOne is offered (the table's boundaries give freeze_one_camera) and is pressed in the order above, after
    // StopLive and before CapturePair, with the rule of the fixed column; its name here checks that the table's code is one it may carry.
    for (const auto press : {Press::MoveAfArea, Press::CaptureOne}) {
        if (row.fixed != Rule::own && !IsWpdAgentV3PressCodeOf(press, Code::CaptureRunning))
            fail(WpdAgentV3PressName(press), "captureRunning is not a code the press may carry");
    }
    // The presses of the placement (#463) are in the column of the presses that hold the cameras: where the calibration refuses CameraSettings it
    // refuses them, with the same code, and a press that is refused changes nothing (these two sessions have no placement to change).
    for (const auto press : {Press::SwapSides, Press::TurnCamera, Press::TurnBoth}) {
        if (RuleOf(row, press) != Rule::own && !IsWpdAgentV3PressCodeOf(press, Code::CaptureRunning))
            fail(WpdAgentV3PressName(press), "captureRunning is not a code the press may carry");
    }
}

void TestOtherPressTable() {
    std::vector<std::string> failures;
    for (const auto& row : kOtherPressTable) {
        try {
            RunOtherPressRow(row, failures);
        } catch (const std::exception& error) {
            failures.push_back(std::string(row.name) + ": " + error.what());
        }
    }
    if (failures.empty()) return;
    for (const auto& failure : failures) std::cerr << "T5 " << failure << '\n';
    throw std::runtime_error("T5: a cell of the table of the other presses does not hold (see the lines above)");
}

// The other way round (R0 §3.2): a Recalibration press while the settings screen reads or writes, while a pair capture runs and while a recording
// destination preparation holds the cameras is refused before the calibration is asked, whatever its action.
void TestRecalibrationRefusedByOtherWork() {
    const std::array actions{Action::Open, Action::ShootMat, Action::ShootDrawing, Action::Abort, Action::Use, Action::UseUnchecked,
        Action::Retake, Action::Quit, Action::Leave};
    const auto refused_all = [&](TableRig& rig, Code code, const char* message) {
        for (const auto action : actions) {
            if (Direct(rig.on, RecalibrationOf(action, 1, 1)) != code || rig.pinned.presses != 0) {
                std::cerr << "action: " << WpdAgentV3RecalibrationActionName(action) << '\n';
                throw std::runtime_error(message);
            }
        }
    };
    {
        TableRig rig;
        rig.settings_on.busy = true;
        refused_all(rig, Code::SettingsWriteHold, "a Recalibration press while the settings screen reads or writes is settingsWriteHold");
    }
    {
        TableRig rig;
        Check(!Direct(rig.on, PressOf(Press::CapturePair)) && rig.on.CapturePurpose() == WpdAgentCapturePurpose::pair,
            "the pair capture is taken while the calibration is idle");
        refused_all(rig, Code::CaptureRunning, "a Recalibration press while a pair capture runs is captureRunning");
    }
    {
        TableRig rig;
        Check(!Direct(rig.on, PressOf(Press::CaptureOne)) && rig.on.CapturePurpose() == WpdAgentCapturePurpose::one_camera,
            "the one-camera capture is taken while the calibration is idle");
        refused_all(rig, Code::CaptureRunning, "a Recalibration press while a one-camera capture runs is captureRunning");
    }
    {
        TableRig rig;
        rig.StopLiveOfBoth();
        Check(!Direct(rig.on, PressOf(Press::PrepareRecordingDestination)), "the preparation is taken while the calibration is idle");
        refused_all(rig, Code::CaptureRunning, "a Recalibration press while a preparation holds the cameras is captureRunning");
        rig.gate_on.Open();
        TickSessionUntil(rig.on, [&] {
            return rig.on.RecordingDestinationPreparation().status == WpdAgentV3RecordingDestinationPreparationStatus::Finished;
        }, "the preparation ends");
    }
}

// =====================================================================================================================
// T4: what each purpose does, and which ends are a capture result (R0 §5.2)
// =====================================================================================================================

// The rows of R0 §5.2 that a purpose decides when it is captured. `calibration_decided` is never a shot: the desk composes it (checked with the
// flow below); the capture of each purpose is held by agent_stage4_live_agreement_tests.cpp, which counts what the frozen capture calls.
struct PurposeRow {
    WpdAgentCapturePurpose purpose;
    const char* name;
    bool composed_at_capture;     // 撮った時の合成
    bool level_measured;          // 水準の測り（マットの傾き）
    bool given_to_live_view;      // ApplyVerifiedReview（ライブの位置へ当てる）
};
const std::array<PurposeRow, 5> kPurposeTable{{
    {WpdAgentCapturePurpose::pair, "pair", true, true, true},
    {WpdAgentCapturePurpose::calibration_mat, "calibration_mat", false, false, false},
    {WpdAgentCapturePurpose::calibration_drawing, "calibration_drawing", false, false, false},
    {WpdAgentCapturePurpose::calibration_decided, "calibration_decided", false, false, false},
    {WpdAgentCapturePurpose::one_camera, "one_camera", false, false, false},
}};

void TestPurposeTable() {
    std::vector<std::string> failures;
    for (const auto& row : kPurposeTable) {
        if (ShouldComposeAtCapture(row.purpose) != row.composed_at_capture) failures.push_back(std::string(row.name) + ": composed at capture");
        if (ShouldMeasureTilt(row.purpose) != row.level_measured) failures.push_back(std::string(row.name) + ": level measured");
        if (ShouldApplyVerifiedReview(row.purpose) != row.given_to_live_view) failures.push_back(std::string(row.name) + ": given to the live view");
    }
    if (failures.empty()) return;
    for (const auto& failure : failures) std::cerr << "T4 " << failure << '\n';
    throw std::runtime_error("T4: a purpose does not do what R0 §5.2 says (see the lines above)");
}

// The four places of the session that tell a purpose from the others (the Recalibration press while a capture runs, the calibration's
// connection, the choice of the freeze, the finish) for each way a capture begins. A pair capture and a one-camera capture are not
// calibration shots: the first is refused a Recalibration press with captureRunning, each freezes through its own boundary, and each shows its
// result; a calibration shot is the flow's, freezes through the calibration boundary and shows no result.
void TestPurposeAtTheSessionSpots() {
    struct Row {
        const char* name;
        bool pair_press;
        bool one_camera_press;
    };
    const std::array<Row, 3> rows{{{"pair", true, false}, {"one_camera", false, true}, {"calibration_mat", false, false}}};
    for (const auto& row : rows) {
        TableRig rig;
        g_freezes = {};
        const auto ended = [&] {
            const auto state = StateOf(rig.on);
            return state && state->capture.status == WpdAgentV3CaptureStatus::Ended;
        };
        if (row.pair_press) {
            Check(!Direct(rig.on, PressOf(Press::CapturePair)), "the pair capture is taken");
            Check(g_freezes.pair == 1 && g_freezes.calibration == 0 && g_freezes.one_camera == 0, "a pair capture freezes through freeze_capture");
        } else if (row.one_camera_press) {
            Check(!Direct(rig.on, PressOf(Press::CaptureOne)), "the one-camera capture is taken");
            Check(g_freezes.pair == 0 && g_freezes.calibration == 0 && g_freezes.one_camera == 1,
                "a one-camera capture freezes through freeze_one_camera");
        } else {
            rig.pinned.phase = RecalibrationPhase::guide;
            Check(!Direct(rig.on, RecalibrationOf(Action::ShootMat, 1)) && rig.on.CapturePurpose() == WpdAgentCapturePurpose::calibration_mat,
                "a calibration shot is begun through the flow");
            Check(g_freezes.pair == 0 && g_freezes.calibration == 1 && g_freezes.one_camera == 0,
                "a calibration shot freezes through freeze_calibration_capture");
        }
        // While any of the three runs, both capture presses are refused with the same code.
        Check(Direct(rig.on, PressOf(Press::CapturePair)) == Code::CaptureRunning &&
            Direct(rig.on, PressOf(Press::CaptureOne)) == Code::CaptureRunning, "a running capture refuses both presses with captureRunning");
        if (row.name == std::string("calibration_mat")) continue;
        // The first, the Recalibration press is refused before the flow is asked, for a pair and for one camera.
        const auto presses_before = rig.pinned.presses;
        Check(Direct(rig.on, RecalibrationOf(Action::Open, 1, 1)) == Code::CaptureRunning && rig.pinned.presses == presses_before,
            "a Recalibration press during a pair or one-camera capture is refused before the flow is asked");
        TickSessionUntil(rig.on, ended, "the capture ends");
        const auto state = StateOf(rig.on);
        Check(state && state->capture.result, "a pair and a one-camera capture show their result");
        const auto& result = *state->capture.result;
        if (row.one_camera_press) {
            Check(rig.on.CapturePurpose() == WpdAgentCapturePurpose::one_camera && result.one_camera == "CAM-A" &&
                result.kind == WpdAgentV3ResultKind::OriginalsOnly && result.images.size() == 1 &&
                result.images.front().camera_alias == std::optional<std::string>("CAM-A") &&
                result.choices == std::vector<WpdAgentV3Choice>{WpdAgentV3Choice::Retake} && result.warnings.empty(),
                "the result of a one-camera capture names its camera, has its one original and offers the retake alone");
        } else {
            Check(rig.on.CapturePurpose() == WpdAgentCapturePurpose::pair && !result.one_camera.has_value(),
                "the result of a pair capture is the pair's and names no camera");
        }
    }
}

// The four rows that the limit of the rows of a result never drops (V3 document, the rows of a composite of the calibration; R0 invariant 7):
// result, unconfirmed, calibrationMark and calibration, in this order, whatever the order they were given in; a row of any other kind makes
// room for them and is not added to a full list. The row that says which revision the composite was made with (calibrationRevision) is kept
// the same way, right after calibration, and the answer of AddResultRow says whether a row was placed.
void TestResultRowsKeptAtTheLimit() {
    namespace desk = wpd_agent_recalibration_desk_detail;
    const auto filler = [](std::size_t index) {
        std::string text = "記録の知らせ";
        for (std::size_t i = 0; i <= index; ++i) text += "あ";
        return text;
    };
    const std::vector<std::string> kept{"result", "unconfirmed", "calibrationMark", "calibration"};
    for (const bool calibration_first : {false, true}) {
        WpdAgentV3Result result;
        result.kind = WpdAgentV3ResultKind::Composite;
        result.rows.push_back({"result", "合成しました"});
        for (std::size_t i = 0; result.rows.size() < kWpdAgentV3MaxRows; ++i) result.rows.push_back({"registration", filler(i)});
        const auto others = result.rows.size() - 1;
        if (calibration_first) {
            desk::AddResultRow(result, "calibration", RecalibrationNotCalibratedText(false));
            Check(desk::AddComposedOnUncheckedRow(result, RecalibrationMarkState::unchecked), "the mark is given to a composite");
            desk::AddResultRow(result, "unconfirmed", "位置は未確認です");
        } else {
            desk::AddResultRow(result, "unconfirmed", "位置は未確認です");
            Check(desk::AddComposedOnUncheckedRow(result, RecalibrationMarkState::unchecked), "the mark is given to a composite");
            desk::AddResultRow(result, "calibration", RecalibrationNotCalibratedText(false));
        }
        desk::AddResultRow(result, "registration", "あとから足した知らせ");
        Check(result.rows.size() == kWpdAgentV3MaxRows, "the result stays at the limit of the rows");
        for (std::size_t i = 0; i < kept.size(); ++i)
            Check(result.rows[i].kind == kept[i], "the four kept rows come first, in their order");
        Check(result.rows[2].text == RecalibrationComposedOnUncheckedRow(RecalibrationMarkState::unchecked).value_or(std::string{}) &&
            result.rows[3].text == RecalibrationNotCalibratedText(false), "the kept rows keep their sentences");
        // The rows that made room are the last of the others; the others that stay keep their order; the late row was not added.
        const auto stayed = kWpdAgentV3MaxRows - kept.size();
        Check(stayed == others - 3, "three of the other rows made room for the three kept rows");
        for (std::size_t i = 0; i < stayed; ++i)
            Check(result.rows[kept.size() + i].text == filler(i), "the other rows that stay are the first ones, in their order");
    }
    // The row calibrationRevision is given after calibration and before the mark in the compose order of the desk (calibration, calibrationRevision,
    // calibrationMark); a full list of the longest composite (result, unconfirmed and fourteen others) keeps all five kept rows and drops the
    // last three of the others, and a row of another kind given after them is not added (its answer is false).
    {
        const std::vector<std::string> kept_with_revision{"result", "unconfirmed", "calibrationMark", "calibration", "calibrationRevision"};
        const auto revision_sentence = RecalibrationComposedOnInForceRevisionText(3);
        WpdAgentV3Result result;
        result.kind = WpdAgentV3ResultKind::Composite;
        result.rows.push_back({"result", "合成しました"});
        result.rows.push_back({"unconfirmed", "位置は未確認です"});
        for (std::size_t i = 0; result.rows.size() < kWpdAgentV3MaxRows; ++i) result.rows.push_back({"registration", filler(i)});
        Check(result.rows.size() == kWpdAgentV3MaxRows, "the list of the longest composite is full before the rows of the calibration");
        Check(desk::AddResultRow(result, "calibration", RecalibrationNotCalibratedText(false)), "a full list gives room to the row calibration");
        Check(desk::AddResultRow(result, "calibrationRevision", revision_sentence), "a full list gives room to the row calibrationRevision");
        Check(desk::AddComposedOnUncheckedRow(result, RecalibrationMarkState::unchecked), "the mark is given to the full composite");
        Check(!desk::AddResultRow(result, "registration", "あとから足した知らせ"), "a row of another kind is not added to the full list");
        Check(result.rows.size() == kWpdAgentV3MaxRows, "the result stays at the limit of the rows");
        for (std::size_t i = 0; i < kept_with_revision.size(); ++i)
            Check(result.rows[i].kind == kept_with_revision[i], "the five kept rows come first, in their order, the revision after calibration");
        Check(result.rows[4].text == revision_sentence, "the row calibrationRevision keeps its sentence");
        for (std::size_t i = kept_with_revision.size(); i < result.rows.size(); ++i)
            Check(result.rows[i].text == filler(i - kept_with_revision.size()), "the other rows that stay are the first ones, in their order");
        // The row stands after the kept rows and before the others when the list has room, too.
        WpdAgentV3Result roomy;
        roomy.kind = WpdAgentV3ResultKind::Composite;
        roomy.rows.push_back({"result", "合成しました"});
        roomy.rows.push_back({"unconfirmed", "位置は未確認です"});
        roomy.rows.push_back({"registration", filler(0)});
        Check(desk::AddResultRow(roomy, "calibrationRevision", revision_sentence) && roomy.rows.size() == 4 &&
            roomy.rows[2].kind == "calibrationRevision" && roomy.rows[3].kind == "registration", "the row calibrationRevision goes before the other rows");
    }
    // The mark is given only to a composite that was made, and only on the side of unchecked.
    for (const auto mark : {RecalibrationMarkState::checked, RecalibrationMarkState::not_calibrated}) {
        WpdAgentV3Result composite;
        composite.kind = WpdAgentV3ResultKind::Composite;
        composite.rows.push_back({"result", "合成しました"});
        Check(!desk::AddComposedOnUncheckedRow(composite, mark) && composite.rows.size() == 1, "a checked or absent mark gives no row");
    }
    for (const auto mark : {RecalibrationMarkState::unchecked, RecalibrationMarkState::line_not_met, RecalibrationMarkState::unknown}) {
        WpdAgentV3Result composite;
        composite.kind = WpdAgentV3ResultKind::Composite;
        composite.rows.push_back({"result", "合成しました"});
        Check(desk::AddComposedOnUncheckedRow(composite, mark) && composite.rows.size() == 2 && composite.rows[1].kind == "calibrationMark",
            "a mark on the side of unchecked gives the row calibrationMark");
        WpdAgentV3Result originals;
        originals.kind = WpdAgentV3ResultKind::OriginalsOnly;
        originals.rows.push_back({"result", "元の写真だけを保存しました"});
        Check(!desk::AddComposedOnUncheckedRow(originals, mark) && originals.rows.size() == 1, "a result that is not a composite gets no mark");
    }
}

// #304: the notice of a hold is never left out and never makes the rows of a result longer than the limit. The count of AppendHoldNotice
// (wpd_camera_agent_v3_capture.hpp): a composite holds 15 rows at most before the notice, so with it the list is full and not over. The rows
// that come after (the mark of the calibration, the warning of settings that were not approved) make room with another row, never with the
// notice. When the list is already full (not the case of today's rows), the notice drops the newest other row first, the row that says the
// originals stand as shot for a result that offers its originals, and the other rows keep their order.
void TestHoldNoticeStaysAtTheLimit() {
    namespace capture = wpd_agent_still_capture_detail;
    namespace desk = wpd_agent_recalibration_desk_detail;
    namespace session = wpd_agent_v3_session_detail;
    const auto notice = capture_stage_text::DescribeResult(capture_stage_text::ResultReason::HoldNotice);
    Check(notice.size() == 1U && notice.front().kind == "holdNotice", "the notice of a hold is one row of its own kind");
    const auto count_of = [](const WpdAgentV3Result& result, std::string_view kind) {
        return static_cast<std::size_t>(std::ranges::count_if(result.rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; }));
    };
    // The count: a composite of the most rows (the result, unconfirmed, the 7 lines of the registration, tolerance, the 3 notes, the row of a
    // placement that was not calibrated and the row of a remake that is refused) and the notice reach the limit and do not pass it.
    constexpr std::size_t kMostCompositeRows = 15;
    static_assert(kMostCompositeRows + 1 <= kWpdAgentV3MaxRows, "a composite of the most rows and the notice fit the limit");
    WpdAgentV3Result composite;
    composite.kind = WpdAgentV3ResultKind::Composite;
    composite.rows.push_back({"result", "両方のカメラの写真を撮り、つないだ画像を作りました"});
    composite.rows.push_back({"unconfirmed", "位置は未確認です"});
    for (int i = 0; i < 7; ++i) composite.rows.push_back({"registration", "登録の行" + std::to_string(i)});
    composite.rows.push_back({"tolerance", "許容の行"});
    for (int i = 0; i < 3; ++i) composite.rows.push_back({"warningNote", "知らせの行" + std::to_string(i)});
    composite.rows.push_back({"uncalibratedLayout", std::string(rig_layout_text::kResultNotCalibratedRow)});
    composite.rows.push_back({"remakeRefused", std::string(rig_layout_text::kRemakeRefusedDraft)});
    Check(composite.rows.size() == kMostCompositeRows, "the composite of the most rows has 15 rows");
    const auto before_notice = composite.rows;
    capture::AppendHoldNotice(composite);
    Check(composite.rows.size() == kWpdAgentV3MaxRows && composite.rows.back().kind == "holdNotice" &&
              std::equal(before_notice.begin(), before_notice.end(), composite.rows.begin(),
                  [](const WpdAgentV3Row& a, const WpdAgentV3Row& b) { return a.kind == b.kind && a.text == b.text; }),
        "with the notice the list is full, and no other row was dropped for it");
    // The mark of the calibration (the job of the pair) makes room with the newest other row, not with the notice.
    Check(desk::AddComposedOnUncheckedRow(composite, RecalibrationMarkState::unchecked), "the mark is given to the full composite");
    Check(composite.rows.size() == kWpdAgentV3MaxRows && count_of(composite, "holdNotice") == 1U && composite.rows.back().kind == "holdNotice",
        "the mark did not drop the notice of the hold");
    Check(count_of(composite, "remakeRefused") == 0U && count_of(composite, "uncalibratedLayout") == 1U,
        "the mark dropped the newest row that may be dropped (the remake that is refused)");
    // The warning of settings that were not approved (#458) does the same.
    session::AddSettingsUnapprovedRow(composite);
    Check(composite.rows.size() == kWpdAgentV3MaxRows && count_of(composite, "holdNotice") == 1U &&
              count_of(composite, capture_stage_text::kSettingsUnapprovedRowKind) == 1U,
        "the warning of the settings did not drop the notice of the hold");

    // A full list (not made by today's rows): the notice drops the newest row that may be dropped (RowToGiveUp, the one choice of the row that
    // gives way). The row of the originals as shot is of the kind "result", a kept kind, so it stays and the newest "reason" row goes (#304:
    // before, the newest row of any kind went, which was this row).
    WpdAgentV3Result originals;
    originals.kind = WpdAgentV3ResultKind::OriginalsOnly;
    originals.rows.push_back({"result", "撮影できませんでした。もう一度撮影してください"});
    for (std::size_t i = 0; originals.rows.size() + 1 < kWpdAgentV3MaxRows; ++i) originals.rows.push_back({"reason", "行" + std::to_string(i)});
    originals.rows.push_back({"result", std::string(rig_layout_text::kResultOriginalsAsShotDraft)});
    Check(originals.rows.size() == kWpdAgentV3MaxRows, "the list of the originals is full");
    auto kept = originals.rows;
    kept.erase(kept.end() - 2);
    capture::AppendHoldNotice(originals);
    Check(originals.rows.size() == kWpdAgentV3MaxRows && originals.rows.back().kind == "holdNotice" &&
              std::ranges::any_of(originals.rows, [](const WpdAgentV3Row& row) { return row.text == rig_layout_text::kResultOriginalsAsShotDraft; }) &&
              std::ranges::none_of(originals.rows, [](const WpdAgentV3Row& row) { return row.text == "行13"; }),
        "a full list drops the newest row of a kind that may be dropped for the notice, and keeps the row of the originals as shot");
    Check(std::equal(kept.begin(), kept.end(), originals.rows.begin(),
              [](const WpdAgentV3Row& a, const WpdAgentV3Row& b) { return a.kind == b.kind && a.text == b.text; }),
        "the other rows keep their order");
    // A second notice on the full list drops the next newest row that may be dropped, never the first notice.
    capture::AppendHoldNotice(originals);
    Check(originals.rows.size() == kWpdAgentV3MaxRows && count_of(originals, "holdNotice") == 2U &&
              std::ranges::none_of(originals.rows, [](const WpdAgentV3Row& row) { return row.text == "行12"; }),
        "a second notice drops another row, not the first notice");
    // A full list in which every row is of a kept kind: the notice is still never left out, and takes the place of the newest of them.
    WpdAgentV3Result all_kept;
    all_kept.rows.assign(kWpdAgentV3MaxRows, WpdAgentV3Row{"calibration", "校正の行"});
    all_kept.rows.front() = {"result", "合成しました"};
    capture::AppendHoldNotice(all_kept);
    Check(all_kept.rows.size() == kWpdAgentV3MaxRows && all_kept.rows.back().kind == "holdNotice" && count_of(all_kept, "holdNotice") == 1U &&
              all_kept.rows.front().kind == "result",
        "a list of kept rows only still takes the notice, in place of its newest row");
    // The one choice of the row that gives way: the newest row that is neither a notice nor of a kept kind, else (when asked) the newest
    // row that is not a notice, else none.
    const std::vector<WpdAgentV3Row> choose{{"result", "a"}, {"reason", "b"}, {"holdNotice", "c"}, {"calibration", "d"}, {"holdNotice", "e"}};
    Check(capture::RowToGiveUp(choose, false) == std::optional<std::size_t>(1U) && capture::RowToGiveUp(choose, true) == std::optional<std::size_t>(1U),
        "the row that gives way is the newest of a kind that may be dropped, never a notice");
    const std::vector<WpdAgentV3Row> only_kept{{"result", "a"}, {"holdNotice", "b"}, {"calibration", "c"}};
    Check(!capture::RowToGiveUp(only_kept, false) && capture::RowToGiveUp(only_kept, true) == std::optional<std::size_t>(2U),
        "with kept rows only, nothing gives way unless the caller asks for a kept row, and then it is the newest");
    // The desk of the calibration ranks the rows by its own table (wpd_agent_recalibration_desk.hpp, ResultRowRank, which also says where a row
    // stands); the rows it never drops are the kept kinds of IsKeptResultRowKind, but for the two kinds that a composite of the desk never has
    // (the row of a remade version and the warning of unapproved settings).
    for (const std::string_view kind : {"result", "unconfirmed", "calibrationMark", "calibration", "calibrationRevision", "registration", "tolerance",
             "warningNote", "uncalibratedLayout", "remakeRefused", "holdNotice", "handNotice", "settingsWarning", "reason", "originals"})
        Check((desk::ResultRowRank(kind) < 4) == capture::IsKeptResultRowKind(kind), "the desk and the capture keep the same kinds of rows");
    Check(capture::IsKeptResultRowKind("revision") && capture::IsKeptResultRowKind(capture_stage_text::kSettingsUnapprovedRowKind) &&
              desk::ResultRowRank("revision") == 4 && desk::ResultRowRank(capture_stage_text::kSettingsUnapprovedRowKind) == 4,
        "the two kinds that only the capture's own rows have are kept by the capture and ranked after the others by the desk");
    const std::vector<WpdAgentV3Row> no_rows;
    const std::vector<WpdAgentV3Row> only_notices(2U, WpdAgentV3Row{"holdNotice", "a"});
    Check(!capture::RowToGiveUp(no_rows, true) && !capture::RowToGiveUp(only_notices, true), "an empty list or a list of notices gives nothing");
    // A list with room takes the notice at its end and drops nothing.
    WpdAgentV3Result roomy;
    roomy.rows.push_back({"result", "撮影できませんでした。もう一度撮影してください"});
    capture::AppendHoldNotice(roomy);
    Check(roomy.rows.size() == 2U && roomy.rows[0].kind == "result" && roomy.rows[1].kind == "holdNotice" &&
              roomy.rows[1].text == notice.front().text,
        "a list with room takes the notice at its end, as before");
}

// #304: a version remade from the saved photos carries the rows that the capture added after its composite (CarryCaptureRows), and the notice
// of a hold is never the one left out. The count that says when the list is full: the rows that a remake makes by itself are the result 1,
// unconfirmed 1, revision 1, the registration lines 7 at most, tolerance 1 and the notes 3 at most = 14 (a pair capture gives its composite
// an empty list of rows); the calibrationMark and the warning of settings that were not approved never come together (the first is a
// calibration's composite, the second is any other pair capture's), so 15 at most with one of them and 16 = the limit with the notice. The row
// "uncalibratedLayout" (a placement whose condition was not calibrated) is carried too, and with it the list would be one over, so it takes no
// place that the notice still needs.
void TestCarryKeepsTheHoldNotice() {
    namespace session = wpd_agent_v3_session_detail;
    const std::string unapproved(capture_stage_text::kSettingsUnapprovedRowKind);
    const auto kinds_of = [](const WpdAgentV3Result& result) {
        std::vector<std::string> kinds;
        for (const auto& row : result.rows) kinds.push_back(row.kind);
        return kinds;
    };
    const auto count_of = [](const WpdAgentV3Result& result, std::string_view kind) {
        return static_cast<std::size_t>(std::ranges::count_if(result.rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; }));
    };
    // The rows that a remake makes by itself, `registration` lines of the registration and `notes` notes.
    const auto remade_with = [](std::size_t registration, std::size_t notes) {
        WpdAgentV3Result remade;
        remade.rows.push_back({"result", "両方のカメラの写真を撮り、つないだ画像を作りました"});
        remade.rows.push_back({"unconfirmed", "位置は未確認です"});
        remade.rows.push_back({"revision", "これは作り直した 2 版目です"});
        for (std::size_t i = 0; i < registration; ++i) remade.rows.push_back({"registration", "登録の行" + std::to_string(i)});
        remade.rows.push_back({"tolerance", "許容の行"});
        for (std::size_t i = 0; i < notes; ++i) remade.rows.push_back({"warningNote", "知らせの行" + std::to_string(i)});
        return remade;
    };
    const auto shown_with = [](std::initializer_list<std::string_view> kinds) {
        WpdAgentV3Result shown;
        shown.rows.push_back({"result", "両方のカメラの写真を撮り、つないだ画像を作りました"});
        for (const auto kind : kinds) shown.rows.push_back({std::string(kind), "元の版の行（" + std::string(kind) + "）"});
        return shown;
    };
    constexpr std::size_t kMostRemadeRows = 14;
    Check(remade_with(7, 3).rows.size() == kMostRemadeRows && kMostRemadeRows + 1 + 1 <= kWpdAgentV3MaxRows,
        "a remade version of the most rows, one of the two marks and the notice fit the limit");

    // The most rows with the warning of unapproved settings: the row of the hand and of the settings wait for the notice, the notice takes the
    // last place, and the row of an uncalibrated placement (a warning, U4 of #464) takes its place from the newest note of the version.
    {
        auto remade = remade_with(7, 3);
        const auto shown = shown_with({unapproved, "uncalibratedLayout", "holdNotice", "handNotice", "settingsWarning"});
        session::CarryCaptureRows(shown, remade);
        Check(remade.rows.size() == kWpdAgentV3MaxRows && remade.rows.back().kind == "holdNotice" && count_of(remade, "holdNotice") == 1U,
            "a remade version of the most rows keeps the notice of the hold");
        Check(count_of(remade, unapproved) == 1U && remade.rows[3].kind == unapproved && remade.rows[2].kind == "revision",
            "the warning of unapproved settings is right after the leading rows that are never dropped");
        Check(count_of(remade, "handNotice") == 0U && count_of(remade, "settingsWarning") == 0U,
            "the rows that wait for room and find none are left out, not the notice");
        Check(count_of(remade, "uncalibratedLayout") == 1U && remade.rows[kWpdAgentV3MaxRows - 2U].kind == "uncalibratedLayout",
            "the warning of an uncalibrated placement is carried, right before the notice");
        Check(count_of(remade, "warningNote") == 2U && count_of(remade, "registration") == 7U && count_of(remade, "tolerance") == 1U,
            "the newest note of the version gave its place to the warning; the registration lines and the tolerance stayed");
    }
    // The same with the mark of the calibration, in the place after the row of the version.
    {
        auto remade = remade_with(7, 3);
        const auto shown = shown_with({"calibrationMark", "holdNotice", "handNotice"});
        session::CarryCaptureRows(shown, remade);
        Check(remade.rows.size() == kWpdAgentV3MaxRows && remade.rows.back().kind == "holdNotice" && remade.rows[3].kind == "calibrationMark" &&
                  remade.rows[2].kind == "revision" && count_of(remade, "handNotice") == 0U,
            "the mark of the calibration and the notice are both carried by a version of the most rows");
    }
    // The row of an uncalibrated placement is carried when the list has room for it and the notice, in the order the version shown had.
    {
        auto remade = remade_with(3, 0);
        const auto shown = shown_with({"uncalibratedLayout", "holdNotice", "handNotice", "settingsWarning"});
        session::CarryCaptureRows(shown, remade);
        const auto kinds = kinds_of(remade);
        Check(kinds.size() == 7U + 4U && std::ranges::equal(std::vector<std::string>(kinds.end() - 4, kinds.end()),
                  std::vector<std::string>{"uncalibratedLayout", "holdNotice", "handNotice", "settingsWarning"}),
            "with room, the rows that the capture added come back at the end in the order they had");
        Check(remade.rows[kinds.size() - 4].text == "元の版の行（uncalibratedLayout）", "the sentence of a carried row is not changed");
    }
    // Two places left take the row of the uncalibrated placement and the notice; one place left takes the notice alone.
    {
        auto two_places = remade_with(7, 3);
        Check(two_places.rows.size() == kMostRemadeRows, "the premise: the most rows of a remake leave two places");
        session::CarryCaptureRows(shown_with({"uncalibratedLayout", "holdNotice"}), two_places);
        Check(two_places.rows.size() == kWpdAgentV3MaxRows && count_of(two_places, "uncalibratedLayout") == 1U &&
                  two_places.rows.back().kind == "holdNotice" && two_places.rows[kWpdAgentV3MaxRows - 2U].kind == "uncalibratedLayout",
            "with two places left the row of the uncalibrated placement and the notice both come, in their order");
        auto one_place = remade_with(7, 3);
        one_place.rows.push_back({"warningNote", "埋めの行"});
        session::CarryCaptureRows(shown_with({"uncalibratedLayout", "holdNotice"}), one_place);
        // U4 of #464: with one place left the warning of the placement still comes; the newest row that may be dropped (the filler) gives way.
        Check(one_place.rows.size() == kWpdAgentV3MaxRows && one_place.rows.back().kind == "holdNotice" && count_of(one_place, "uncalibratedLayout") == 1U &&
                  one_place.rows[kWpdAgentV3MaxRows - 2U].kind == "uncalibratedLayout" && count_of(one_place, "warningNote") == 3U &&
                  std::ranges::none_of(one_place.rows, [](const WpdAgentV3Row& row) { return row.text == "埋めの行"; }),
            "with one place left the warning of the placement and the notice both come, and the filler row gave its place");
    }
    // U4 of #464: a version that is already full of rows that may be dropped gives up as many as the warning and the notice need, never the
    // warning it has just made room for, and the rows that the version needs (the result, unconfirmed, revision, the registration) stay.
    {
        auto full = remade_with(7, 3);
        while (full.rows.size() < kWpdAgentV3MaxRows) full.rows.push_back({"warningNote", "埋めの行"});
        session::CarryCaptureRows(shown_with({"uncalibratedLayout", "holdNotice"}), full);
        Check(full.rows.size() == kWpdAgentV3MaxRows && full.rows.back().kind == "holdNotice" && count_of(full, "uncalibratedLayout") == 1U &&
                  full.rows[kWpdAgentV3MaxRows - 2U].kind == "uncalibratedLayout" && count_of(full, "warningNote") == 3U &&
                  count_of(full, "registration") == 7U && count_of(full, "revision") == 1U,
            "a full version gives up two rows of its own for the warning of the placement and the notice, and keeps both");
    }
    // A placement that was calibrated has no such row: nothing is dropped and nothing changes (the rows come back at the end, in order).
    {
        auto remade = remade_with(7, 3);
        const auto before = remade.rows;
        session::CarryCaptureRows(shown_with({"holdNotice", "handNotice"}), remade);
        Check(remade.rows.size() == before.size() + 2U && std::ranges::equal(std::span(remade.rows).first(before.size()), before, {}, &WpdAgentV3Row::text,
                  &WpdAgentV3Row::text) && remade.rows[before.size()].kind == "holdNotice" && remade.rows[before.size() + 1U].kind == "handNotice",
            "without the row of an uncalibrated placement the rows of the version stay and the carried rows are added as before");
    }
    // Nothing that may be dropped (every row is of a kept kind): the warning of the placement is left out, and the list stays as it was.
    {
        WpdAgentV3Result remade;
        remade.rows.assign(kWpdAgentV3MaxRows, WpdAgentV3Row{"calibration", "校正の行"});
        const auto before = remade.rows;
        session::CarryCaptureRows(shown_with({"uncalibratedLayout"}), remade);
        Check(count_of(remade, "uncalibratedLayout") == 0U && std::ranges::equal(remade.rows, before, {}, &WpdAgentV3Row::text, &WpdAgentV3Row::text),
            "with nothing that may be dropped the warning of the placement is left out and no row is lost for nothing");
    }
    // A list that is already full (not made by today's rows, the rig of agent_stage3_capture_tests pads one): the notice gives up the last row
    // that may be dropped, as the mark does, and the rows that are never dropped stay.
    {
        auto remade = remade_with(7, 3);
        while (remade.rows.size() < kWpdAgentV3MaxRows) remade.rows.push_back({"warningNote", "埋めの行"});
        const auto shown = shown_with({"calibrationMark", unapproved, "holdNotice", "handNotice"});
        session::CarryCaptureRows(shown, remade);
        Check(remade.rows.size() == kWpdAgentV3MaxRows && remade.rows.back().kind == "holdNotice" && count_of(remade, "holdNotice") == 1U,
            "a full version still takes the notice of the hold");
        Check(count_of(remade, "calibrationMark") == 1U && count_of(remade, unapproved) == 1U && count_of(remade, "revision") == 1U &&
                  count_of(remade, "result") == 1U && count_of(remade, "unconfirmed") == 1U && count_of(remade, "handNotice") == 0U,
            "the rows that are never dropped stay, both marks come, and the row of the hand is left out");
    }
    // A notice that the version already has is not added twice, and a second call adds nothing.
    {
        auto remade = remade_with(2, 0);
        remade.rows.push_back({"holdNotice", "元の版の行（holdNotice）"});
        const auto shown = shown_with({"holdNotice"});
        session::CarryCaptureRows(shown, remade);
        session::CarryCaptureRows(shown, remade);
        Check(count_of(remade, "holdNotice") == 1U, "the notice is carried once");
    }
    // U3 of #464: a list of rows of kept kinds only. The notice is a notice of safety, so it is carried as AppendHoldNotice puts it on the
    // version shown (RowToGiveUp with a kept row allowed): it takes the place of the newest row, and the other rows stay as they were.
    {
        WpdAgentV3Result remade;
        remade.rows.assign(kWpdAgentV3MaxRows, WpdAgentV3Row{"calibration", "校正の行"});
        remade.rows.front() = {"result", "合成しました"};
        const auto before = remade.rows;
        session::CarryCaptureRows(shown_with({"holdNotice"}), remade);
        Check(remade.rows.size() == kWpdAgentV3MaxRows && count_of(remade, "holdNotice") == 1U && remade.rows.back().kind == "holdNotice" &&
                  std::ranges::equal(std::span(remade.rows).first(kWpdAgentV3MaxRows - 1U), std::span(before).first(kWpdAgentV3MaxRows - 1U), {},
                      &WpdAgentV3Row::text, &WpdAgentV3Row::text),
            "with kept rows only the notice still comes, in place of the newest of them, and the others are not touched");
        // The same version as AppendHoldNotice leaves it: the two functions make the same choice for the same rows.
        WpdAgentV3Result appended;
        appended.rows = before;
        wpd_agent_still_capture_detail::AppendHoldNotice(appended);
        Check(std::ranges::equal(appended.rows, remade.rows, {}, &WpdAgentV3Row::kind, &WpdAgentV3Row::kind),
            "the carry and the notice of the capture leave the same kinds of rows for the same rows");
    }
    // Rows of a hold that is already there are not changed by a second carry (a version that has the notice takes no other row for it).
    {
        auto remade = remade_with(7, 3);
        remade.rows.push_back({"holdNotice", "元の版の行（holdNotice）"});
        const auto before = remade.rows;
        session::CarryCaptureRows(shown_with({"uncalibratedLayout", "holdNotice"}), remade);
        Check(count_of(remade, "holdNotice") == 1U && count_of(remade, "uncalibratedLayout") == 1U && remade.rows.size() == kWpdAgentV3MaxRows &&
                  remade.rows.back().kind == "uncalibratedLayout" && std::ranges::equal(std::span(remade.rows).first(before.size()), before, {},
                      &WpdAgentV3Row::text, &WpdAgentV3Row::text),
            "a notice the version already has is kept and the warning of the placement is added after it");
    }
}

// The row `calibration` of a composite of the calibration: exactly one, with the sentence given, and the kept rows ahead of every other row.
void CheckCalibrationRow(const WpdAgentV3Result& result, const std::string& sentence, const char* where) {
    const auto fail = [where](const char* what) { throw std::runtime_error(std::string(where) + ": " + what); };
    const auto rows = std::ranges::count_if(result.rows, [](const WpdAgentV3Row& row) { return row.kind == "calibration"; });
    if (rows != 1) fail("the composite does not have exactly one row calibration");
    const auto row = std::ranges::find_if(result.rows, [](const WpdAgentV3Row& item) { return item.kind == "calibration"; });
    if (sentence.empty() || row->text != sentence) fail("the row calibration does not say the sentence of the flow's end");
    const auto rank = [](const std::string& kind) { return wpd_agent_recalibration_desk_detail::ResultRowRank(kind); };
    for (std::size_t i = 1; i < result.rows.size(); ++i)
        if (rank(result.rows[i - 1].kind) > rank(result.rows[i].kind)) fail("a kept row stands after a row of another kind");
}

// =====================================================================================================================
// The purpose pair with the calibration at idle (or in a step that leaves the presses to their own rules)
// =====================================================================================================================

// The state of the session with the calibration against the session without it, at one moment: the fixed table of presses (every row: in idle,
// in the guide and while the flow waits for the drawing, R0 §3.3 leaves the eleven presses of the table to their own rules), the cameras, the
// capture (status, allowed with its code and sentence, rows by kind and sentence, the result), the holds and the settings.
void ComparePairStates(V3Session& on, V3Session& off, const std::string& where) {
    const auto fail = [&where](const char* what) { throw std::runtime_error(where + ": " + what); };
    const auto a = StateOf(on);
    const auto b = StateOf(off);
    if (!a || !b) fail("a session refused its own state");
    if (a->presses.size() != kWpdAgentV3Presses.size() || b->presses.size() != kWpdAgentV3Presses.size()) fail("the table of presses does not have its fixed rows");
    for (std::size_t i = 0; i < a->presses.size(); ++i)
        if (a->presses[i].press != b->presses[i].press || a->presses[i].allowed != b->presses[i].allowed || a->presses[i].reason != b->presses[i].reason)
            fail("a press of the table is answered otherwise");
    if (a->cameras.size() != b->cameras.size()) fail("the cameras differ");
    for (std::size_t i = 0; i < a->cameras.size() && i < b->cameras.size(); ++i)
        if (a->cameras[i].alias != b->cameras[i].alias || a->cameras[i].state != b->cameras[i].state) fail("a camera's state differs");
    if (a->capture.status != b->capture.status) fail("the capture status differs");
    if (a->capture.allowed.allowed != b->capture.allowed.allowed || a->capture.allowed.code != b->capture.allowed.code ||
        a->capture.allowed.reason != b->capture.allowed.reason)
        fail("capture.allowed differs");
    if (!std::ranges::equal(a->capture.rows, b->capture.rows, {}, &WpdAgentV3Row::kind, &WpdAgentV3Row::kind) ||
        !std::ranges::equal(a->capture.rows, b->capture.rows, {}, &WpdAgentV3Row::text, &WpdAgentV3Row::text))
        fail("the capture rows differ in kind or sentence");
    if (a->capture.result.has_value() != b->capture.result.has_value()) fail("the result is there in one only");
    if (a->capture.result && b->capture.result) {
        const auto& x = *a->capture.result;
        const auto& y = *b->capture.result;
        if (x.kind != y.kind || x.choices != y.choices || x.camera_side != y.camera_side) fail("the result differs");
        if (!std::ranges::equal(x.rows, y.rows, {}, &WpdAgentV3Row::kind, &WpdAgentV3Row::kind) ||
            !std::ranges::equal(x.rows, y.rows, {}, &WpdAgentV3Row::text, &WpdAgentV3Row::text))
            fail("a row of the result differs in kind or sentence");
    }
    if (a->holds.size() != b->holds.size() || a->holds_readable != b->holds_readable) fail("the holds differ");
    if (a->settings.status != b->settings.status) fail("the settings differ");
}

// The hello of the Agent with the calibration has the same sentences of refusal as without it (the calibration adds no code), and a pair
// capture in idle, in the guide and while the flow waits for the drawing is answered, shown and ended as by the session without the calibration,
// with the same one stop and one start of Live; the job of the pair is given the calibration's mark once. The state of the two is the same on a
// new root, with Live and no hold, under a settings write hold, while the capture runs and when it has ended.
void TestPairCaptureWithAndWithoutCalibration() {
    {
        TableRig rig;
        V3Dispatcher on(rig.on, 1, [] { return true; });
        V3Dispatcher off(rig.off, 1, [] { return true; });
        WpdAgentV3Request hello;
        hello.request_id = "first-hello";
        const auto with = ParseWpdAgentV3Response(on.Handle(BuildWpdAgentV3Request(hello)), Expect::ForFirstHello(hello.request_id));
        const auto without = ParseWpdAgentV3Response(off.Handle(BuildWpdAgentV3Request(hello)), Expect::ForFirstHello(hello.request_id));
        Check(with.ok && without.ok && with.response.success && without.response.success, "both hellos are valid");
        const auto& a = std::get<WpdAgentV3HelloPayload>(with.response.payload).press_refusals;
        const auto& b = std::get<WpdAgentV3HelloPayload>(without.response.payload).press_refusals;
        Check(a.size() == capture_stage_text::kPressRefusals.size() && a.size() == b.size(), "the calibration adds no code to the hello");
        for (std::size_t i = 0; i < a.size(); ++i)
            Check(a[i].code == b[i].code && a[i].text == b[i].text, "the sentences of refusal are the same with the calibration");
    }
    for (const auto phase : {RecalibrationPhase::idle, RecalibrationPhase::guide, RecalibrationPhase::awaiting_drawing}) {
        const std::string step = std::string("pair capture, the calibration ") +
            (phase == RecalibrationPhase::idle ? "idle" : phase == RecalibrationPhase::guide ? "in the guide" : "awaiting the drawing");
        TableRig rig(false);
        rig.pinned.phase = phase;
        ComparePairStates(rig.on, rig.off, step + ", a new root");
        ReleaseFirstHold(rig.on, rig.on_live);
        ReleaseFirstHold(rig.off, rig.off_live);
        rig.pinned.kinds.clear();
        ComparePairStates(rig.on, rig.off, step + ", Live and no hold");
        // A settings write hold refuses the pair capture with the same code and sentence.
        rig.settings_blocked = true;
        ComparePairStates(rig.on, rig.off, step + ", a settings write hold");
        const auto held = StateOf(rig.on);
        Check(held && !held->capture.allowed.allowed && held->capture.allowed.code == Code::SettingsWriteHold,
            "a settings write hold refuses the pair capture with settingsWriteHold");
        rig.settings_blocked = false;
        ComparePairStates(rig.on, rig.off, step + ", the settings write hold gone");

        Check(!Direct(rig.on, PressOf(Press::CapturePair)) && !Direct(rig.off, PressOf(Press::CapturePair)), "both take the pair capture");
        Check(rig.on.CapturePurpose() == WpdAgentCapturePurpose::pair && rig.pinned.pair_jobs == 1,
            "the pair capture runs as a pair and its job is given the mark once");
        Check(rig.pinned.pair_job_conditions == std::vector<std::string>{kCondition},
            "the job is given the condition that the live session draws with, which is the one that the composite is made with");
        ComparePairStates(rig.on, rig.off, step + ", the capture runs");
        const auto running = StateOf(rig.on);
        Check(running && running->capture.status != WpdAgentV3CaptureStatus::None && running->capture.status != WpdAgentV3CaptureStatus::Ended &&
            !running->capture.allowed.allowed && running->capture.allowed.code == Code::CaptureRunning,
            "while the pair capture runs, the capture is running and a second one is captureRunning");
        const auto ended = [](V3Session& session) {
            const auto state = StateOf(session);
            return state && state->capture.status == WpdAgentV3CaptureStatus::Ended;
        };
        TickSessionUntil(rig.on, [&] { return ended(rig.on); }, "the pair capture with the calibration ends");
        TickSessionUntil(rig.off, [&] { return ended(rig.off); }, "the pair capture without the calibration ends");
        ComparePairStates(rig.on, rig.off, step + ", the capture ended");
        const auto a = StateOf(rig.on);
        const auto b = StateOf(rig.off);
        Check(a && b && a->capture.result && b->capture.result, "both show the result");
        const auto& x = *a->capture.result;
        const auto& y = *b->capture.result;
        Check(x.kind == y.kind && x.choices == y.choices && x.camera_side == y.camera_side &&
            std::ranges::equal(x.rows, y.rows, {}, &WpdAgentV3Row::text, &WpdAgentV3Row::text), "the result is the same with the calibration");
        Check(rig.on.CapturePurpose() == WpdAgentCapturePurpose::pair, "the result of a pair capture is the pair's");
        Check(rig.on_live.stop_count == 1 && rig.off_live.stop_count == 1 && rig.on_live.start_count == 1 && rig.off_live.start_count == 1,
            "each pair capture stopped Live once and started it once");
    }
}

// ---- the wrapper of the pair capture's job, with a made-up job that hands it a run (ADR-0048, using it in the camera app, 4) ----
// The session with the calibration wraps the pair capture's job (WithComposedOnUncheckedMark) with the mark of the calibration in force when the
// capture was pressed. Given a made-up job whose completion carries a run and a composite, the wrapper adds the row of the development window's
// pair capture (the shared sentence), one record in that run and the window's log line while the mark is on the side of "unchecked"; a checked
// mark adds nothing. The made-up job hands the run itself, so this scene holds the wrapper and when the mark is fixed, not the real capture's
// completion (agent_stage4_live_agreement_tests.cpp looks at that run). The made-up composite is not a v3 result that the state would send, so
// the state is not read here: the result, the record and the log are looked at as the capture's finish leaves them.
void TestPairCompositeCarriesTheMark() {
    for (const auto mark : {RecalibrationMarkState::unchecked, RecalibrationMarkState::unknown, RecalibrationMarkState::line_not_met,
             RecalibrationMarkState::checked}) {
        ShotScript script;
        std::atomic<unsigned> shots{};
        bool blocked = false;
        DeskFakes fakes;
        const Sandbox sandbox;
        const auto root = records::TrustedRecordRoot::ForKnownFolder();
        FakeLive live;
        live.condition = ConditionOf(kCondition, 3);
        auto stage3 = Stage3Boundaries(root, script, shots, blocked);
        std::atomic<bool> finished{false};
        std::optional<WpdAgentV3Result> finished_result;
        std::optional<fs::path> run_path;
        stage3.freeze_capture = [root, &finished, &finished_result, &run_path](FakeStage2&, const records::RunId& id, const std::vector<std::string>&,
            std::string_view, WpdAgentStillClock::time_point, std::uint32_t) -> std::optional<WpdAgentStillCaptureJob> {
            WpdAgentStillCaptureJob job;
            job.run = [root, id](CameraHoldSession&, WpdAgentStillCaptureControl&) {
                auto completion = PairCompletion(id);
                completion.run = records::RecordRun::CreateExclusive(root, id);
                completion.result.kind = WpdAgentV3ResultKind::Composite;
                return completion;
            };
            job.finish = [&finished, &finished_result, &run_path](const WpdAgentStillCaptureCompletion& completion) {
                finished_result = completion.result;
                if (completion.run) run_path = completion.run->Path();
                finished = true;
            };
            return job;
        };
        auto desk = DeskBoundaries(fakes, sandbox.Path() / "settings");
        desk.read_mark = [mark] { return mark; };
        std::vector<std::string> log;
        desk.log = [&log](std::string_view line) { log.emplace_back(line); };
        V3Session session(WithDesk(std::move(stage3), std::move(desk)), live);
        V3Dispatcher dispatcher(session, 1, [] { return true; });
        ReleaseFirstHoldAndStart(dispatcher, live);
        (void)CalibrationOf(dispatcher);   // the condition in force is seen and its mark read
        Check(!Send(dispatcher, PressOf(Press::CapturePair)), "the pair capture is accepted");
        TickUntil(dispatcher, [&] { return finished.load(); }, "the pair capture is finished");

        const auto code = std::string(RecalibrationMarkStateCode(mark));
        const auto sentence = RecalibrationComposedOnUncheckedRow(mark);
        const bool unchecked = RecalibrationMarkIsUnchecked(mark);
        Check(sentence.has_value() == unchecked, "the shared sentence is there for a mark on the side of unchecked only");
        std::size_t mark_rows = 0;
        bool same_words = true;
        for (const auto& row : finished_result->rows) {
            if (row.kind != "calibrationMark") continue;
            ++mark_rows;
            same_words = same_words && sentence && row.text == *sentence;
        }
        Check(mark_rows == (unchecked ? 1U : 0U) && same_words, "the composite carries the row of the mark once, in the shared sentence, only when unchecked");
        Check(run_path.has_value(), "the capture's run was made");
        const auto record = *run_path / "state" / "composed-on-unchecked-calibration.json";
        std::error_code ignored;
        Check(fs::exists(record, ignored) == unchecked, "the record of the mark is in the capture's run only when unchecked");
        if (unchecked) {
            std::ifstream in(record, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            Check(text.find("\"state\":\"ComposedOnUncheckedCalibration\"") != std::string::npos && text.find("\"errorDetail\":\"" + code + "\"") != std::string::npos,
                "the record holds the window's state and the state's code");
        }
        const auto lines = std::count(log.begin(), log.end(), "pair_composed_on_unchecked=1 mark_state=" + code);
        Check(lines == (unchecked ? 1 : 0), "the log has the window's line once, only when unchecked");
        Check(std::none_of(log.begin(), log.end(), [](const std::string& line) { return line == "pair_composed_on_unchecked_record=0"; }),
            "the record was written");
    }
}

// ---- empty boundaries of the desk: the calibration never opens ----
// The boundary is there (the operation and the press are offered), but a desk without its boundaries never opens: the opening is refused as the
// lifetime that is short (compositeNotReady), and every other action is refused as an action of a flow the screen does not know.
void TestEmptyDeskNeverOpens() {
    ShotScript script;
    std::atomic<unsigned> shots{};
    bool blocked = false;
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.condition = ConditionOf(kCondition, 3);
    V3Session session(WithDesk(Stage3Boundaries(root, script, shots, blocked), WpdAgentRecalibrationBoundaries{}), live);
    V3Dispatcher dispatcher(session, 1, [] { return true; });
    ReleaseFirstHoldAndStart(dispatcher, live);
    const auto calibration = CalibrationOf(dispatcher);
    Check(calibration.phase == Phase::Idle && ActionsOf(calibration) == std::vector<Action>{Action::Open} &&
        !calibration.choices.front().enabled && !calibration.choices.front().reason.empty(),
        "the entrance is shown and cannot be pressed");
    Check(Send(dispatcher, RecalibrationOf(Action::Open)) == Code::CompositeNotReady, "the opening is refused");
    const auto serial = CalibrationOf(dispatcher).flow_serial;
    Check(Send(dispatcher, RecalibrationOf(Action::ShootMat, serial)) == Code::SeenSerialChanged, "the shot is refused");
    Check(Send(dispatcher, RecalibrationOf(Action::Abort, serial)) == Code::SeenSerialChanged, "the stop is refused");
    Check(Send(dispatcher, RecalibrationOf(Action::Quit, serial, 1)) == Code::SeenSerialChanged, "the decision is refused");
    Check(Send(dispatcher, RecalibrationOf(Action::Leave, serial)) == Code::SeenSerialChanged, "leaving is refused");
    const auto after = CalibrationOf(dispatcher);
    Check(after.phase == Phase::Idle && after.flow_serial == serial && shots.load() == 0 && live.stop_count == 0,
        "nothing changed, no shot was frozen and Live was not stopped");
}

// ---- the facts: every field that says something is in the way, alone ----

void TestFactsEachObstacle() {
    WpdAgentRecalibrationSessionFacts clear;
    clear.stage3.live_running = true;
    clear.stage3.composite_ready = true;
    clear.stage3.sessions_closed = false;
    clear.stage3.registration_sha256 = kRegistration;
    clear.condition_sha256 = kCondition;
    clear.sequence_in_force = 3;
    auto guide = RecalibrationFlowStart(5, 9);
    guide.phase = RecalibrationPhase::guide;
    const auto refusal_of = [&](const RecalibrationHostFacts& facts) {
        return recalibration_flow_detail::ShotRefusal(guide, RecalibrationShot::mat, guide.flow_serial, facts);
    };
    const auto base = wpd_agent_recalibration_over_detail::FlowFactsOf(clear, true);
    Check(refusal_of(base) == RecalibrationRefusal::none && !base.single_shot_offered && base.condition_available &&
        base.condition_sha256 == kCondition && base.registration_sha256 == kRegistration, "with nothing in the way the mat can be shot");
    struct Scene {
        const char* name;
        std::function<void(WpdAgentRecalibrationSessionFacts&, bool&)> change;
        RecalibrationRefusal expected;
    };
    const std::vector<Scene> scenes{
        {"capture running", [](auto& f, bool&) { f.stage3.capture_running = true; }, RecalibrationRefusal::capture_running},
        {"holds unreadable", [](auto& f, bool&) { f.stage3.hold_record_unreadable = true; }, RecalibrationRefusal::hold_record_unreadable},
        {"camera hold", [](auto& f, bool&) { f.stage3.camera_hold = true; }, RecalibrationRefusal::camera_hold},
        {"live not running", [](auto& f, bool&) { f.stage3.live_running = false; }, RecalibrationRefusal::live_not_running},
        {"no condition", [](auto& f, bool&) { f.condition_sha256.clear(); }, RecalibrationRefusal::no_condition},
        {"composite not ready", [](auto& f, bool&) { f.stage3.composite_ready = false; }, RecalibrationRefusal::composite_not_ready},
        {"settings write hold", [](auto& f, bool&) { f.stage3.settings_write_hold = true; }, RecalibrationRefusal::settings_write_hold},
        {"lifetime short", [](auto&, bool& l) { l = false; }, RecalibrationRefusal::lifetime_short},
    };
    for (const auto& scene : scenes) {
        auto facts = clear;
        bool lifetime = true;
        scene.change(facts, lifetime);
        if (refusal_of(wpd_agent_recalibration_over_detail::FlowFactsOf(facts, lifetime)) != scene.expected) {
            std::cerr << "fact scene: " << scene.name << '\n';
            throw std::runtime_error("a fact that is in the way did not give its refusal");
        }
    }
    // No condition read: not available, and no digest is passed on.
    auto unread = clear;
    unread.condition_sha256.clear();
    const auto facts = wpd_agent_recalibration_over_detail::FlowFactsOf(unread, true);
    Check(!facts.condition_available && facts.condition_sha256.empty(), "no condition read is not available");

    // The stage 3 session fills its facts from what it reads: a hold, the settings write hold, Live, the registration.
    ShotScript script;
    std::atomic<unsigned> shots{};
    bool blocked = false;
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    V3Session session(Stage3Boundaries(root, script, shots, blocked), live);
    auto read = session.CalibrationFacts();
    Check(read.camera_hold && !read.hold_record_unreadable && !read.live_running && read.sessions_closed && !read.capture_running &&
        read.registration_sha256 == kRegistration, "a new root has a hold, Live is not running and the sessions are closed");
    V3Dispatcher dispatcher(session, 1, [] { return true; });
    ReleaseFirstHoldAndStart(dispatcher, live);
    blocked = true;
    read = session.CalibrationFacts();
    Check(!read.camera_hold && read.live_running && read.composite_ready && read.settings_write_hold && !read.sessions_closed,
        "Live, no hold and the settings write hold are read");
}

// ---- the flow through the session with the desk of the product: presses, choices, Live, the capture result ----

// What the desk of the product answered when the session asked it about a press of another kind (its OtherPress, through the boundary that
// MakeWpdAgentRecalibrationOver makes): the answer is passed on unchanged, and kept here so that the calibration's sentence can be read.
struct OtherPressAnswer {
    WpdAgentRecalibrationPressKind kind;
    std::optional<WpdAgentRecalibrationRefusal> refusal;
};

// `holding_presses`: the settings screen and the recording destination preparation are offered as well (made-up boundaries that count what
// reaches them), so that the two presses that hold the cameras can be pressed.
struct FlowRig {
    ShotScript script;
    std::atomic<unsigned> shots{};
    bool blocked{false};
    DeskFakes fakes;
    SettingsFake settings;
    PreparationGate gate;
    std::vector<OtherPressAnswer> other_answers;
    // The lines of the capture's log, as the session writes them (the made-up captures write none).
    std::mutex log_mutex;
    std::vector<std::string> log;
    Sandbox sandbox;
    records::TrustedRecordRoot root{records::TrustedRecordRoot::ForKnownFolder()};
    FakeLive live;
    V3Session session;
    V3Dispatcher dispatcher;

    // `hold_live`: the host holds Live View stopped for a result that offers a retake (#449). `one_camera`: the capture of one camera is
    // offered as well (a made-up capture that saves the photograph of CAM-A).
    explicit FlowRig(bool holding_presses = false, bool hold_live = false, bool one_camera = false)
        : session(Boundaries(holding_presses, hold_live, one_camera), live),
          dispatcher(session, 1, [] { return true; }) {
        live.condition = ConditionOf(kCondition, 3);
        ReleaseFirstHoldAndStart(dispatcher, live);
    }
    // A preparation still held by its gate would keep the session's worker (and so this rig) from ever ending.
    ~FlowRig() { gate.Open(); }
    FlowRig(const FlowRig&) = delete;
    FlowRig& operator=(const FlowRig&) = delete;

    WpdAgentStage3Boundaries<FakeStage2> Boundaries(bool holding_presses, bool hold_live, bool one_camera) {
        auto boundaries = WithDesk(Stage3Boundaries(root, script, shots, blocked), DeskBoundaries(fakes, sandbox.Path() / "settings"));
        boundaries.hold_live_for_result = hold_live;
        boundaries.capture_log = [this](std::string_view line) {
            const std::lock_guard lock(log_mutex);
            log.emplace_back(line);
        };
        if (one_camera) {
            boundaries.freeze_one_camera = [](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
                WpdAgentStillClock::time_point, std::uint32_t, int) -> std::optional<WpdAgentStillCaptureJob> {
                WpdAgentStillCaptureJob job;
                job.run = [id](CameraHoldSession&, WpdAgentStillCaptureControl&) { return OneCameraCompletion(id); };
                job.finish = [](const WpdAgentStillCaptureCompletion&) {};
                return job;
            };
        }
        auto asked = boundaries.recalibration.other_press;
        boundaries.recalibration.other_press = [this, asked](WpdAgentRecalibrationPressKind kind) {
            auto refusal = asked(kind);
            other_answers.push_back({kind, refusal});
            return refusal;
        };
        if (holding_presses) {
            boundaries.settings_write = settings.Boundary();
            boundaries.prepare_recording_destination = [this](std::string_view, std::stop_token stop, WpdAgentStillClock::time_point) {
                return gate.Run(stop);
            };
        }
        return boundaries;
    }
    WpdAgentV3StatePayload Now() { return State(dispatcher); }
    WpdAgentV3Calibration Calibration() { return CalibrationOf(dispatcher); }
    std::optional<Code> Do(WpdAgentV3Request request) { return Send(dispatcher, std::move(request)); }
    void Until(Phase phase, const char* message) {
        TickUntil(dispatcher, [&] { return Calibration().phase == phase; }, message);
    }
    void Ends(WpdAgentCalibrationShotEnd end) {
        std::lock_guard lock(script.mutex);
        script.ends = {end};
    }
    // The lines of the capture's log about the start of Live View (#449), in order.
    std::vector<std::string> LiveRestartLog() {
        const std::lock_guard lock(log_mutex);
        std::vector<std::string> lines;
        for (const auto& line : log) {
            if (line.find("live_restart=") != std::string::npos) lines.push_back(line);
        }
        return lines;
    }
};

// The presses of v3 that the calibration refuses with `code` (each by its own rule otherwise).
void ExpectRefusals(FlowRig& rig, Code code, const char* message) {
    for (const auto press : {Press::StepPosition, Press::CapturePair, Press::ReturnToAutomatic, Press::ReleaseCameraHold,
             Press::ApproveCaptureSettings}) {
        if (rig.Do(PressOf(press)) != code) throw std::runtime_error(std::string(message) + ": " + std::string(WpdAgentV3PressName(press)));
    }
}

void TestFlowThroughTheSession() {
    using Status = WpdAgentV3CaptureStatus;
    FlowRig rig;
    auto calibration = rig.Calibration();
    Check(calibration.phase == Phase::Idle && ActionsOf(calibration) == std::vector<Action>{Action::Open} &&
        calibration.choices.front().enabled && !calibration.busy && !calibration.entry_rows.empty(), "idle offers the opening");
    Check(rig.fakes.mark_reads.load() == 2, "the mark is read when the desk is made and when the condition is first seen");

    // Open: the guide. The presses of the rest of the program follow their own rules (R0 §3.3); a pair capture is allowed as before.
    Check(!rig.Do(RecalibrationOf(Action::Open)), "the opening is accepted");
    calibration = rig.Calibration();
    auto state = rig.Now();
    Check(calibration.phase == Phase::Guide && ActionsOf(calibration) == std::vector<Action>({Action::ShootMat, Action::Leave}),
        "the guide offers the mat's shot and leaving");
    Check(state.capture.allowed.allowed && state.capture.status == Status::None, "in the guide a pair capture is allowed by its own rules");
    for (const auto press : {Press::StepPosition, Press::ReturnToAutomatic, Press::ReleaseCameraHold, Press::ApproveCaptureSettings})
        Check(rig.Do(PressOf(press)) != Code::CaptureRunning, "a press of v3 in the guide is not refused by the calibration");
    Check(rig.Do(RecalibrationOf(Action::Open)) == Code::SeenSerialChanged, "a second opening: the screen does not know the flow that is open");
    const auto guide_serial = calibration.flow_serial;
    Check(rig.Do(RecalibrationOf(Action::ShootMat, guide_serial + 1)) == Code::SeenSerialChanged, "a stale serial is refused");
    Check(rig.Do(RecalibrationOf(Action::ShootDrawing, guide_serial)) == Code::SeenSerialChanged, "the drawing is not offered in the guide");
    for (int i = 0; i < 5; ++i) (void)rig.Calibration();
    Check(rig.fakes.mark_reads.load() == 2, "the mark is not read for each answer");

    // The mat's shot: the same capture path (Live stopped once), no choice while it runs, then Live started once; not a capture result.
    Check(!rig.Do(RecalibrationOf(Action::ShootMat, guide_serial)), "the mat's shot is accepted");
    calibration = rig.Calibration();
    state = rig.Now();
    Check(calibration.phase == Phase::CapturingMat && calibration.busy && calibration.choices.empty() &&
        rig.session.CapturePurpose() == WpdAgentCapturePurpose::calibration_mat && state.capture.status != Status::None &&
        rig.live.stop_count == 1, "the mat's shot runs as a pair capture with its purpose");
    ExpectRefusals(rig, Code::CaptureRunning, "a press of v3 during a shot is refused with captureRunning");
    Check(rig.Do(RecalibrationOf(Action::Leave, calibration.flow_serial)) == Code::CaptureRunning, "leaving waits for the shot");
    rig.Until(Phase::AwaitingDrawing, "the mat's shot ends");
    calibration = rig.Calibration();
    state = rig.Now();
    Check(ActionsOf(calibration) == std::vector<Action>({Action::ShootDrawing, Action::Leave}) && state.capture.status == Status::None &&
        !state.capture.result && !rig.session.CapturePurpose() && rig.live.start_count == 1,
        "after the mat's shot the drawing is offered, Live was started once and the shot is not a capture result");

    // While the flow waits for the drawing, Live is stopped and started by its own rules; the flow stays and its shot needs Live.
    Check(!rig.Do(PressOf(Press::StopLive)), "Live can be stopped while the flow waits for the drawing");
    TickUntil(rig.dispatcher, [&] { return rig.live.camera == WpdAgentCameraState::Stopped; }, "Live stops");
    calibration = rig.Calibration();
    Check(calibration.phase == Phase::AwaitingDrawing, "the flow stays at its step when Live is stopped");
    Check(rig.Do(RecalibrationOf(Action::ShootDrawing, calibration.flow_serial)) == Code::LiveNotRunning,
        "the drawing's shot is refused while Live is stopped");
    Check(!rig.Do(PressOf(Press::StartLive)) && rig.live.start_count == 2, "Live is started again by hand, by its own rule");

    // The drawing's shot: computing, then the result (the job cannot run here, so it is unusable); Live is not started.
    const auto lives_before_drawing = rig.live.start_count;
    Check(!rig.Do(RecalibrationOf(Action::ShootDrawing, rig.Calibration().flow_serial)), "the drawing's shot is accepted");
    rig.Until(Phase::Result, "the drawing's shot ends in a result");
    calibration = rig.Calibration();
    state = rig.Now();
    Check(rig.fakes.job_sinks.load() == 1 && rig.live.start_count == lives_before_drawing && calibration.outcome &&
        calibration.outcome->verdict == WpdAgentV3Verdict::Unusable &&
        ActionsOf(calibration) == std::vector<Action>({Action::Retake, Action::Quit}) && ChoiceOf(calibration, Action::Quit).safe,
        "an unusable result offers retake and quit, Live stays stopped");
    Check(state.capture.status == Status::None && !state.capture.result, "the drawing's shot that was taken is not a capture result");
    // On the result every press but StopLive is refused with captureRunning and the calibration's sentence (R0 §3.3).
    const auto calibrating = CalibratingSentence();
    Check(!state.capture.allowed.allowed && state.capture.allowed.code == Code::CaptureRunning && state.capture.allowed.reason == calibrating,
        "capture.allowed says the calibration's sentence on the result");
    for (const auto& row : state.presses) {
        if (row.press == Press::StopLive) Check(!row.allowed, "StopLive keeps stage 2's row: Live is stopped");
        else Check(!row.allowed && row.reason == calibrating, "every other row says the calibration's sentence on the result");
    }
    Check(rig.Do(PressOf(Press::StartLive)) == Code::CaptureRunning, "Live cannot be started while the result is shown");
    ExpectRefusals(rig, Code::CaptureRunning, "a press of v3 on the result is refused with captureRunning");
    Check(rig.Do(PressOf(Press::StopLive)) == Code::LiveNotRunning, "StopLive keeps its own rule on the result");
    const auto serial = calibration.flow_serial;
    const auto outcome = calibration.outcome->outcome_id;
    Check(rig.Do(RecalibrationOf(Action::Use, serial, outcome)) == Code::SeenSerialChanged, "use is not offered");
    Check(rig.Do(RecalibrationOf(Action::Quit, serial, outcome == 1 ? 2 : outcome - 1)) == Code::SeenSerialChanged, "a stale outcome is refused");

    // Retake: back to the guide, Live started once, nothing composed.
    Check(!rig.Do(RecalibrationOf(Action::Retake, serial, outcome)), "retake is accepted");
    calibration = rig.Calibration();
    state = rig.Now();
    Check(calibration.phase == Phase::Guide && rig.live.start_count == lives_before_drawing + 1 && state.capture.status == Status::None,
        "retake goes back to the guide and starts Live once");

    // Again to a result, then quit: the drawing's pair is composed with the frozen view and shown as the capture's result (purpose
    // calibration_decided) with the row `calibration` that says how the flow ended; Live started once after.
    Check(!rig.Do(RecalibrationOf(Action::ShootMat, calibration.flow_serial)), "the mat's shot again");
    rig.Until(Phase::AwaitingDrawing, "the second mat's shot ends");
    Check(!rig.Do(RecalibrationOf(Action::ShootDrawing, rig.Calibration().flow_serial)), "the drawing's shot again");
    rig.Until(Phase::Result, "the second result");
    calibration = rig.Calibration();
    const auto lives = rig.live.start_count;
    Check(!rig.Do(RecalibrationOf(Action::Quit, calibration.flow_serial, calibration.outcome->outcome_id)), "quit is accepted");
    rig.Until(Phase::Idle, "the decided pair is composed");
    calibration = rig.Calibration();
    state = rig.Now();
    Check(state.capture.status == Status::Ended && state.capture.result && !state.capture.result->choices.empty() &&
        rig.session.CapturePurpose() == WpdAgentCapturePurpose::calibration_decided && rig.live.start_count == lives + 1,
        "the decided composite is shown and Live was started once");
    const auto notice = std::string(RecalibrationRowKindCode(RecalibrationRowKind::notice));
    Check(!calibration.rows.empty() && calibration.rows.front().kind == notice && calibration.rows.front().text == RecalibrationQuitText(),
        "the flow says how it ended");
    CheckCalibrationRow(*state.capture.result, calibration.rows.front().text, "the decided composite");
    Check(rig.fakes.confirm_sinks.load() == 0, "quitting writes nothing");

    // A shot that fails: the result before it is cleared when it is accepted, it is never a capture result itself, the flow goes to idle with
    // the warning rows at its head, and Live is not started.
    Check(!rig.Do(RecalibrationOf(Action::Open)), "open again");
    rig.Ends(WpdAgentCalibrationShotEnd::failed);
    const auto before_fail = rig.live.start_count;
    Check(!rig.Do(RecalibrationOf(Action::ShootMat, rig.Calibration().flow_serial)), "a shot that will fail");
    state = rig.Now();
    Check(!state.capture.result && state.capture.status != Status::Ended, "the calibration shot that is accepted clears the result before it");
    rig.Until(Phase::Idle, "the failed shot ends the flow");
    calibration = rig.Calibration();
    state = rig.Now();
    Check(state.capture.status == Status::None && !state.capture.result && !rig.session.CapturePurpose() && rig.live.start_count == before_fail,
        "a failed shot is not a capture result and does not start Live");
    const auto warning = std::string(RecalibrationRowKindCode(RecalibrationRowKind::warning));
    Check(calibration.rows.size() >= 2 && calibration.rows[0].kind == warning && calibration.rows[0].text == RecalibrationShotFailedText() &&
        calibration.rows[1].kind == warning && calibration.rows[1].text == PairResultRowText(),
        "the failed shot's rows are warning rows at the head of the calibration's rows: the calibration's sentence, then the reason");

    // The drawing's shot that only the deadline stopped: composed with the condition in force, shown as the capture's result (purpose
    // calibration_drawing) with the row that it is not calibrated, not given to the job, and Live is not started (the person starts it).
    Check(!rig.Do(PressOf(Press::StartLive)), "Live is started by hand after the failed shot");
    Check(!rig.Do(RecalibrationOf(Action::Open)), "open for a stopped drawing");
    Check(!rig.Do(RecalibrationOf(Action::ShootMat, rig.Calibration().flow_serial)), "the mat");
    rig.Until(Phase::AwaitingDrawing, "the mat ends");
    rig.Ends(WpdAgentCalibrationShotEnd::stopped_after_originals);
    const auto before_stopped = rig.live.start_count;
    const auto sinks_before = rig.fakes.job_sinks.load();
    Check(!rig.Do(RecalibrationOf(Action::ShootDrawing, rig.Calibration().flow_serial)), "the drawing that the deadline stops");
    rig.Until(Phase::Idle, "the stopped drawing is composed");
    state = rig.Now();
    Check(state.capture.status == Status::Ended && state.capture.result &&
        rig.session.CapturePurpose() == WpdAgentCapturePurpose::calibration_drawing && rig.live.start_count == before_stopped &&
        rig.fakes.job_sinks.load() == sinks_before, "a stopped drawing is composed and shown, not calibrated, and Live is not started");
    CheckCalibrationRow(*state.capture.result, RecalibrationNotCalibratedText(false), "the composite of a drawing that only the deadline stopped");

    // The condition changed after the mat's pair: the drawing's shot is refused and the flow goes back to the guide.
    TickUntil(rig.dispatcher, [&] { return rig.live.camera == WpdAgentCameraState::Stopped; }, "Live is closed after the stopped drawing");
    Check(!rig.Do(PressOf(Press::StartLive)), "Live is started by hand after the stopped drawing");
    Check(!rig.Do(RecalibrationOf(Action::Open)), "open for a changed condition");
    Check(!rig.Do(RecalibrationOf(Action::ShootMat, rig.Calibration().flow_serial)), "the mat under the first condition");
    rig.Until(Phase::AwaitingDrawing, "the mat ends");
    rig.live.condition = ConditionOf(kOtherCondition, 4);
    Check(rig.Do(RecalibrationOf(Action::ShootDrawing, rig.Calibration().flow_serial)) == Code::SeenSerialChanged,
        "the drawing is refused under another condition");
    calibration = rig.Calibration();
    Check(calibration.phase == Phase::Guide, "the flow goes back to the guide");

    // Leave from the guide: idle, Live as it is.
    const auto before_leave = rig.live.start_count;
    Check(!rig.Do(RecalibrationOf(Action::Leave, calibration.flow_serial)), "leaving is accepted");
    calibration = rig.Calibration();
    Check(calibration.phase == Phase::Idle && rig.live.start_count == before_leave && !calibration.rows.empty(),
        "leaving goes to idle and does not touch Live");
}

// The decided composite of a calibration is a result on the screen: with the part on, the start of Live View that follows it is kept for the
// person who puts that result away (#449). A result that is not a composite (a failed shot, the retake of an unusable result) starts Live as
// before. Opening the calibration from the result uses the kept start (the guide needs Live), once; the press that follows sends nothing.
void TestCalibrationResultKeepsLive() {
    FlowRig rig(false, true);
    const auto to_result = [&] {
        Check(!rig.Do(RecalibrationOf(Action::Open)), "the calibration opens");
        Check(!rig.Do(RecalibrationOf(Action::ShootMat, rig.Calibration().flow_serial)), "the mat's shot is accepted");
        rig.Until(Phase::AwaitingDrawing, "the mat's shot ends");
        Check(!rig.Do(RecalibrationOf(Action::ShootDrawing, rig.Calibration().flow_serial)), "the drawing's shot is accepted");
        rig.Until(Phase::Result, "the drawing's shot ends in a result");
    };
    const auto dismiss = [&](const std::string& run) {
        auto request = PressOf(Press::DismissResult);
        request.dismiss_run_id = run;
        return rig.Do(std::move(request));
    };
    const auto liveHeldRows = [](const WpdAgentV3StatePayload& state) {
        return state.capture.result ? std::ranges::count_if(state.capture.result->rows, [](const WpdAgentV3Row& row) {
            return row.kind == capture_stage_text::kLiveHeldRowKind; }) : 0;
    };

    // A retake of an unusable result: no composite, so Live View starts at once, as before.
    to_result();
    const auto before_retake = rig.live.start_count;
    auto calibration = rig.Calibration();
    Check(!rig.Do(RecalibrationOf(Action::Retake, calibration.flow_serial, calibration.outcome->outcome_id)), "retake is accepted");
    Check(rig.live.start_count == before_retake + 1 && liveHeldRows(rig.Now()) == 0, "a retake starts Live View at once and keeps nothing");

    // The decided composite: no start is sent, the result says that the camera is stopped.
    Check(!rig.Do(RecalibrationOf(Action::ShootMat, rig.Calibration().flow_serial)), "the mat's shot again");
    rig.Until(Phase::AwaitingDrawing, "the second mat's shot ends");
    Check(!rig.Do(RecalibrationOf(Action::ShootDrawing, rig.Calibration().flow_serial)), "the drawing's shot again");
    rig.Until(Phase::Result, "the second result");
    calibration = rig.Calibration();
    const auto lives = rig.live.start_count;
    Check(!rig.Do(RecalibrationOf(Action::Quit, calibration.flow_serial, calibration.outcome->outcome_id)), "quit is accepted");
    rig.Until(Phase::Idle, "the decided pair is composed");
    auto state = rig.Now();
    Check(state.capture.status == WpdAgentV3CaptureStatus::Ended && state.capture.result &&
        std::ranges::find(state.capture.result->choices, WpdAgentV3Choice::Retake) != state.capture.result->choices.end(),
        "the decided composite is shown and offers a retake");
    Check(rig.live.start_count == lives && liveHeldRows(state) == 1 && state.capture.result->rows.back().text == capture_stage_text::kLiveHeldRowText,
        "no start is sent for the decided composite and its last row says that the camera is stopped");
    const auto run = state.capture.result->run_id;

    // The press of another run sends nothing; the press of this run sends one start; a second sends nothing.
    Check(!dismiss("run-1-1") && rig.live.start_count == lives && liveHeldRows(rig.Now()) == 1, "the press of another run sends nothing");
    Check(!dismiss(run) && rig.live.start_count == lives + 1 && liveHeldRows(rig.Now()) == 0, "the press of this run sends one start");
    Check(!dismiss(run) && rig.live.start_count == lives + 1, "a second press sends nothing");

    // Again to the decided composite (Live View runs again after the press), then the calibration is opened from it: the kept start is used
    // for the guide, once.
    to_result();
    calibration = rig.Calibration();
    Check(!rig.Do(RecalibrationOf(Action::Quit, calibration.flow_serial, calibration.outcome->outcome_id)), "quit is accepted again");
    rig.Until(Phase::Idle, "the second decided pair is composed");
    state = rig.Now();
    const auto second_run = state.capture.result->run_id;
    const auto before_open = rig.live.start_count;
    Check(liveHeldRows(state) == 1 && rig.live.camera == WpdAgentCameraState::Stopped, "the second decided composite keeps Live View stopped");
    Check(!rig.Do(RecalibrationOf(Action::Open)), "the calibration is opened from the result");
    Check(rig.Calibration().phase == Phase::Guide && rig.live.start_count == before_open + 1, "the open used the kept start, once");
    Check(!dismiss(second_run) && rig.live.start_count == before_open + 1, "the press after the open sends nothing more");
}

// ---- the kept start of Live View against what is in its way (#449): the session is called directly ----
// The scenes below put a thing in the way of a start of Live View (the settings screen, a preparation, a hold) and ask the session itself,
// as the T5 table does: what is fixed is the session's answer and what it sends, not the reading of a state on the pipe.

std::size_t LiveHeldRowsOf(const WpdAgentV3StatePayload& state) {
    if (!state.capture.result) return 0U;
    return static_cast<std::size_t>(std::ranges::count_if(state.capture.result->rows, [](const WpdAgentV3Row& row) {
        return row.kind == capture_stage_text::kLiveHeldRowKind;
    }));
}

std::optional<Code> DismissDirect(FlowRig& rig, const std::string& run) {
    auto request = PressOf(Press::DismissResult);
    request.dismiss_run_id = run;
    return Direct(rig.session, std::move(request));
}

bool CaptureEndedAndLiveClosed(FlowRig& rig) {
    const auto state = StateOf(rig.session);
    return state && state->capture.status == WpdAgentV3CaptureStatus::Ended && rig.live.camera == WpdAgentCameraState::Stopped;
}

// A pair capture on a rig with the part on, ticked until its result is shown: Live View is stopped, nothing was sent to start it, and the one
// start is kept for that result. Gives the run of the result.
std::string PairResultThatKeepsTheStart(FlowRig& rig) {
    const auto starts = rig.live.start_count;
    Check(!Direct(rig.session, PressOf(Press::CapturePair)), "the pair capture is taken");
    TickSessionUntil(rig.session, [&] { return CaptureEndedAndLiveClosed(rig); }, "the pair capture ends with Live View closed");
    const auto state = StateOf(rig.session);
    Check(state && state->capture.result && LiveHeldRowsOf(*state) == 1U && rig.live.start_count == starts,
        "the result of the pair capture keeps the start of Live View and sends none");
    Check(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held"}, "the log says that the start is kept");
    return state->capture.result->run_id;
}

// A hold of CAM-B that comes up in the record root of the rig (the file that a capture leaves for a camera to be powered off and on).
void PutACameraHoldUp(FlowRig& rig) {
    namespace hold = camera_hold_detail;
    records::CreateHoldExclusive(records::HoldsLocation::From(rig.root), records::HoldFileKind::power_cycle, hold::Name("CAM-B"),
        hold::HoldBytes("CAM-B", CameraHoldKind::power_cycle, 31));
}

// The record of the holds cannot be read: its folder is put aside in the temporary root and a file takes its name (the way
// agent_recalibration_mark_tests.cpp and preview_capture_hold_tests.cpp make it unreadable).
void MakeTheHoldRecordUnreadable(FlowRig& rig) {
    std::error_code ignored;
    Check(fs::is_directory(rig.root.Path() / "holds", ignored), "the folder of the holds is there");
    fs::rename(rig.root.Path() / "holds", rig.root.Path() / "holds-test-aside");
    std::ofstream regular_file(rig.root.Path() / "holds");
    regular_file.put('x');
}

void BeginAPreparation(FlowRig& rig) {
    Check(!Direct(rig.session, PressOf(Press::PrepareRecordingDestination)), "the recording destination preparation is taken");
}

void SettingsCloseIsNotConfirmed(FlowRig& rig) {
    rig.settings.close_failed = true;
    rig.session.Tick();   // the session reads it in its tick (AdvanceSettingsWrite)
}

// The start of Live View that is kept for a result is sent only when nothing is in its way at the press that puts the result away
// (LiveOwedBlocker). Each thing in the way, set alone: the press is taken, no start is sent, the log names the thing with its fixed word,
// and the start is not kept for later (the press that follows finds nothing kept), also after the thing is gone.
void TestKeptStartIsNotSentWhileSomethingIsInItsWay() {
    struct Scene {
        const char* name;
        std::function<void(FlowRig&)> put;
        std::function<void(FlowRig&)> take;   // takes the thing away again; empty where it stays for good
        bool state_read_after;                // the state is read once the thing is gone
        const char* word;
    };
    const std::vector<Scene> scenes{
        {"the settings screen reads or writes", [](FlowRig& rig) { rig.settings.busy = true; },
            [](FlowRig& rig) { rig.settings.busy = false; }, true, "settings_busy"},
        {"the settings panel is open", [](FlowRig& rig) { rig.settings.panel = true; },
            [](FlowRig& rig) { rig.settings.panel = false; }, true, "settings_panel"},
        {"a camera of the settings screen was not confirmed closed", SettingsCloseIsNotConfirmed, {}, false, "close_unconfirmed"},
        {"a recording destination preparation holds the cameras", BeginAPreparation, [](FlowRig& rig) {
            rig.gate.Open();
            TickSessionUntil(rig.session, [&] {
                return rig.session.RecordingDestinationPreparation().status == WpdAgentV3RecordingDestinationPreparationStatus::Finished;
            }, "the preparation ends");
        }, false, "preparation"},
    };
    for (const auto& scene : scenes) {
        const auto must = [&](bool ok, const char* what) {
            if (!ok) throw std::runtime_error(std::string("the kept start, ") + scene.name + ": " + what);
        };
        FlowRig rig(true, true);
        const auto run = PairResultThatKeepsTheStart(rig);
        const auto starts = rig.live.start_count;
        scene.put(rig);
        must(!DismissDirect(rig, run), "the press that puts the result away is not taken");
        must(rig.live.start_count == starts && rig.live.camera == WpdAgentCameraState::Stopped, "a start was sent");
        must(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held",
            std::string("capture_pair live_restart=dropped reason=") + scene.word}, "the log does not name what was in the way");
        if (scene.take) scene.take(rig);
        if (scene.state_read_after) {
            const auto state = StateOf(rig.session);
            must(state && state->capture.result && LiveHeldRowsOf(*state) == 0U, "the result still says that the start is kept");
        }
        must(!DismissDirect(rig, run) && rig.live.start_count == starts, "the start was kept for later");
        const auto lines = rig.LiveRestartLog();
        must(lines.size() == 3U && lines.back() == "capture_pair live_restart=none reason=nothing_kept",
            "the press that follows does not find that nothing is kept");
    }
    {
        // The calibration is open (the guide) when the pair capture is taken, as the guide allows: the start is kept for that result, and
        // the flow that is open is in its way when the result is put away (only the open itself may use a kept start).
        FlowRig rig(true, true);
        Check(!Direct(rig.session, RecalibrationOf(Action::Open)), "the calibration opens while Live View runs");
        const auto run = PairResultThatKeepsTheStart(rig);
        const auto starts = rig.live.start_count;
        Check(!DismissDirect(rig, run) && rig.live.start_count == starts && rig.live.camera == WpdAgentCameraState::Stopped,
            "with the calibration open the press that puts the result away sends no start");
        Check(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held",
            "capture_pair live_restart=dropped reason=calibration_open"}, "the log says that the open calibration was in the way");
        Check(!DismissDirect(rig, run) && rig.live.start_count == starts &&
            rig.LiveRestartLog().back() == "capture_pair live_restart=none reason=nothing_kept", "and the start is not kept for later");
    }
}

// The other rows of the table of #449 (docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md), with the part on. A complete capture of one camera keeps
// one start as a complete pair capture does, and the press that puts its result away sends it once. The mat's shot of the calibration,
// which shows no result, starts Live View at once and keeps nothing.
void TestKeptStartForOneCameraAndNoneForTheMatShot() {
    {
        FlowRig rig(false, true, true);
        Check(!Direct(rig.session, PressOf(Press::CaptureOne)), "the capture of one camera is taken");
        TickSessionUntil(rig.session, [&] { return CaptureEndedAndLiveClosed(rig); }, "the capture of one camera ends with Live View closed");
        auto state = StateOf(rig.session);
        Check(state && state->capture.result && state->capture.result->one_camera.has_value() &&
            rig.session.CapturePurpose() == WpdAgentCapturePurpose::one_camera, "the result of the capture of one camera is shown");
        Check(LiveHeldRowsOf(*state) == 1U && state->capture.result->rows.back().text == capture_stage_text::kLiveHeldRowText &&
            rig.live.start_count == 0, "the result of one camera keeps the start: no start is sent and its last row says so");
        const auto run = state->capture.result->run_id;
        Check(!DismissDirect(rig, run) && rig.live.start_count == 1 && rig.live.camera == WpdAgentCameraState::Live,
            "the press that puts the result of one camera away sends one start");
        state = StateOf(rig.session);
        Check(state && LiveHeldRowsOf(*state) == 0U, "the row goes when the start is sent");
        Check(!DismissDirect(rig, run) && rig.live.start_count == 1, "a second press sends nothing");
        Check(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held", "capture_pair live_restart=dismissed",
            "capture_pair live_restart=none reason=nothing_kept"}, "the log names how the start of the result of one camera was kept and used");
    }
    {
        FlowRig rig(false, true);
        Check(!rig.Do(RecalibrationOf(Action::Open)), "the calibration opens");
        Check(!rig.Do(RecalibrationOf(Action::ShootMat, rig.Calibration().flow_serial)), "the mat's shot is accepted");
        rig.Until(Phase::AwaitingDrawing, "the mat's shot ends");
        const auto state = rig.Now();
        Check(rig.live.stop_count == 1 && rig.live.start_count == 1 && rig.live.camera == WpdAgentCameraState::Live,
            "the mat's shot stopped Live View once and started it once, at once");
        Check(!state.capture.result && rig.LiveRestartLog().empty(), "the mat's shot shows no result and keeps no start");
    }
}

// The result of a capture of the camera that was found, in a session that runs on one camera (#460): the cameras are stopped for the capture,
// so the session no longer says that a camera is missing when the capture ends, and the one start of Live View is kept for the result as for
// any other. Gives the run of the result.
std::string ResultOfACaptureOnOneCamera(FlowRig& rig) {
    rig.live.absent = {"CAM-B"};
    Check(!Direct(rig.session, PressOf(Press::CaptureOne)), "the capture of the camera that was found is taken");
    TickSessionUntil(rig.session, [&] { return CaptureEndedAndLiveClosed(rig); }, "the capture of one camera ends with Live View closed");
    const auto state = StateOf(rig.session);
    Check(state && state->capture.result && state->capture.result->one_camera.has_value() && LiveHeldRowsOf(*state) == 1U,
        "the result of the capture on one camera keeps the start of Live View");
    Check(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held"}, "the log says that the start is kept, as for any result");
    return state->capture.result->run_id;
}

// A pair capture of two cameras after a start that was kept for a capture on one camera has gone: it keeps its own start, and the calibration
// opens from it and uses that start, once. The kept start of one camera must not leave its mark behind.
void ExpectTheCalibrationOpensFromTheNextPairResult(FlowRig& rig, const char* where) {
    const std::string label = std::string(where) + ": ";
    rig.live.absent.clear();
    Check(rig.live.camera == WpdAgentCameraState::Live, (label + "Live View runs again").c_str());
    Check(!Direct(rig.session, PressOf(Press::CapturePair)), (label + "the pair capture is taken").c_str());
    TickSessionUntil(rig.session, [&] { return CaptureEndedAndLiveClosed(rig); }, "the pair capture ends with Live View closed");
    const auto starts = rig.live.start_count;
    Check(!Direct(rig.session, RecalibrationOf(Action::Open)), (label + "the calibration opens from the result of the pair").c_str());
    Check(rig.live.start_count == starts + 1 && rig.live.camera == WpdAgentCameraState::Live && rig.Calibration().phase == Phase::Guide,
        (label + "the open used the kept start, once, and the guide is open").c_str());
}

// The calibration is not opened from the result of a capture on one camera (#460, #449). The kept start can be sent, but Live View may come
// back on one camera only, so the open is not offered as if Live View of both ran: the facts of the flow are the real ones (RecalibrationFacts),
// the open is refused with liveNotRunning, and no start is sent by it. The start stays kept for the press that puts the result away, which
// sends it once as for any result. With both cameras found the open uses the kept start as before.
void TestCalibrationIsNotOpenedFromTheResultOfACaptureOnOneCamera() {
    {
        FlowRig rig(false, true, true);
        const auto run = ResultOfACaptureOnOneCamera(rig);
        const auto starts = rig.live.start_count;
        const auto calibration = rig.Calibration();
        Check(calibration.phase == Phase::Idle && ActionsOf(calibration) == std::vector<Action>{Action::Open} &&
            !calibration.choices.front().enabled && !calibration.choices.front().reason.empty(),
            "the calibration says why it cannot be opened from the result of a capture on one camera");
        Check(Direct(rig.session, RecalibrationOf(Action::Open)) == Code::LiveNotRunning,
            "the open from the result of a capture on one camera is refused with liveNotRunning");
        Check(rig.live.start_count == starts && rig.live.camera == WpdAgentCameraState::Stopped && rig.Calibration().phase == Phase::Idle,
            "the refused open sent no start and opened nothing");
        Check(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held"},
            "the refused open neither used nor dropped the kept start");
        const auto state = StateOf(rig.session);
        Check(state && LiveHeldRowsOf(*state) == 1U, "the result still says that the start is kept");
        // The retake brings Live View back, once, as for any result; with the start gone the calibration is offered as it is.
        Check(!DismissDirect(rig, run) && rig.live.start_count == starts + 1 && rig.live.camera == WpdAgentCameraState::Live,
            "the press that puts the result away sends the kept start once");
        Check(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held", "capture_pair live_restart=dismissed"},
            "the log names how the start was used");
        ExpectTheCalibrationOpensFromTheNextPairResult(rig, "after the retake");
    }
    {
        // A person starts Live View while the start is kept: the start is dropped and the mark goes with it.
        FlowRig rig(false, true, true);
        (void)ResultOfACaptureOnOneCamera(rig);
        const auto starts = rig.live.start_count;
        Check(!Direct(rig.session, PressOf(Press::StartLive)) && rig.live.start_count == starts + 1,
            "a person starts Live View while the start is kept");
        ExpectTheCalibrationOpensFromTheNextPairResult(rig, "after a person started Live View");
    }
    {
        // Both cameras found: the result of a capture of one camera offers the calibration as before, and the open uses the kept start.
        FlowRig rig(false, true, true);
        Check(!Direct(rig.session, PressOf(Press::CaptureOne)), "the capture of one camera is taken with both cameras found");
        TickSessionUntil(rig.session, [&] { return CaptureEndedAndLiveClosed(rig); }, "the capture of one camera ends with Live View closed");
        const auto state = StateOf(rig.session);
        Check(state && state->capture.result && LiveHeldRowsOf(*state) == 1U, "the result keeps the start with both cameras found");
        const auto starts = rig.live.start_count;
        Check(rig.Calibration().choices.front().enabled, "the calibration is offered from the result of a capture of one camera with both cameras found");
        Check(!Direct(rig.session, RecalibrationOf(Action::Open)) && rig.live.start_count == starts + 1 && rig.Calibration().phase == Phase::Guide,
            "the open used the kept start, once, and the guide is open");
        Check(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held", "capture_pair live_restart=calibration_open"},
            "the log says that the open used the start");
    }
}

// The calibration opened from a result whose start of Live View is kept is offered as it is when Live View runs only while that start can
// be sent (RecalibrationFacts, PressRecalibration). With nothing in the way the open is taken and uses the start, once. With a thing in the
// way `open` is refused with the code that the real facts give: no start is sent, and the start is neither used nor dropped by the refused
// press (the press that puts the result away next still finds it, and the log names what is in its way then).
void TestCalibrationIsNotOpenedFromAResultWhoseStartCannotBeSent() {
    {
        FlowRig rig(true, true);
        (void)PairResultThatKeepsTheStart(rig);
        const auto starts = rig.live.start_count;
        Check(!Direct(rig.session, RecalibrationOf(Action::Open)), "with nothing in the way the calibration opens from the result");
        Check(rig.live.start_count == starts + 1 && rig.live.camera == WpdAgentCameraState::Live && rig.Calibration().phase == Phase::Guide,
            "the open used the kept start, once, and the guide is open");
        Check(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held", "capture_pair live_restart=calibration_open"},
            "the log says that the open used the start");
    }
    struct Scene {
        const char* name;
        std::function<void(FlowRig&)> put;
        Code code;
        const char* word;   // what the log says when the result is put away afterwards
    };
    const std::vector<Scene> scenes{
        // The facts are the real ones (Live View does not run), and that is the first thing that refuses an open (OpenRefusal).
        {"a hold of a camera is up", PutACameraHoldUp, Code::LiveNotRunning, "not_started"},
        {"the record of the holds cannot be read", MakeTheHoldRecordUnreadable, Code::LiveNotRunning, "not_started"},
        {"the settings panel is open", [](FlowRig& rig) { rig.settings.panel = true; }, Code::LiveNotRunning, "settings_panel"},
        {"a camera of the settings screen was not confirmed closed", SettingsCloseIsNotConfirmed, Code::LiveNotRunning, "close_unconfirmed"},
        // The prefix of the press refuses these before the flow is asked.
        {"the settings screen reads or writes", [](FlowRig& rig) { rig.settings.busy = true; }, Code::SettingsWriteHold, "settings_busy"},
        {"a recording destination preparation holds the cameras", BeginAPreparation, Code::CaptureRunning, "preparation"},
    };
    for (const auto& scene : scenes) {
        const auto must = [&](bool ok, const char* what) {
            if (!ok) throw std::runtime_error(std::string("the open from the result, ") + scene.name + ": " + what);
        };
        FlowRig rig(true, true);
        const auto run = PairResultThatKeepsTheStart(rig);
        const auto starts = rig.live.start_count;
        scene.put(rig);
        must(Direct(rig.session, RecalibrationOf(Action::Open)) == scene.code, "the open is not refused with its code");
        must(rig.live.start_count == starts && rig.live.camera == WpdAgentCameraState::Stopped, "a start was sent");
        must(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held"},
            "the refused open used or dropped the kept start");
        {
            const auto state = StateOf(rig.session);
            must(state && LiveHeldRowsOf(*state) == 1U, "the result no longer says that the camera is stopped for the confirmation");
        }
        must(!DismissDirect(rig, run) && rig.live.start_count == starts, "the press that puts the result away sent a start");
        must(rig.LiveRestartLog() == std::vector<std::string>{"capture_pair live_restart=held",
            std::string("capture_pair live_restart=dropped reason=") + scene.word},
            "the start was not kept until the result was put away, or the log does not name what was in its way");
    }
}

// ---- the two presses that hold the cameras, through the session with the desk of the product (R0 §3.3, M1 of the reading of K6b) ----
// In the guide and while the flow waits for the drawing, the presses of the table follow their own rules, but CameraSettings and
// PrepareRecordingDestination, which hold both cameras, are refused with captureRunning and the calibration's sentence (the table of R0 §3.3:
// guide and awaitingDrawing are `calibrating` in that column). The sentence is not on the wire (the answer carries the code), so it is read
// where the session got it: the answer of the desk of the product to the session's question, passed on unchanged. Neither the settings screen
// nor a preparation is reached.
void ExpectHoldingPressesRefused(FlowRig& rig, const char* where) {
    const auto calibrating = CalibratingSentence();
    for (const auto press : {Press::CameraSettings, Press::PrepareRecordingDestination}) {
        const std::string label = std::string(where) + ", " + std::string(WpdAgentV3PressName(press));
        const auto settings_before = rig.settings.presses;
        rig.other_answers.clear();
        if (rig.Do(PressOf(press)) != Code::CaptureRunning) throw std::runtime_error(label + ": not refused with captureRunning");
        bool asked = false;
        for (const auto& answer : rig.other_answers) {
            if (answer.kind != WpdAgentRecalibrationPressKind::holds_cameras) continue;
            asked = true;
            if (!answer.refusal || answer.refusal->code != Code::CaptureRunning || answer.refusal->sentence != calibrating)
                throw std::runtime_error(label + ": the desk's answer is not captureRunning with the calibration's sentence");
        }
        if (!asked) throw std::runtime_error(label + ": the desk of the product was not asked about a press that holds the cameras");
        if (rig.settings.presses != settings_before) throw std::runtime_error(label + ": the settings screen was reached");
        if (rig.gate.calls.load() != 0) throw std::runtime_error(label + ": a preparation was begun");
    }
}

void TestFlowRefusesThePressesThatHoldTheCameras() {
    FlowRig rig(true);
    Check(!rig.Do(RecalibrationOf(Action::Open)), "the opening is accepted");
    Check(rig.Calibration().phase == Phase::Guide, "the guide is open");
    ExpectHoldingPressesRefused(rig, "the guide");
    Check(rig.Calibration().phase == Phase::Guide, "the flow stays in the guide after the refused presses");

    Check(!rig.Do(RecalibrationOf(Action::ShootMat, rig.Calibration().flow_serial)), "the mat's shot is accepted");
    rig.Until(Phase::AwaitingDrawing, "the mat's shot ends");
    ExpectHoldingPressesRefused(rig, "awaiting the drawing");
    Check(rig.Calibration().phase == Phase::AwaitingDrawing, "the flow keeps waiting for the drawing after the refused presses");
}

// ---- the rows of the way in against the position and the condition ----

using EntryRowList = std::vector<std::pair<std::string, std::string>>;

EntryRowList EntryRowsOf(const WpdAgentV3Calibration& calibration) {
    EntryRowList rows;
    for (const auto& row : calibration.entry_rows) rows.emplace_back(row.kind, row.text);
    return rows;
}

// A fixed-condition position (and a condition that is read) has the three rows of the way in; a position set by hand has the row of the hand
// position as a fourth; no condition, or one that was not read, has the first row and the warning only. Each sentence is the shared one, and
// the rows are the same in every step of the flow (entryRows is given in every step). The revision in force is the one of the condition read,
// and none while no condition is drawn.
void TestEntryRowsByPosition() {
    using K = RecalibrationRowKind;
    const auto kind = [](K row_kind) { return std::string(RecalibrationRowKindCode(row_kind)); };
    const EntryRowList with_condition{{kind(K::text), RecalibrationEntryWhenText()}, {kind(K::text), RecalibrationEntryHandsOffText()},
        {kind(K::text), RecalibrationEntryLevelText()}};
    auto by_hand = with_condition;
    by_hand.emplace_back(kind(K::hand_reset), RecalibrationHandResetText());
    const EntryRowList no_condition{{kind(K::text), RecalibrationEntryWhenText()}, {kind(K::warning), RecalibrationNoConditionWarningText()}};

    FlowRig rig;
    // A fixed-condition position: no row of the hand position, and the revision of the condition read is in force.
    rig.live.placement = WpdAgentV2PlacementSource::FixedCondition;
    rig.live.placement_serial = 1;
    auto calibration = rig.Calibration();
    Check(EntryRowsOf(calibration) == with_condition, "a fixed-condition position has the three rows of the way in");
    Check(calibration.in_force.sequence == std::optional<std::uint32_t>{3U}, "the revision in force is the one of the condition read");
    // A position set by hand: the fourth row, whose kind is the hand reset's.
    rig.live.placement = WpdAgentV2PlacementSource::Manual;
    rig.live.placement_serial = 2;
    Check(EntryRowsOf(rig.Calibration()) == by_hand, "a position set by hand has the row of the hand position as a fourth");
    // Back to the condition's own position: the fourth row goes with the hand position.
    rig.live.placement = WpdAgentV2PlacementSource::FixedCondition;
    rig.live.placement_serial = 3;
    Check(EntryRowsOf(rig.Calibration()) == with_condition, "the row of the hand position goes when the position is not set by hand any more");
    // A condition that was not read: as no condition.
    auto invalid = ConditionOf(kCondition, 3);
    invalid.code = AgentConditionCode::invalid;
    rig.live.condition = invalid;
    Check(EntryRowsOf(rig.Calibration()) == no_condition, "a condition that was not read has the first row and the warning only");
    // No condition: the first row and the warning, whatever the position says; no revision in force while nothing is drawn.
    rig.live.condition.reset();
    rig.live.placement = WpdAgentV2PlacementSource::None;
    rig.live.placement_serial = 0;
    calibration = rig.Calibration();
    Check(EntryRowsOf(calibration) == no_condition && !calibration.in_force.sequence, "no condition has the first row and the warning only");
    rig.live.placement = WpdAgentV2PlacementSource::Manual;
    rig.live.placement_serial = 4;
    Check(EntryRowsOf(rig.Calibration()) == no_condition, "no condition has no row of the hand position either");
    rig.live.condition = ConditionOf(kCondition, 3);

    // The same rows in the guide: opened under a fixed-condition position, then the position is set by hand.
    rig.live.placement = WpdAgentV2PlacementSource::FixedCondition;
    rig.live.placement_serial = 5;
    Check(!rig.Do(RecalibrationOf(Action::Open)), "the opening is accepted under a fixed-condition position");
    calibration = rig.Calibration();
    Check(calibration.phase == Phase::Guide && EntryRowsOf(calibration) == with_condition, "the guide has the three rows");
    rig.live.placement = WpdAgentV2PlacementSource::Manual;
    rig.live.placement_serial = 6;
    calibration = rig.Calibration();
    Check(calibration.phase == Phase::Guide && EntryRowsOf(calibration) == by_hand, "the guide has the fourth row under a hand position");
}

} // namespace

int main() {
    try {
        TestPurposeTable();
        TestPurposeAtTheSessionSpots();
        TestResultRowsKeptAtTheLimit();
        TestHoldNoticeStaysAtTheLimit();
        TestCarryKeepsTheHoldNotice();
        TestFactsEachObstacle();
        TestOtherPressTable();
        TestRecalibrationRefusedByOtherWork();
        TestPairCaptureWithAndWithoutCalibration();
        TestEmptyDeskNeverOpens();
        TestPairCompositeCarriesTheMark();
        TestFlowThroughTheSession();
        TestCalibrationResultKeepsLive();
        TestKeptStartIsNotSentWhileSomethingIsInItsWay();
        TestKeptStartForOneCameraAndNoneForTheMatShot();
        TestCalibrationIsNotOpenedFromTheResultOfACaptureOnOneCamera();
        TestCalibrationIsNotOpenedFromAResultWhoseStartCannotBeSent();
        TestFlowRefusesThePressesThatHoldTheCameras();
        TestEntryRowsByPosition();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "agent stage 4 session contracts passed\n";
    return 0;
}
