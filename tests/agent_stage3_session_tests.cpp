#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "record_root_test_seam.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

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
    std::uint32_t returned_serial{};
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
    bool Press(const WpdAgentV2Request&) { return false; }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string&) {
        return WpdAgentV2Rejection::LiveViewFrameUnavailable;
    }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() {
        return WpdAgentV2Rejection::CompositeFrameUnavailable;
    }
    void Tick() {}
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

WpdAgentV3Response SendPress(Dispatcher& dispatcher, Press press, std::uint32_t serial, unsigned sequence) {
    WpdAgentV3Request request;
    request.request_id = "test-press";
    request.operation = WpdAgentV3Operation::Press;
    request.press = press;
    const auto id = std::to_string(sequence);
    request.press_id = std::string(32 - id.size(), '0') + id;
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
    Check(body.find("wpd_camera_agent_v3_") == std::string::npos, "the product Agent main leaves v3 dormant");
}
} // namespace

int main(int argc, char** argv) {
    try {
        Check(argc == 2, "expected the source folder");
        TestSession();
        TestImmutableRecords();
        TestSourceBoundaries(argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 session contracts: " << error.what() << '\n';
        return 1;
    }
}
