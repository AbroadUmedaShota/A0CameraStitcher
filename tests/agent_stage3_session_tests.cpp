#include "a0/phase0/experimental/live_placement.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "record_root_test_seam.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <thread>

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

struct FakeLive {
    WpdAgentCameraState camera{WpdAgentCameraState::Stopped};
    WpdAgentV2Placement placement;
    bool start_allowed{true};
    std::optional<std::uint32_t> frame_age_ms;
    std::uint32_t returned_serial{};
    bool capture_transitions{};
    bool finish_live_close{};
    unsigned stop_count{}, start_count{};
};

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
    bool Press(const WpdAgentV2Request& request) {
        if (!live_.capture_transitions) return false;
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
        if (live_.finish_live_close && live_.camera == WpdAgentCameraState::Stopping) {
            live_.camera = WpdAgentCameraState::Stopped;
            live_.start_allowed = true;
        }
    }
    void RequestStop() {}
    void StopAndClose() {}

    FakeLive& live_;
};

using Session = WpdCameraAgentV3Session<FakeStage2>;
using Dispatcher = WpdCameraAgentV3Dispatcher<Session>;

WpdAgentV3StatePayload State(Dispatcher& dispatcher) {
    WpdAgentV3Request request;
    request.request_id = "test-state";
    request.operation = WpdAgentV3Operation::State;
    const auto response = ParseWpdAgentV3Response(dispatcher.Handle(BuildWpdAgentV3Request(request)),
        Expect::ForState(request.request_id, kAliases));
    Check(response.ok && response.response.success, "dispatcher returned a valid state");
    return std::get<WpdAgentV3StatePayload>(response.response.payload);
}

WpdAgentV3Response SendPress(Dispatcher& dispatcher, Press press, std::uint32_t serial, unsigned sequence, std::string alias = {}) {
    WpdAgentV3Request request;
    request.request_id = "test-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press = press;
    const auto id = std::to_string(sequence);
    request.press_id = std::string(32 - id.size(), '0') + id;
    request.camera_alias = std::move(alias);
    if (press == Press::ReleaseCameraHold) request.seen_hold_serial = serial;
    else if (press == Press::ApproveCaptureSettings) request.seen_settings_serial = serial;
    else request.seen_serial = serial;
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
    session.ObservePreflightSettings(map, first, changed);
    state = State(dispatcher);
    Check(state.settings.status == WpdAgentV3SettingsStatus::Mismatch, "different read-back values are shown as a mismatch");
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
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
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
    Refused(SendPress(dispatcher, Press::CapturePair, 0, 4), Code::CaptureRunning);
    Refused(SendPress(dispatcher, Press::FocusNear, 0, 100, kAliases.front()), Code::CaptureRunning);
    live.finish_live_close = true;
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; !finished && WpdAgentStillClock::now() < end;) {
        dispatcher.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    const auto result = State(dispatcher).capture;
    Check(finished && workers.load() == 1 && restart_log == 1 && live.start_count == 1 &&
        result.status == WpdAgentV3CaptureStatus::Ended && result.result && result.result->images.size() == 2,
        "worker runs once, publishes its terminal result, and restarts once after finishing");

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

    Check(SendPress(dispatcher, Press::StartLive, 0, 7).success, "a verified close permits an explicit return to live");
    frozen = finished = false;
    close_unconfirmed = true;
    Check(SendPress(dispatcher, Press::CapturePair, 0, 8).success, "synthetic unconfirmed still close begins");
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{2}; !finished && WpdAgentStillClock::now() < end;) {
        dispatcher.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    Check(finished && workers.load() == 2 && live.start_count == 2 && restart_log == 1 &&
        SendPress(dispatcher, Press::StartLive, 0, 9).result_code == "AgentFailure" &&
        !dispatcher.Shutdown(), "an unconfirmed still close refuses automatic and explicit reopen and reports unsafe shutdown");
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
    [[nodiscard]] std::optional<LivePlacementView> PlacementView() const { return view_; }

private:
    FakeStage2 base_;
    std::optional<LivePlacementView>& view_;
};

// The stage 3 state and presses read P from the machine's view: the source after-capture (a position corrected from the photos that was
// drawn) is said with its serial, a capture is judged against that serial, and "back to automatic" is not offered for it. auto-start and
// auto-button are said as none; the serial is capped at the pipe's counter.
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

    for (const auto source : {LivePlacementSource::auto_start, LivePlacementSource::auto_button}) {
        view->source = source;
        view->serial = 9;
        state = state_of();
        Check(state.placement.source == WpdAgentV3PlacementSource::None && state.placement.serial == 0,
            "a source that the operator app never makes is said as none");
    }
    view->source = LivePlacementSource::after_capture;
    view->serial = static_cast<std::uint64_t>(kWpdAgentV3MaxCounter) + 5U;
    state = state_of();
    Check(state.placement.source == WpdAgentV3PlacementSource::AfterCapture && state.placement.serial == kWpdAgentV3MaxCounter,
        "the serial is capped at the pipe's counter");
    view.reset();
    state = state_of();
    Check(state.placement.source == WpdAgentV3PlacementSource::None && state.placement.serial == 0, "a view that goes says no position");
}
} // namespace

int main(int argc, char** argv) {
    try {
        Check(argc == 2, "expected the source folder");
        TestSession();
        TestFocusSession();
        TestCaptureDispatch();
        TestImmutableRecords();
        TestSourceBoundaries(argv[1]);
        TestAfterCapturePlacement();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 session contracts: " << error.what() << '\n';
        return 1;
    }
}
