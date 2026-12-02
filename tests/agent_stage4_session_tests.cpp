// The stage 4 session of the camera agent, called directly through its dispatcher with a made-up stage 2 session and made-up boundaries:
// no camera, no pipe, no window, and every file in a temporary folder. What is fixed here:
//  - the purpose `pair`: the stage 4 session answers the seven presses of v3 and shows the capture as the stage 3 session does, side by side;
//  - with empty boundaries of the calibration, every press of the calibration is refused and the flow never opens;
//  - the facts of the flow: each of the eight fields that says something is in the way, set alone, gives its own refusal;
//  - the presses during a calibration (the table of the v4 document), the choices of each stage, and when Live is started again;
//  - every state on the way is one that the v4 reader accepts (the session checks each state with the v4 rules before it is sent);
//  - a composite of an ordinary pair capture made while the calibration in force is unchecked carries the row, the record and the log line of the
//    development window's pair capture, with the mark fixed when the capture was pressed.
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v4_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v4_response_reader.hpp"
#include "record_root_test_seam.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
using namespace a0::phase0::experimental;
using Code = WpdAgentV4PressCode;
using Press = WpdAgentV4Press;
using Phase = WpdAgentV4CalibrationPhase;
using Action = WpdAgentV4CalibrationAction;
using Expect = WpdAgentV4ResponseExpectation;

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
        directory_ = parent_ / ("a0-agent-v4-" + std::to_string(stamp));
        Check(fs::create_directory(directory_), "test storage is exclusive");
        records::test_seam::SetKnownFolderBase(directory_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }
    ~Sandbox() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-agent-v4-")) {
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
};

AgentCondition ConditionOf(const std::string& sha256, std::uint32_t sequence) {
    AgentCondition condition;
    condition.code = AgentConditionCode::read;
    a0::m2::experimental::LoadedFixedCompositeConditionV3 loaded;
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
        return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}};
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
        return state;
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
    boundaries.read_condition = [] { return std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>{}; };
    boundaries.settings_read_folder = settings;
    boundaries.hash = [](const std::vector<unsigned char>&) { return std::string(64, 'e'); };
    boundaries.lifetime_permits = [&fakes] { return fakes.lifetime_ok; };
    boundaries.utc_now = [] {
        return std::format("{:%Y-%m-%dT%H:%M:%SZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
    };
    boundaries.seed = [&fakes] { return 1000 + fakes.seeds++; };
    return boundaries;
}

using V3Session = WpdCameraAgentV3Session<FakeStage2>;
using V3Dispatcher = WpdCameraAgentV3Dispatcher<V3Session>;
using V4Session = WpdCameraAgentV4Session<FakeStage2>;
using V4Dispatcher = WpdCameraAgentV4Dispatcher<V4Session>;

std::string PressId(unsigned sequence) {
    const auto id = std::to_string(sequence);
    return std::string(32 - id.size(), '0') + id;
}

WpdAgentV4StatePayload State(V4Dispatcher& dispatcher) {
    WpdAgentV4Request request;
    request.request_id = "test-state";
    request.operation = WpdAgentV4Operation::State;
    const auto response = ParseWpdAgentV4Response(dispatcher.Handle(BuildWpdAgentV4Request(request)), Expect::ForState(request.request_id, kAliases));
    Check(response.ok && response.response.success, "the stage 4 state is one that the v4 reader accepts");
    return std::get<WpdAgentV4StatePayload>(response.response.payload);
}

WpdAgentV3StatePayload State(V3Dispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-state";
    request.operation = WpdAgentV3Operation::State;
    const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        WpdAgentV3ResponseExpectation::ForState(request.request_id, kAliases));
    Check(response.ok && response.response.success, "the stage 3 state is valid");
    return std::get<WpdAgentV3StatePayload>(response.response.payload);
}

// A press through the dispatcher: nullopt when accepted, else the code of PressNotAllowed.
std::optional<Code> Send(V4Dispatcher& dispatcher, WpdAgentV4Request request, unsigned& sequence) {
    request.request_id = "test-press";
    request.operation = WpdAgentV4Operation::Press;
    request.press_id = PressId(++sequence);
    const auto wire = dispatcher.Handle(BuildWpdAgentV4Request(request));
    Check(wire.find(kRegistration) == std::string::npos && wire.find(kCondition) == std::string::npos,
        "no digest of the registration or the condition enters the pipe");
    const auto received = ParseWpdAgentV4Response(wire, Expect::ForPress(request.request_id, WpdAgentV4PressPayloadOf(request)));
    Check(received.ok, "the press answer is one that the v4 reader accepts");
    if (received.response.success) return std::nullopt;
    const auto* refusal = std::get_if<WpdAgentV4RefusalPayload>(&received.response.payload);
    Check(refusal && refusal->code, "a refused press is PressNotAllowed with a code");
    return refusal->code;
}

WpdAgentV4Request PressOf(Press press, std::uint32_t seen_flow_serial = 1) {
    WpdAgentV4Request request;
    request.press = press;
    if (press != Press::RecalibrationOpen && static_cast<std::size_t>(press) >= kWpdAgentV3Presses.size())
        request.seen_flow_serial = seen_flow_serial;
    return request;
}

WpdAgentV4Request ShootOf(WpdAgentV4Shot shot, std::uint32_t serial) {
    auto request = PressOf(Press::RecalibrationShoot, serial);
    request.shot = shot;
    return request;
}

WpdAgentV4Request DecideOf(WpdAgentV4Decision decision, std::uint32_t serial, std::uint32_t outcome) {
    auto request = PressOf(Press::RecalibrationDecide, serial);
    request.decision = decision;
    request.seen_outcome_id = outcome;
    return request;
}

std::vector<Action> ActionsOf(const WpdAgentV4StatePayload& state) {
    std::vector<Action> actions;
    for (const auto& choice : state.calibration.choices) actions.push_back(choice.action);
    return actions;
}

const WpdAgentV4CalibrationChoice& ChoiceOf(const WpdAgentV4StatePayload& state, Action action) {
    for (const auto& choice : state.calibration.choices)
        if (choice.action == action) return choice;
    throw std::runtime_error("the choice is not offered");
}

template<class Dispatcher, class Predicate>
void TickUntil(Dispatcher& dispatcher, Predicate predicate, const char* message) {
    for (int i = 0; i < 1000; ++i) {
        dispatcher.Tick();
        Check(!dispatcher.SessionFaulted(), "the session does not fault in a tick");
        if (predicate()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    throw std::runtime_error(message);
}

// The first hold of a new record root is released while both sessions are closed, then Live is started.
template<class Dispatcher, class Request>
void ReleaseFirstHoldAndStart(Dispatcher& dispatcher, FakeLive& live, unsigned& sequence) {
    const auto state = State(dispatcher);
    Check(state.holds.size() == 1, "a new root has the first hold");
    Request release;
    release.request_id = "test-press";
    release.operation = decltype(release.operation)::Press;
    release.press = decltype(release.press)::ReleaseCameraHold;
    release.press_id = PressId(++sequence);
    release.seen_hold_serial = state.holds.front().hold_serial;
    (void)dispatcher.Handle([&] {
        if constexpr (std::is_same_v<Request, WpdAgentV4Request>) return BuildWpdAgentV4Request(release);
        else return BuildWpdAgentV3Request(release);
    }());
    Check(State(dispatcher).holds.empty(), "the first hold is released");
    live.camera = WpdAgentCameraState::Live;
    live.start_allowed = false;
}

// ---- the purpose pair: the same answers as the stage 3 session ----

void ComparePairStates(const WpdAgentV3StatePayload& three, const WpdAgentV4StatePayload& four, const char* where) {
    const auto fail = [where](const char* what) {
        throw std::runtime_error(std::string(where) + ": " + what);
    };
    if (four.presses.size() != 12 || three.presses.size() != 7) fail("the press tables have 7 and 12 rows");
    for (std::size_t i = 0; i < 7; ++i) {
        if (static_cast<std::size_t>(four.presses[i].press) != static_cast<std::size_t>(three.presses[i].press) ||
            four.presses[i].allowed != three.presses[i].allowed || four.presses[i].reason != three.presses[i].reason)
            fail("a press of v3 is answered otherwise");
    }
    if (four.cameras.size() != three.cameras.size()) fail("the cameras differ");
    for (std::size_t i = 0; i < three.cameras.size(); ++i)
        if (four.cameras[i].state != three.cameras[i].state) fail("a camera's state differs");
    if (four.capture.status != three.capture.status) fail("the capture status differs");
    if (four.capture.allowed.allowed != three.capture.allowed.allowed || four.capture.allowed.reason != three.capture.allowed.reason ||
        four.capture.allowed.code.has_value() != three.capture.allowed.code.has_value() ||
        (three.capture.allowed.code && static_cast<std::size_t>(*four.capture.allowed.code) !=
            static_cast<std::size_t>(*three.capture.allowed.code)))
        fail("capture.allowed differs");
    if (four.capture.rows.size() != three.capture.rows.size()) fail("the capture rows differ");
    if (four.capture.result.has_value() != three.capture.result.has_value()) fail("the result is there in one only");
    if (three.capture.result) {
        const auto& a = *three.capture.result;
        const auto& b = *four.capture.result;
        if (a.kind != b.kind || a.choices != b.choices || a.camera_side != b.camera_side || a.rows.size() != b.rows.size())
            fail("the result differs");
        for (std::size_t i = 0; i < a.rows.size(); ++i)
            if (a.rows[i].kind != b.rows[i].kind || a.rows[i].text != b.rows[i].text) fail("a row of the result differs");
    }
    if (four.holds.size() != three.holds.size() || four.holds_readable != three.holds_readable) fail("the holds differ");
    if (four.settings.status != three.settings.status) fail("the settings differ");
    const auto expected_purpose = four.capture.status == WpdAgentV3CaptureStatus::None ? WpdAgentV4CapturePurpose::None :
        WpdAgentV4CapturePurpose::Pair;
    if (four.capture.purpose != expected_purpose) fail("the purpose of a pair capture is pair");
    if (four.calibration.phase != Phase::Idle) fail("the calibration stays idle");
}

void TestPairMatchesStage3() {
    ShotScript script;
    std::atomic<unsigned> shots{};
    bool blocked = false;
    DeskFakes fakes;

    const Sandbox three_sandbox;
    const auto three_root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive three_live;
    V3Session three_session(Stage3Boundaries(three_root, script, shots, blocked), three_live);
    V3Dispatcher three(three_session, 1, [] { return true; });

    const Sandbox four_sandbox;
    const auto four_root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive four_live;
    four_live.condition = ConditionOf(kCondition, 3);
    V4Session four_session(Stage3Boundaries(four_root, script, shots, blocked), DeskBoundaries(fakes, four_sandbox.Path() / "settings"),
        four_live);
    V4Dispatcher four(four_session, 1, [] { return true; });

    // The hello: the 15 sentences of v3 first, in the same order, then the 11 of the calibration.
    WpdAgentV3Request hello3;
    hello3.request_id = "first-hello";
    const auto greeting3 = ParseWpdAgentV3Response(three.Handle(BuildWpdAgentV3Request(hello3)),
        WpdAgentV3ResponseExpectation::ForFirstHello(hello3.request_id));
    WpdAgentV4Request hello4;
    hello4.request_id = "first-hello";
    const auto greeting4 = ParseWpdAgentV4Response(four.Handle(BuildWpdAgentV4Request(hello4)), Expect::ForFirstHello(hello4.request_id));
    Check(greeting3.ok && greeting4.ok && greeting4.response.success, "both hellos are valid");
    const auto& refusals3 = std::get<WpdAgentV3HelloPayload>(greeting3.response.payload).press_refusals;
    const auto& refusals4 = std::get<WpdAgentV4HelloPayload>(greeting4.response.payload).press_refusals;
    Check(refusals3.size() == 15 && refusals4.size() == 26, "the hellos have 15 and 26 sentences of refusal");
    for (std::size_t i = 0; i < refusals4.size(); ++i) {
        Check(!refusals4[i].text.empty(), "every code of v4 has a sentence");
        if (i < refusals3.size()) Check(refusals4[i].text == refusals3[i].text, "the sentences of v3 are the same in v4");
    }

    unsigned sequence3 = 0, sequence4 = 0;
    ComparePairStates(State(three), State(four), "a new root");
    ReleaseFirstHoldAndStart<V3Dispatcher, WpdAgentV3Request>(three, three_live, sequence3);
    ReleaseFirstHoldAndStart<V4Dispatcher, WpdAgentV4Request>(four, four_live, sequence4);
    ComparePairStates(State(three), State(four), "live, no hold");

    // A settings write hold refuses the pair capture with the same code.
    blocked = true;
    ComparePairStates(State(three), State(four), "a settings write hold");
    blocked = false;

    // The pair capture: the same answer, the same capture while it runs and when it has ended, and the same one restart of Live.
    WpdAgentV3Request capture3;
    capture3.request_id = "test-press";
    capture3.operation = WpdAgentV3Operation::Press;
    capture3.press = WpdAgentV3Press::CapturePair;
    capture3.press_id = PressId(++sequence3);
    const auto answer3 = ParseWpdAgentV3Response(three.Handle(BuildWpdAgentV3Request(capture3)),
        WpdAgentV3ResponseExpectation::ForPress(capture3.request_id, WpdAgentV3PressPayloadOf(capture3)));
    const auto answer4 = Send(four, PressOf(Press::CapturePair), sequence4);
    Check(answer3.ok && answer3.response.success && !answer4, "both accept the pair capture");
    ComparePairStates(State(three), State(four), "the capture runs");
    TickUntil(three, [&] { return State(three).capture.status == WpdAgentV3CaptureStatus::Ended; }, "the stage 3 capture ends");
    TickUntil(four, [&] { return State(four).capture.status == WpdAgentV3CaptureStatus::Ended; }, "the stage 4 capture ends");
    ComparePairStates(State(three), State(four), "the capture ended");
    Check(three_live.start_count == 1 && four_live.start_count == 1 && three_live.stop_count == 1 && four_live.stop_count == 1,
        "each pair capture stopped Live once and started it once");
    Check(shots.load() == 0, "a pair capture never freezes a calibration shot");
}

// ---- the mark of a composite of an ordinary pair capture (ADR-0048, using it in the camera app, 4) ----
// The pair capture of the stage 4 session is begun with the mark of the calibration in force when it was pressed: a composite made while that mark
// is on the side of "unchecked" carries the row of the development window's pair capture (the shared sentence), one record in its run and the
// window's log line; a checked mark adds nothing. The made-up composite is not a v3 result that the state would send, so the state is not read
// here: the result, the record and the log are looked at as the capture's finish leaves them.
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
        V4Session session(std::move(stage3), std::move(desk), live);
        V4Dispatcher dispatcher(session, 1, [] { return true; });
        unsigned sequence = 0;
        ReleaseFirstHoldAndStart<V4Dispatcher, WpdAgentV4Request>(dispatcher, live, sequence);
        Check(!Send(dispatcher, PressOf(Press::CapturePair), sequence), "the pair capture is accepted");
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

// ---- empty boundaries: the calibration never opens ----

void TestEmptyBoundariesRefuseEveryPress() {
    ShotScript script;
    std::atomic<unsigned> shots{};
    bool blocked = false;
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    FakeLive live;
    live.condition = ConditionOf(kCondition, 3);
    V4Session session(Stage3Boundaries(root, script, shots, blocked), WpdAgentRecalibrationBoundaries{}, live);
    V4Dispatcher dispatcher(session, 1, [] { return true; });
    unsigned sequence = 0;
    ReleaseFirstHoldAndStart<V4Dispatcher, WpdAgentV4Request>(dispatcher, live, sequence);
    const auto state = State(dispatcher);
    Check(state.calibration.phase == Phase::Idle && ActionsOf(state) == std::vector<Action>{Action::Open} &&
        !state.calibration.choices.front().enabled && !state.calibration.choices.front().reason.empty(),
        "the entrance is shown and cannot be pressed");
    Check(Send(dispatcher, PressOf(Press::RecalibrationOpen), sequence) == Code::LifetimeShort, "the opening is refused");
    const auto serial = State(dispatcher).calibration.flow_serial;
    Check(Send(dispatcher, ShootOf(WpdAgentV4Shot::Mat, serial), sequence).has_value(), "the shot is refused");
    Check(Send(dispatcher, PressOf(Press::RecalibrationAbort, serial), sequence).has_value(), "the stop is refused");
    Check(Send(dispatcher, DecideOf(WpdAgentV4Decision::Quit, serial, 1), sequence).has_value(), "the decision is refused");
    Check(Send(dispatcher, PressOf(Press::RecalibrationLeave, serial), sequence).has_value(), "leaving is refused");
    const auto after = State(dispatcher);
    Check(after.calibration.phase == Phase::Idle && after.calibration.flow_serial == serial && shots.load() == 0,
        "nothing changed and no shot was frozen");
}

// ---- the facts: every field that says something is in the way, alone ----

void TestFactsEachObstacle() {
    const auto condition = std::optional<AgentCondition>{ConditionOf(kCondition, 3)};
    WpdAgentStage3CalibrationFacts clear;
    clear.live_running = true;
    clear.composite_ready = true;
    clear.sessions_closed = false;
    clear.registration_sha256 = kRegistration;
    auto guide = RecalibrationFlowStart(5, 9);
    guide.phase = RecalibrationPhase::guide;
    const auto refusal_of = [&](const RecalibrationHostFacts& facts) {
        return recalibration_flow_detail::ShotRefusal(guide, RecalibrationShot::mat, guide.flow_serial, facts);
    };
    const auto base = wpd_agent_v4_session_detail::CalibrationFactsOf(clear, condition, true);
    Check(refusal_of(base) == RecalibrationRefusal::none && !base.single_shot_offered && base.condition_sha256 == kCondition &&
        base.registration_sha256 == kRegistration, "with nothing in the way the mat can be shot");
    struct Scene {
        const char* name;
        std::function<void(WpdAgentStage3CalibrationFacts&, std::optional<AgentCondition>&, bool&)> change;
        RecalibrationRefusal expected;
    };
    const std::vector<Scene> scenes{
        {"capture running", [](auto& f, auto&, bool&) { f.capture_running = true; }, RecalibrationRefusal::capture_running},
        {"holds unreadable", [](auto& f, auto&, bool&) { f.hold_record_unreadable = true; }, RecalibrationRefusal::hold_record_unreadable},
        {"camera hold", [](auto& f, auto&, bool&) { f.camera_hold = true; }, RecalibrationRefusal::camera_hold},
        {"live not running", [](auto& f, auto&, bool&) { f.live_running = false; }, RecalibrationRefusal::live_not_running},
        {"no condition", [](auto&, auto& c, bool&) { c.reset(); }, RecalibrationRefusal::no_condition},
        {"composite not ready", [](auto& f, auto&, bool&) { f.composite_ready = false; }, RecalibrationRefusal::composite_not_ready},
        {"settings write hold", [](auto& f, auto&, bool&) { f.settings_write_hold = true; }, RecalibrationRefusal::settings_write_hold},
        {"lifetime short", [](auto&, auto&, bool& l) { l = false; }, RecalibrationRefusal::lifetime_short},
    };
    for (const auto& scene : scenes) {
        auto stage3 = clear;
        auto in_force = condition;
        bool lifetime = true;
        scene.change(stage3, in_force, lifetime);
        if (refusal_of(wpd_agent_v4_session_detail::CalibrationFactsOf(stage3, in_force, lifetime)) != scene.expected) {
            std::cerr << "fact scene: " << scene.name << '\n';
            throw std::runtime_error("a fact that is in the way did not give its refusal");
        }
    }
    // A condition that was not read is not available, and its digest is not passed on.
    auto unread = ConditionOf(kCondition, 3);
    unread.code = AgentConditionCode::invalid;
    const auto facts = wpd_agent_v4_session_detail::CalibrationFactsOf(clear, unread, true);
    Check(!facts.condition_available && facts.condition_sha256.empty(), "an unread condition is not available");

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
    unsigned sequence = 0;
    ReleaseFirstHoldAndStart<V3Dispatcher, WpdAgentV3Request>(dispatcher, live, sequence);
    blocked = true;
    read = session.CalibrationFacts();
    Check(!read.camera_hold && read.live_running && read.composite_ready && read.settings_write_hold && !read.sessions_closed,
        "Live, no hold and the settings write hold are read");
}

// ---- the flow through the session: presses, choices, Live ----

struct FlowRig {
    ShotScript script;
    std::atomic<unsigned> shots{};
    bool blocked{false};
    DeskFakes fakes;
    Sandbox sandbox;
    records::TrustedRecordRoot root{records::TrustedRecordRoot::ForKnownFolder()};
    FakeLive live;
    V4Session session;
    V4Dispatcher dispatcher;
    unsigned sequence{};

    FlowRig()
        : session(Stage3Boundaries(root, script, shots, blocked), DeskBoundaries(fakes, sandbox.Path() / "settings"), live),
          dispatcher(session, 1, [] { return true; }) {
        live.condition = ConditionOf(kCondition, 3);
        ReleaseFirstHoldAndStart<V4Dispatcher, WpdAgentV4Request>(dispatcher, live, sequence);
    }
    WpdAgentV4StatePayload Now() { return State(dispatcher); }
    std::optional<Code> Do(WpdAgentV4Request request) { return Send(dispatcher, std::move(request), sequence); }
    void Until(Phase phase, const char* message) {
        TickUntil(dispatcher, [&] { return Now().calibration.phase == phase; }, message);
    }
};

void ExpectV3Refusals(FlowRig& rig, Code code, const char* message) {
    for (const auto press : {Press::StepPosition, Press::CapturePair, Press::ReturnToAutomatic, Press::ReleaseCameraHold,
             Press::ApproveCaptureSettings}) {
        auto request = PressOf(press);
        if (press == Press::StepPosition) request.camera_alias = "CAM-B";
        if (press == Press::ReleaseCameraHold) request.seen_hold_serial = 1;
        if (press == Press::ApproveCaptureSettings) request.seen_settings_serial = 1;
        if (rig.Do(request) != code) throw std::runtime_error(message);
    }
}

void TestFlowThroughTheSession() {
    FlowRig rig;
    auto state = rig.Now();
    Check(state.calibration.phase == Phase::Idle && ActionsOf(state) == std::vector<Action>{Action::Open} &&
        state.calibration.choices.front().enabled && !state.calibration.busy && !state.calibration.entry_rows.empty(),
        "idle offers the opening");
    Check(rig.fakes.mark_reads.load() == 2, "the mark is read when the desk is made and when the condition is first seen");

    // Open: the guide. The presses of v3 but starting Live are refused with calibrating; capture.allowed says so too.
    Check(!rig.Do(PressOf(Press::RecalibrationOpen)), "the opening is accepted");
    state = rig.Now();
    Check(state.calibration.phase == Phase::Guide && ActionsOf(state) == std::vector<Action>({Action::ShootMat, Action::Leave}) &&
        state.capture.allowed.code == Code::Calibrating, "the guide offers the mat's shot and leaving");
    ExpectV3Refusals(rig, Code::Calibrating, "a press of v3 in the guide is refused with calibrating");
    Check(rig.Do(PressOf(Press::RecalibrationOpen)) == Code::Busy, "a second opening is busy");
    const auto guide_serial = state.calibration.flow_serial;
    Check(rig.Do(ShootOf(WpdAgentV4Shot::Mat, guide_serial + 1)) == Code::FlowChanged, "a stale serial is refused");
    Check(rig.Do(ShootOf(WpdAgentV4Shot::Drawing, guide_serial)) == Code::ShotNotOffered, "the drawing is not offered in the guide");
    for (int i = 0; i < 5; ++i) (void)rig.Now();
    Check(rig.fakes.mark_reads.load() == 2, "the mark is not read for each state");

    // The mat's shot: the same capture path (Live stopped once), no choice while it runs, then Live started once.
    Check(!rig.Do(ShootOf(WpdAgentV4Shot::Mat, guide_serial)), "the mat's shot is accepted");
    state = rig.Now();
    Check(state.calibration.phase == Phase::CapturingMat && state.calibration.busy && state.calibration.choices.empty() &&
        state.capture.purpose == WpdAgentV4CapturePurpose::CalibrationMat && rig.live.stop_count == 1,
        "the mat's shot runs as a pair capture with its purpose");
    ExpectV3Refusals(rig, Code::CaptureRunning, "a press of v3 during a shot is refused with captureRunning");
    Check(rig.Do(PressOf(Press::RecalibrationLeave, state.calibration.flow_serial)) == Code::CaptureRunning, "leaving waits for the shot");
    rig.Until(Phase::AwaitingDrawing, "the mat's shot ends");
    state = rig.Now();
    Check(ActionsOf(state) == std::vector<Action>({Action::ShootDrawing, Action::Leave}) &&
        state.capture.status == WpdAgentV3CaptureStatus::None && rig.live.start_count == 1,
        "after the mat's shot the drawing is offered and Live was started once");

    // The drawing's shot: computing, then the result (the job cannot run here, so it is unusable); Live is not started.
    Check(!rig.Do(ShootOf(WpdAgentV4Shot::Drawing, state.calibration.flow_serial)), "the drawing's shot is accepted");
    rig.Until(Phase::Result, "the drawing's shot ends in a result");
    state = rig.Now();
    Check(rig.fakes.job_sinks.load() == 1 && rig.live.start_count == 1 && state.calibration.outcome &&
        state.calibration.outcome->verdict == WpdAgentV4Verdict::Unusable &&
        ActionsOf(state) == std::vector<Action>({Action::Retake, Action::Quit}) && ChoiceOf(state, Action::Quit).safe,
        "an unusable result offers retake and quit, Live stays stopped");
    Check(rig.Do(PressOf(Press::StartLive)) == Code::Calibrating, "Live cannot be started while the result is shown");
    ExpectV3Refusals(rig, Code::Calibrating, "a press of v3 on the result is refused with calibrating");
    const auto serial = state.calibration.flow_serial;
    const auto outcome = state.calibration.outcome->outcome_id;
    Check(rig.Do(DecideOf(WpdAgentV4Decision::Use, serial, outcome)) == Code::DecisionNotOffered, "use is not offered");
    Check(rig.Do(DecideOf(WpdAgentV4Decision::Quit, serial, outcome == 1 ? 2 : outcome - 1)) == Code::OutcomeChanged,
        "a stale outcome is refused");

    // Retake: back to the guide, Live started once, nothing composed.
    Check(!rig.Do(DecideOf(WpdAgentV4Decision::Retake, serial, outcome)), "retake is accepted");
    state = rig.Now();
    Check(state.calibration.phase == Phase::Guide && rig.live.start_count == 2 && state.capture.status == WpdAgentV3CaptureStatus::None,
        "retake goes back to the guide and starts Live once");

    // Again to a result, then quit: the drawing's pair is composed with the frozen view and shown; Live started once after.
    Check(!rig.Do(ShootOf(WpdAgentV4Shot::Mat, state.calibration.flow_serial)), "the mat's shot again");
    rig.Until(Phase::AwaitingDrawing, "the second mat's shot ends");
    Check(!rig.Do(ShootOf(WpdAgentV4Shot::Drawing, rig.Now().calibration.flow_serial)), "the drawing's shot again");
    rig.Until(Phase::Result, "the second result");
    state = rig.Now();
    const auto lives = rig.live.start_count;
    Check(!rig.Do(DecideOf(WpdAgentV4Decision::Quit, state.calibration.flow_serial, state.calibration.outcome->outcome_id)), "quit is accepted");
    rig.Until(Phase::Idle, "the decided pair is composed");
    state = rig.Now();
    Check(state.capture.status == WpdAgentV3CaptureStatus::Ended && state.capture.purpose == WpdAgentV4CapturePurpose::CalibrationDecided &&
        state.capture.result && !state.capture.result->choices.empty() && rig.live.start_count == lives + 1 &&
        !state.calibration.rows.empty(), "the decided composite is shown, Live was started once and the flow says how it ended");
    const bool mark_row = std::ranges::any_of(state.capture.result->rows, [](const WpdAgentV3Row& row) { return row.kind == "calibrationMark"; });
    Check(mark_row, "a composite made while the calibration in force is unchecked says so");
    Check(rig.fakes.confirm_sinks.load() == 0, "quitting writes nothing");

    // A shot that fails: back to idle, a result with no choice, Live not started.
    Check(!rig.Do(PressOf(Press::RecalibrationOpen)), "open again");
    {
        std::lock_guard lock(rig.script.mutex);
        rig.script.ends = {WpdAgentCalibrationShotEnd::failed};
    }
    const auto before_fail = rig.live.start_count;
    Check(!rig.Do(ShootOf(WpdAgentV4Shot::Mat, rig.Now().calibration.flow_serial)), "a shot that will fail");
    rig.Until(Phase::Idle, "the failed shot ends the flow");
    state = rig.Now();
    Check(state.capture.status == WpdAgentV3CaptureStatus::Ended && state.capture.purpose == WpdAgentV4CapturePurpose::CalibrationMat &&
        state.capture.result && state.capture.result->kind == WpdAgentV3ResultKind::None && state.capture.result->choices.empty() &&
        rig.live.start_count == before_fail && !state.calibration.rows.empty(), "a failed shot shows no choice and does not start Live");

    // The drawing's shot that only the deadline stopped: composed with the condition in force, not calibrated, Live not started.
    rig.live.camera = WpdAgentCameraState::Live;
    rig.live.start_allowed = false;
    Check(!rig.Do(PressOf(Press::RecalibrationOpen)), "open for a stopped drawing");
    Check(!rig.Do(ShootOf(WpdAgentV4Shot::Mat, rig.Now().calibration.flow_serial)), "the mat");
    rig.Until(Phase::AwaitingDrawing, "the mat ends");
    {
        std::lock_guard lock(rig.script.mutex);
        rig.script.ends = {WpdAgentCalibrationShotEnd::stopped_after_originals};
    }
    const auto before_stopped = rig.live.start_count;
    const auto sinks_before = rig.fakes.job_sinks.load();
    Check(!rig.Do(ShootOf(WpdAgentV4Shot::Drawing, rig.Now().calibration.flow_serial)), "the drawing that the deadline stops");
    rig.Until(Phase::Idle, "the stopped drawing is composed");
    state = rig.Now();
    Check(state.capture.purpose == WpdAgentV4CapturePurpose::CalibrationDrawing && rig.live.start_count == before_stopped &&
        rig.fakes.job_sinks.load() == sinks_before, "a stopped drawing is composed, not calibrated, and Live is not started");

    // The condition changed after the mat's pair: the drawing's shot is refused and the flow goes back to the guide.
    rig.live.camera = WpdAgentCameraState::Live;
    rig.live.start_allowed = false;
    Check(!rig.Do(PressOf(Press::RecalibrationOpen)), "open for a changed condition");
    Check(!rig.Do(ShootOf(WpdAgentV4Shot::Mat, rig.Now().calibration.flow_serial)), "the mat under the first condition");
    rig.Until(Phase::AwaitingDrawing, "the mat ends");
    rig.live.condition = ConditionOf(kOtherCondition, 4);
    Check(rig.Do(ShootOf(WpdAgentV4Shot::Drawing, rig.Now().calibration.flow_serial)) == Code::ConditionChanged,
        "the drawing is refused under another condition");
    state = rig.Now();
    Check(state.calibration.phase == Phase::Guide, "the flow goes back to the guide");

    // Leave from the guide: idle, Live as it is.
    const auto before_leave = rig.live.start_count;
    Check(!rig.Do(PressOf(Press::RecalibrationLeave, state.calibration.flow_serial)), "leaving is accepted");
    state = rig.Now();
    Check(state.calibration.phase == Phase::Idle && rig.live.start_count == before_leave && !state.calibration.rows.empty(),
        "leaving goes to idle and does not touch Live");
}

// ---- the rows of the way in against the position and the condition ----

using EntryRowList = std::vector<std::pair<std::string, std::string>>;

EntryRowList EntryRowsOf(const WpdAgentV4StatePayload& state) {
    EntryRowList rows;
    for (const auto& row : state.calibration.entry_rows) rows.emplace_back(row.kind, row.text);
    return rows;
}

// A fixed-condition position (and a condition that is read) has the three rows of the way in; a position set by hand has the row of the hand
// position as a fourth; no condition has the first row and the warning only. Each sentence is the shared one, and the rows are the same in every
// step of the flow (the v4 document: entryRows is given in every step). The samples of the v4 folder say the same of the pipe.
void TestEntryRowsByPosition() {
    using K = RecalibrationRowKind;
    const auto kind = [](K row_kind) { return std::string(RecalibrationRowKindCode(row_kind)); };
    const EntryRowList with_condition{{kind(K::text), RecalibrationEntryWhenText()}, {kind(K::text), RecalibrationEntryHandsOffText()},
        {kind(K::text), RecalibrationEntryLevelText()}};
    auto by_hand = with_condition;
    by_hand.emplace_back(kind(K::hand_reset), RecalibrationHandResetText());
    const EntryRowList no_condition{{kind(K::text), RecalibrationEntryWhenText()}, {kind(K::warning), RecalibrationNoConditionWarningText()}};

    FlowRig rig;
    // A fixed-condition position: no row of the hand position.
    rig.live.placement = WpdAgentV2PlacementSource::FixedCondition;
    rig.live.placement_serial = 1;
    Check(EntryRowsOf(rig.Now()) == with_condition, "a fixed-condition position has the three rows of the way in");
    // A position set by hand: the fourth row, whose kind is the hand reset's.
    rig.live.placement = WpdAgentV2PlacementSource::Manual;
    rig.live.placement_serial = 2;
    Check(EntryRowsOf(rig.Now()) == by_hand, "a position set by hand has the row of the hand position as a fourth");
    // Back to the condition's own position: the fourth row goes with the hand position.
    rig.live.placement = WpdAgentV2PlacementSource::FixedCondition;
    rig.live.placement_serial = 3;
    Check(EntryRowsOf(rig.Now()) == with_condition, "the row of the hand position goes when the position is not set by hand any more");
    // No condition: the first row and the warning, whatever the position says.
    rig.live.condition.reset();
    rig.live.placement = WpdAgentV2PlacementSource::None;
    rig.live.placement_serial = 0;
    Check(EntryRowsOf(rig.Now()) == no_condition, "no condition has the first row and the warning only");
    rig.live.placement = WpdAgentV2PlacementSource::Manual;
    rig.live.placement_serial = 4;
    Check(EntryRowsOf(rig.Now()) == no_condition, "no condition has no row of the hand position either");
    rig.live.condition = ConditionOf(kCondition, 3);

    // The same rows in the guide: opened under a fixed-condition position, then the position is set by hand.
    rig.live.placement = WpdAgentV2PlacementSource::FixedCondition;
    rig.live.placement_serial = 5;
    Check(!rig.Do(PressOf(Press::RecalibrationOpen)), "the opening is accepted under a fixed-condition position");
    auto state = rig.Now();
    Check(state.calibration.phase == Phase::Guide && EntryRowsOf(state) == with_condition, "the guide has the three rows");
    rig.live.placement = WpdAgentV2PlacementSource::Manual;
    rig.live.placement_serial = 6;
    state = rig.Now();
    Check(state.calibration.phase == Phase::Guide && EntryRowsOf(state) == by_hand, "the guide has the fourth row under a hand position");
}

} // namespace

int main() {
    try {
        TestFactsEachObstacle();
        TestEmptyBoundariesRefuseEveryPress();
        TestPairMatchesStage3();
        TestPairCompositeCarriesTheMark();
        TestFlowThroughTheSession();
        TestEntryRowsByPosition();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "agent stage 4 session contracts passed\n";
    return 0;
}
