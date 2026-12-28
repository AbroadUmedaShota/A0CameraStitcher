// The state fixtures of the v3 pipe (tests/fixtures/wpd-camera-agent-v3/state-*.response.json) against what the stage 3 session
// writes. The real session and dispatcher run over a stage 2 that answers with the stage 2 parts of a fixture (the cameras, the rows
// of StartLive, StopLive and StepPosition, the composite rows, the placement, the level rows and the words of the movable camera). The
// session writes the rest from its own state: the holds of a test record root, the settings it observed, a capture made with a fake
// job whose worker records the holds through RunHeldPairCapture and hands back the fixture's result. The state answer the dispatcher
// sends is read back with the v3 reader and compared with the fixture field by field, every sentence byte for byte.
//
// Not compared, by name (each is counted in the output):
//   - the focus rows of the live fixtures that the state does not decide (kUndecidedLiveFocusRows): an Agent built without the focus
//     entrance says that the build has no focus, an Agent built with it says each camera's reason from its mode, turn and lease;
//   - the tilt against the mat of state-live, state-live-ready and the two states of one body (state-live-one-camera-a and -b): it is
//     measured from a saved original, which no fake gives here;
//   - the serials of holds and settings (random in the session) and the run id of a result (made by the session at the press).
// The stage 2 parts and the capture result are given from the fixture: their comparison shows only that the stage 3 session passes
// them on unchanged. The stage 2 session's own sentences are checked by its own tests, not here.
//
// The rows about the place of the live picture (#453) are the session's own and are never given from a fixture: liveStarting (a fixed
// clock, state-live-starting), drawingSwap (the session marks the fake position machine when the result is put away,
// state-capture-drawing-swap) and liveStopped (a capture that lets no start of Live View be kept, state-capture-composite-live-stopped).
#include "a0/phase0/experimental/live_placement.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "record_root_test_seam.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
namespace text = a0::phase0::experimental::capture_stage_text;
using namespace a0::phase0::experimental;
using Press = WpdAgentV3Press;
using Expect = WpdAgentV3ResponseExpectation;

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};
const std::string kRegistration(64, 'a');
const std::string kNewRegistration(64, 'b');

// The live fixtures whose focus rows the state does not decide (the README of the fixtures says why).
constexpr std::array<std::string_view, 12> kUndecidedLiveFocusRows{
    "state-capture-composite.response.json", "state-capture-composite-revision.response.json",
    "state-capture-composite-unmeasured.response.json",
    "state-capture-composite-warning.response.json", "state-capture-corrected.response.json",
    "state-capture-kept-by-hand.response.json", "state-capture-no-condition.response.json",
    "state-capture-originals-only.response.json", "state-live.response.json", "state-live-manual.response.json",
    "state-live-settings-pending.response.json", "state-live-pixel-scale.response.json"};
// The fixtures with a tilt against the mat.
constexpr std::array<std::string_view, 4> kMeasuredTilt{"state-live.response.json", "state-live-ready.response.json",
    "state-live-one-camera-a.response.json", "state-live-one-camera-b.response.json"};

void Check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template<std::size_t N>
bool Listed(const std::array<std::string_view, N>& list, std::string_view name) {
    return std::find(list.begin(), list.end(), name) != list.end();
}

class Sandbox final {
public:
    Sandbox() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = parent_ / ("a0-agent-v3-fixtures-" + std::to_string(stamp));
        Check(fs::create_directory(directory_), "test storage is exclusive");
        records::test_seam::SetKnownFolderBase(directory_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }

    ~Sandbox() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-agent-v3-fixtures-")) {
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

// ---- the fixtures ----

fs::path fixtures;

std::string ReadBytes(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    Check(static_cast<bool>(input), file.filename().string() + ": the fixture can be opened");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

WpdAgentV3StatePayload Fixture(const std::string& name) {
    const auto parsed = ParseWpdAgentV3Response(ReadBytes(fixtures / name), Expect::ForState("wd-0002", kAliases));
    Check(parsed.ok && parsed.response.success, name + ": the fixture is a valid state");
    return std::get<WpdAgentV3StatePayload>(parsed.response.payload);
}

// What the stage 2 session answers, taken from a fixture.
struct Stage2View {
    WpdAgentV2StatePayload state;
    std::optional<LivePlacementView> placement;
    // The registered cameras that the search at the start of Live View did not find (#460), as the stage 1 session says them while it runs.
    // No fixture has a word for it: it is read from the cameras (AbsentAliasesOf).
    std::vector<std::string> absent;
    // The mark of the position machine that a result of a pair capture was put away (#453). The session sets it and takes it off; no
    // fixture carries it, so showing another fixture keeps it.
    bool result_closed{};
};

// The registered cameras that the search at the start of Live View did not find, from the cameras of a fixture. The stage 1 session says a
// camera is absent while its session runs (a camera starts, runs or stops), and an absent camera is shown as stopped with no frame, no frame
// age and no failure sentence. No fixture of two cameras has one: in each, either no camera starts, runs or stops, or no camera is
// stopped with no frame (the cameras of the fixtures are stopped and stopped, live and live, or starting and starting).
std::vector<std::string> AbsentAliasesOf(const std::vector<WpdAgentCameraStatus>& cameras) {
    std::vector<std::string> absent;
    const bool running = std::ranges::any_of(cameras, [](const WpdAgentCameraStatus& camera) {
        return camera.state == WpdAgentCameraState::Starting || camera.state == WpdAgentCameraState::Live ||
            camera.state == WpdAgentCameraState::Stopping;
    });
    if (!running) return absent;
    for (const auto& camera : cameras) {
        if (camera.state == WpdAgentCameraState::Stopped && camera.frame_count == 0U && !camera.frame_age_ms.has_value() &&
            camera.failure_text.empty())
            absent.push_back(camera.alias);
    }
    return absent;
}

Stage2View StageTwoViewOf(const WpdAgentV3StatePayload& fixture) {
    Stage2View view;
    view.state.cameras = fixture.cameras;
    view.absent = AbsentAliasesOf(fixture.cameras);
    for (std::size_t index = 0; index < kWpdAgentV2Presses.size(); ++index) {
        const auto& row = fixture.presses.at(index);
        view.state.presses.push_back({kWpdAgentV2Presses[index], row.allowed, row.reason});
    }
    view.state.composite = fixture.composite;
    for (const auto& level : fixture.level) view.state.level.push_back({level.alias, level.position, level.mark, level.text});
    view.state.step_cameras = fixture.step_cameras;
    if (fixture.placement.source != WpdAgentV3PlacementSource::None) {
        LivePlacementView placement;
        switch (fixture.placement.source) {
        case WpdAgentV3PlacementSource::FixedCondition: placement.source = LivePlacementSource::fixed_condition; break;
        case WpdAgentV3PlacementSource::Manual: placement.source = LivePlacementSource::manual; break;
        case WpdAgentV3PlacementSource::AutoStart: placement.source = LivePlacementSource::auto_start; break;
        case WpdAgentV3PlacementSource::AutoButton: placement.source = LivePlacementSource::auto_button; break;
        default: placement.source = LivePlacementSource::after_capture; break;
        }
        placement.serial = fixture.placement.serial;
        view.placement = placement;
    }
    return view;
}

// The stage 2 under the session: it answers with the view it is given and takes the presses the session sends to it.
class FixtureStage2 final {
public:
    explicit FixtureStage2(Stage2View& view) : view_(view) {}
    std::vector<std::string> RegisteredAliases() { return kAliases; }
    // The cameras that the search at the start of Live View did not find (#460): the view's own word. Empty for every fixture of two cameras,
    // so that the session judges them as it does with a stage 2 that has no such word.
    [[nodiscard]] std::vector<std::string> AbsentAliases() const { return view_.absent; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() {
        return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}, {WpdAgentV2StepSize::Pixel, "1 px"}};
    }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() { return view_.state; }
    bool Press(const WpdAgentV2Request& request) {
        return request.press == WpdAgentV2Press::StopLive || request.press == WpdAgentV2Press::StartLive;
    }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string&) {
        return WpdAgentV2Rejection::LiveViewFrameUnavailable;
    }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() {
        return WpdAgentV2Rejection::CompositeFrameUnavailable;
    }
    void Tick() {}
    void RequestStop() {}
    void StopAndClose() {}
    // The view of the position machine: the fixture's source and serial, with the mark that the session set or took off.
    [[nodiscard]] std::optional<LivePlacementView> PlacementView() const {
        auto placement = view_.placement;
        if (placement) placement->result_closed = view_.result_closed;
        return placement;
    }
    void MarkPlacementResultClosed() { view_.result_closed = true; }
    void ClearPlacementResultClosed() { view_.result_closed = false; }

private:
    Stage2View& view_;
};

using Session = WpdCameraAgentV3Session<FixtureStage2>;
using Dispatcher = WpdCameraAgentV3Dispatcher<Session>;

// ---- the comparison ----

std::size_t compared_texts = 0;
std::size_t undecided_focus_rows = 0;
std::size_t unmeasured_tilts = 0;

struct SkipFields {
    bool focus_rows{};
    bool photo_tilt{};
};

class Agreement {
public:
    explicit Agreement(std::string fixture) : fixture_(std::move(fixture)) {}

    void Text(const std::string& field, std::string_view actual, std::string_view expected) {
        ++compared_texts;
        if (actual != expected) {
            Fail(field, "the session wrote \"" + std::string(actual) + "\", the fixture has \"" + std::string(expected) + "\"");
        }
    }
    template<class T>
    void Same(const std::string& field, const T& actual, const T& expected) {
        if (!(actual == expected)) Fail(field, "differs from the fixture");
    }
    void Rows(const std::string& field, const std::vector<WpdAgentV3Row>& actual, const std::vector<WpdAgentV3Row>& expected) {
        Same(field + " count", actual.size(), expected.size());
        for (std::size_t index = 0; index < actual.size(); ++index) {
            const auto at = field + "[" + std::to_string(index) + "]";
            Text(at + ".kind", actual[index].kind, expected[index].kind);
            Text(at + ".text", actual[index].text, expected[index].text);
        }
    }
    void PressRow(const std::string& field, const WpdAgentV3PressStatus& actual, const WpdAgentV3PressStatus& expected) {
        Same(field + ".press", actual.press, expected.press);
        Same(field + ".allowed", actual.allowed, expected.allowed);
        Text(field + ".reason", actual.reason, expected.reason);
    }
    void Confirm(const std::string& field, const WpdAgentV3Confirm& actual, const WpdAgentV3Confirm& expected) {
        Text(field + ".text", actual.text, expected.text);
        Text(field + ".accept", actual.accept, expected.accept);
        Text(field + ".cancel", actual.cancel, expected.cancel);
    }
    [[noreturn]] void Fail(const std::string& field, const std::string& what) const {
        throw std::runtime_error(fixture_ + ": " + field + ": " + what);
    }

private:
    std::string fixture_;
};

void CompareResult(Agreement& agree, const WpdAgentV3Result& actual, const WpdAgentV3Result& expected) {
    // The run id is made by the session at the press; the fake job hands it back.
    agree.Same("capture.result.kind", actual.kind, expected.kind);
    agree.Same("capture.result.cameraSide", actual.camera_side, expected.camera_side);
    agree.Rows("capture.result.rows", actual.rows, expected.rows);
    agree.Same("capture.result.choices", actual.choices, expected.choices);
    agree.Same("capture.result.warnings count", actual.warnings.size(), expected.warnings.size());
    for (std::size_t index = 0; index < actual.warnings.size(); ++index) {
        const auto at = "capture.result.warnings[" + std::to_string(index) + "]";
        agree.Same(at + ".code", actual.warnings[index].code, expected.warnings[index].code);
        agree.Text(at + ".text", actual.warnings[index].text, expected.warnings[index].text);
    }
    const auto& record = actual.record;
    const auto& other = expected.record;
    agree.Same("capture.result.record.decision", record.decision, other.decision);
    agree.Same("capture.result.record.gate", record.gate.has_value(), other.gate.has_value());
    if (record.gate) {
        agree.Same("capture.result.record.gate.maxPx", record.gate->max_px, other.gate->max_px);
        agree.Same("capture.result.record.gate.linePx", record.gate->line_px, other.gate->line_px);
    }
    agree.Same("capture.result.record.tolerance", record.tolerance.has_value(), other.tolerance.has_value());
    if (record.tolerance) {
        agree.Same("capture.result.record.tolerance.px", record.tolerance->px, other.tolerance->px);
        agree.Same("capture.result.record.tolerance.source", record.tolerance->source, other.tolerance->source);
    }
    agree.Same("capture.result.record.lastResort", record.last_resort, other.last_resort);
    agree.Same("capture.result.record.photoCorrection", record.photo_correction, other.photo_correction);
    agree.Same("capture.result.record.pastDeadline", record.past_deadline, other.past_deadline);
    agree.Same("capture.result.record.overLine", record.over_line, other.over_line);
    agree.Same("capture.result.images count", actual.images.size(), expected.images.size());
    for (std::size_t index = 0; index < actual.images.size(); ++index) {
        const auto at = "capture.result.images[" + std::to_string(index) + "]";
        agree.Same(at + ".role", actual.images[index].role, expected.images[index].role);
        agree.Same(at + ".cameraAlias", actual.images[index].camera_alias, expected.images[index].camera_alias);
        agree.Same(at + ".sha256", actual.images[index].sha256, expected.images[index].sha256);
        agree.Same(at + ".bytes", actual.images[index].bytes, expected.images[index].bytes);
    }
    agree.Same("capture.result.seamColumn", actual.seam_column, expected.seam_column);
    // The version of a composite remade from the saved photos (#445): there only from version 2 on.
    agree.Same("capture.result.revision", actual.revision, expected.revision);
}

void CompareState(const std::string& name, const WpdAgentV3StatePayload& actual, const WpdAgentV3StatePayload& expected) {
    const SkipFields skip{Listed(kUndecidedLiveFocusRows, name), Listed(kMeasuredTilt, name)};
    Agreement agree(name);

    agree.Same("cameras count", actual.cameras.size(), expected.cameras.size());
    for (std::size_t index = 0; index < actual.cameras.size(); ++index) {
        const auto at = "cameras[" + std::to_string(index) + "]";
        agree.Same(at + ".alias", actual.cameras[index].alias, expected.cameras[index].alias);
        agree.Same(at + ".state", actual.cameras[index].state, expected.cameras[index].state);
        agree.Same(at + ".frameCount", actual.cameras[index].frame_count, expected.cameras[index].frame_count);
        agree.Same(at + ".frameAgeMs", actual.cameras[index].frame_age_ms, expected.cameras[index].frame_age_ms);
        agree.Text(at + ".failureText", actual.cameras[index].failure_text, expected.cameras[index].failure_text);
    }

    agree.Same("presses count", actual.presses.size(), expected.presses.size());
    for (std::size_t index = 0; index < actual.presses.size(); ++index) {
        agree.PressRow("presses[" + std::string(WpdAgentV3PressName(expected.presses[index].press)) + "]",
            actual.presses[index], expected.presses[index]);
    }

    agree.Same("focus count", actual.focus.size(), expected.focus.size());
    for (std::size_t index = 0; index < actual.focus.size(); ++index) {
        const auto at = "focus[" + std::to_string(index) + "]";
        agree.Same(at + ".alias", actual.focus[index].alias, expected.focus[index].alias);
        if (skip.focus_rows) {
            ++undecided_focus_rows;
            continue;
        }
        agree.PressRow(at + ".autoFocus", actual.focus[index].auto_focus, expected.focus[index].auto_focus);
        agree.PressRow(at + ".near", actual.focus[index].focus_near, expected.focus[index].focus_near);
        agree.PressRow(at + ".far", actual.focus[index].focus_far, expected.focus[index].focus_far);
        agree.Same(at + ".status", actual.focus[index].status, expected.focus[index].status);
        agree.Text(at + ".text", actual.focus[index].text, expected.focus[index].text);
    }

    agree.Same("composite.status", actual.composite.status, expected.composite.status);
    agree.Same("composite.unconfirmed", actual.composite.unconfirmed, expected.composite.unconfirmed);
    agree.Same("composite.frameNumber", actual.composite.frame_number, expected.composite.frame_number);
    agree.Rows("composite.rows", actual.composite.rows, expected.composite.rows);
    agree.Same("placement.source", actual.placement.source, expected.placement.source);
    agree.Same("placement.serial", actual.placement.serial, expected.placement.serial);

    agree.Same("level count", actual.level.size(), expected.level.size());
    for (std::size_t index = 0; index < actual.level.size(); ++index) {
        const auto at = "level[" + std::to_string(index) + "]";
        const auto& level = actual.level[index];
        const auto& other = expected.level[index];
        agree.Same(at + ".alias", level.alias, other.alias);
        agree.Text(at + ".position", level.position, other.position);
        agree.Same(at + ".mark", level.mark, other.mark);
        agree.Text(at + ".text", level.text, other.text);
        if (skip.photo_tilt) {
            ++unmeasured_tilts;
            continue;
        }
        agree.Same(at + ".photoTilt.state", level.photo_tilt.state, other.photo_tilt.state);
        agree.Same(at + ".photoTilt.figure", level.photo_tilt.figure, other.photo_tilt.figure);
        agree.Same(at + ".photoTilt.old", level.photo_tilt.old, other.photo_tilt.old);
        agree.Same(at + ".photoTilt.text", level.photo_tilt.text, other.photo_tilt.text);
    }
    agree.Same("stepPosition count", actual.step_cameras.size(), expected.step_cameras.size());
    for (std::size_t index = 0; index < actual.step_cameras.size(); ++index) {
        agree.Same("stepPosition.cameras.alias", actual.step_cameras[index].alias, expected.step_cameras[index].alias);
        agree.Text("stepPosition.cameras.text", actual.step_cameras[index].text, expected.step_cameras[index].text);
    }

    agree.Same("capture.status", actual.capture.status, expected.capture.status);
    agree.Rows("capture.rows", actual.capture.rows, expected.capture.rows);
    agree.Same("capture.allowed.allowed", actual.capture.allowed.allowed, expected.capture.allowed.allowed);
    agree.Same("capture.allowed.code", actual.capture.allowed.code, expected.capture.allowed.code);
    agree.Text("capture.allowed.reason", actual.capture.allowed.reason, expected.capture.allowed.reason);
    agree.Same("capture.result", actual.capture.result.has_value(), expected.capture.result.has_value());
    if (actual.capture.result) CompareResult(agree, *actual.capture.result, *expected.capture.result);

    agree.Same("holdsReadable", actual.holds_readable, expected.holds_readable);
    agree.Same("holds count", actual.holds.size(), expected.holds.size());
    for (std::size_t index = 0; index < actual.holds.size(); ++index) {
        const auto at = "holds[" + std::to_string(index) + "]";
        const auto& hold = actual.holds[index];
        const auto& other = expected.holds[index];
        // The serial is random in the session; the pipe only needs one that is not 0.
        agree.Same(at + ".holdSerial is set", hold.hold_serial != 0U, true);
        agree.Same(at + ".alias", hold.alias, other.alias);
        agree.Same(at + ".kind", hold.kind, other.kind);
        agree.Same(at + ".cause", hold.cause, other.cause);
        agree.Rows(at + ".rows", hold.rows, other.rows);
        agree.Rows(at + ".resultRows", hold.result_rows, other.result_rows);
        agree.Text(at + ".action", hold.action, other.action);
        agree.Confirm(at + ".confirm", hold.confirm, other.confirm);
    }

    agree.Same("settings.status", actual.settings.status, expected.settings.status);
    // The serial is random in the session: compared only for being 0 exactly when nothing was read.
    agree.Same("settings.settingsSerial is 0", actual.settings.settings_serial == 0U, expected.settings.settings_serial == 0U);
    agree.Rows("settings.rows", actual.settings.rows, expected.settings.rows);
    agree.Text("settings.action", actual.settings.action, expected.settings.action);
    agree.Confirm("settings.confirm", actual.settings.confirm, expected.settings.confirm);
}

// ---- the session over a test root ----

// All data is synthetic. ISO 100, 1/125 s and f/8 in the fixed order of the product's capture properties, with each property's
// encoded length.
WpdAgentCaptureSettingsValues SameSettings() {
    return {{{0}, {2}, {10, '7', 0, '3', 0, '6', 0, '0', 0, 'x', 0, '4', 0, '9', 0, '1', 0, '2', 0, 0, 0}, {1},
        {1, 0}, {0}, {100, 0}, {80, 0, 0, 0}, {32, 3}, {2, 0}, {2, 0}}};
}

// The second body of a pair that the capture refuses: ISO 200, and a Live View that is not off.
WpdAgentCaptureSettingsValues MismatchedSettings() {
    auto values = SameSettings();
    values[6] = {200, 0};
    values[0] = {1};
    return values;
}

class StepGate final {
public:
    void Open() {
        {
            std::lock_guard lock(mutex_);
            ++opened_;
        }
        changed_.notify_all();
    }
    bool Wait(int count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, std::chrono::seconds{5}, [&] { return opened_ >= count; });
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    int opened_{};
};

struct RigOptions {
    std::string digest{kRegistration};
    // The focus entrance of an Agent built with it, offering every action on both cameras.
    bool focus_offered{};
    // Runs the recording destination preparation until the gate opens.
    bool preparation{};
    // The Agent keeps Live View stopped for a result that offers a retake (#449): the host lets the capture restart Live, and the session
    // holds that one start for the person who puts the result away.
    bool hold_live_for_result{};
    // The worker of the capture does not let Live restart (as a capture past its deadline does not): the session keeps no start.
    bool capture_keeps_no_start{};
    // The clock of the Agent stands still, so the seconds of the liveStarting row are 0.
    bool fixed_clock{};
};

// What a fake capture does after its shutters: the holds it records and the result and settings it hands back.
struct CaptureEnd {
    std::vector<CaptureHoldSignals> signals;
    WpdAgentV3Result result;
    std::optional<std::array<WpdAgentCaptureSettingsValues, 2>> settings;
    // A settings write that is not confirmed rose while the capture ran (#458) and is still in force when the state is read. It is what
    // stops a capture whose registration is unchanged; the approval of the settings never does.
    bool write_hold{};
};

class Rig final {
public:
    explicit Rig(RigOptions options = {})
        : root_(records::TrustedRecordRoot::ForKnownFolder()), digest_(options.digest),
          capture_may_restart_(options.hold_live_for_result && !options.capture_keeps_no_start) {
        WpdAgentStage3Boundaries<FixtureStage2> boundaries{root_, [this] { return digest_; }};
        if (options.fixed_clock) {
            boundaries.clock = [] { return WpdAgentStillClock::time_point{} + std::chrono::hours{1}; };
        }
        // No write is unconfirmed until a capture says one rose (CaptureEnd::write_hold). A record that does not end with a newline is the
        // journal of a write that was not confirmed.
        boundaries.settings_write_hold = [this] {
            if (write_hold_.load()) return SettingsWriteHoldsCapture(std::optional<std::string_view>{"unconfirmed"}, true);
            return SettingsWriteHoldsCapture(std::nullopt, true);
        };
        boundaries.return_to_automatic = [](FixtureStage2&, std::uint32_t) { return true; };
        // The fixtures' rule of "自動調整": an estimate can be asked for exactly when the condition was read (the stage 2 view has a position
        // machine; state-capture-no-condition is the one fixture without it). The press is taken.
        boundaries.auto_adjust_available = [](FixtureStage2& stage) { return stage.PlacementView().has_value(); };
        boundaries.auto_adjust = [](FixtureStage2&, std::uint32_t) { return true; };
        boundaries.capture_ready = [](FixtureStage2&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.capture_closed = [this](FixtureStage2&) { return close_; };
        boundaries.freeze_capture = [this](FixtureStage2&, const records::RunId& id, const std::vector<std::string>&,
            std::string_view, WpdAgentStillClock::time_point, std::uint32_t) { return Job(id.Str()); };
        if (options.focus_offered) {
            boundaries.focus_view = [](FixtureStage2&, const std::string& alias) {
                WpdAgentV3FocusRow row;
                row.alias = alias;
                row.auto_focus = {Press::AutoFocus, true, {}};
                row.focus_near = {Press::FocusNear, true, {}};
                row.focus_far = {Press::FocusFar, true, {}};
                return row;
            };
            boundaries.reserve_focus = [](FixtureStage2&, const std::string&, Press) { return false; };
            boundaries.focus_busy = [](FixtureStage2&) { return false; };
        }
        if (options.hold_live_for_result) {
            boundaries.before_capture_restart = [] {};
            boundaries.hold_live_for_result = true;
        }
        if (options.preparation) {
            boundaries.prepare_recording_destination = [this](std::string_view, std::stop_token, WpdAgentStillClock::time_point) {
                (void)gate_.Wait(1);
                return RecordingDestinationPreparationPairResult{};
            };
        }
        session_.emplace(std::move(boundaries), view_);
        dispatcher_.emplace(*session_, 1, [] { return true; });
    }

    void Show(const std::string& fixture) {
        const bool result_closed = view_.result_closed;
        view_ = StageTwoViewOf(Fixture(fixture));
        view_.result_closed = result_closed;
    }

    WpdAgentV3StatePayload State() {
        WpdAgentV3Request request;
        request.request_id = "agreement-state";
        request.operation = WpdAgentV3Operation::State;
        const auto response = ParseWpdAgentV3Response(dispatcher_->Handle(BuildWpdAgentV3Request(request)),
            Expect::ForState(request.request_id, kAliases));
        Check(response.ok && response.response.success, "the dispatcher answers a valid state");
        return std::get<WpdAgentV3StatePayload>(response.response.payload);
    }

    WpdAgentV3Response SendPress(Press press, std::uint32_t serial = 0) {
        WpdAgentV3Request request;
        request.request_id = "agreement-press";
        request.operation = WpdAgentV3Operation::Press;
        request.press = press;
        const auto id = std::to_string(++sequence_);
        request.press_id = std::string(32 - id.size(), '0') + id;
        if (press == Press::ReleaseCameraHold) request.seen_hold_serial = serial;
        else if (press == Press::ApproveCaptureSettings) request.seen_settings_serial = serial;
        else if (press == Press::CapturePair || press == Press::ReturnToAutomatic || press == Press::StepPosition ||
            press == Press::AutoAdjust)
            request.seen_serial = serial;
        const auto received = ParseWpdAgentV3Response(dispatcher_->Handle(BuildWpdAgentV3Request(request)),
            Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
        Check(received.ok, "the dispatcher answers a valid press");
        return received.response;
    }

    // Compares the state the dispatcher answers now with the fixture, showing the fixture's stage 2 parts.
    void Agree(const std::string& fixture) {
        Show(fixture);
        CompareState(fixture, State(), Fixture(fixture));
        ++agreed_fixtures;
    }

    // The operator releases every hold the state lists (both sessions closed: the stopped view of state-initial).
    void ReleaseHolds() {
        Show("state-initial.response.json");
        for (int round = 0; round < 4; ++round) {
            const auto shown = State();
            if (shown.holds.empty()) return;
            Check(SendPress(Press::ReleaseCameraHold, shown.holds.front().hold_serial).success, "the operator releases a hold");
        }
        throw std::runtime_error("the holds did not go");
    }

    // The operator releases the power cycle hold of one camera (the view must have both sessions closed).
    void ReleasePowerCycle(const std::string& alias) {
        for (const auto& hold : State().holds) {
            if (hold.kind == WpdAgentV3HoldKind::PowerCycle && hold.alias == alias) {
                Check(SendPress(Press::ReleaseCameraHold, hold.hold_serial).success, "the operator releases the power cycle");
                return;
            }
        }
        throw std::runtime_error("no power cycle hold of " + alias);
    }

    void Observe(const WpdAgentCaptureSettingsValues& first, const WpdAgentCaptureSettingsValues& second) {
        session_->ObservePreflightSettings(digest_, first, second);
    }

    void Approve(const WpdAgentCaptureSettingsValues& values) {
        const auto record = WpdAgentCaptureApprovalRecord(digest_, values, values);
        records::WriteApprovedSettingsExclusive(root_, std::vector<unsigned char>(record.begin(), record.end()),
            std::chrono::steady_clock::now() + std::chrono::seconds{5});
        Observe(values, values);
    }

    // Writes hold records as the Agent writes them, before the session first reads them.
    void WriteRecords(std::string_view registered, const std::vector<std::pair<records::HoldFileKind, std::string>>& marks,
        bool unreadable_mark = false) {
        namespace hold = camera_hold_detail;
        const auto location = records::HoldsLocation::From(root_);
        records::CreateHoldsFolders(location);
        records::CreateHoldExclusive(location, records::HoldFileKind::registration, std::nullopt, hold::RegistrationBytes(registered));
        std::int32_t serial = 11;
        for (const auto& [kind, alias] : marks) {
            const auto bytes = unreadable_mark ? hold::Bytes("not a hold record")
                : hold::HoldBytes(alias, kind == records::HoldFileKind::power_cycle ? CameraHoldKind::power_cycle
                    : CameraHoldKind::card_check, serial++);
            records::CreateHoldExclusive(location, kind, hold::Name(alias), bytes);
        }
    }

    // A thing in the holds folder that the Agent did not write.
    void WriteUnknownRecord() {
        std::ofstream stray(root_.Path() / "holds" / "stray", std::ios::binary);
        stray << "unknown";
        Check(static_cast<bool>(stray), "the unknown record is written");
    }

    // The holds folder cannot be listed: its archive is a file.
    void BreakHoldsFolder() {
        const auto cleared = root_.Path() / "holds" / "cleared";
        fs::remove(cleared);
        std::ofstream file(cleared, std::ios::binary);
        file << "not a folder";
        Check(static_cast<bool>(file), "the archive is replaced by a file");
    }

    // A capture from the live view of state-live-ready to its end. The progress fixtures are compared on the way when asked.
    void Capture(CaptureEnd end, bool compare_progress) {
        end_ = std::move(end);
        Show("state-live-ready.response.json");
        close_ = WpdAgentCaptureCloseProgress::Waiting;
        Check(SendPress(Press::CapturePair, 0).success, "the capture is accepted");
        if (compare_progress) Agree("state-capture-stopping-live.response.json");
        close_ = WpdAgentCaptureCloseProgress::Closed;
        Await([&] { return State().capture.status == WpdAgentV3CaptureStatus::Capturing; }, "the shutters' worker starts");
        if (compare_progress) Agree("state-capture-capturing.response.json");
        gate_.Open();
        Await([&] { return State().capture.status == WpdAgentV3CaptureStatus::Composing; }, "the worker composes");
        if (compare_progress) Agree("state-capture-composing.response.json");
        gate_.Open();
        Await([&] { return State().capture.status == WpdAgentV3CaptureStatus::Ended; }, "the capture ends");
        Check(holds_recorded_.load(), "the capture's holds were recorded");
    }

    // A person puts the result on the screen away (#449): the press DismissResult with the run of the result that is shown, through the
    // dispatcher. The session then sends the start it kept and marks the position machine (#453).
    void PutResultAway() {
        const auto shown = State();
        Check(shown.capture.result.has_value(), "a result is shown before it is put away");
        WpdAgentV3Request request;
        request.request_id = "agreement-press";
        request.operation = WpdAgentV3Operation::Press;
        request.press = Press::DismissResult;
        const auto id = std::to_string(++sequence_);
        request.press_id = std::string(32 - id.size(), '0') + id;
        request.dismiss_run_id = shown.capture.result->run_id;
        const auto received = ParseWpdAgentV3Response(dispatcher_->Handle(BuildWpdAgentV3Request(request)),
            Expect::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
        Check(received.ok && received.response.success, "the put-away of the result is taken");
    }

    void StartPreparation() { Check(SendPress(Press::PrepareRecordingDestination).success, "the preparation starts"); }
    void FinishPreparation() {
        gate_.Open();
        Await([&] { return session_->RecordingDestinationPreparation().status ==
            WpdAgentV3RecordingDestinationPreparationStatus::Finished; }, "the preparation ends");
    }

    std::size_t agreed_fixtures{};

private:
    template<class Ready>
    void Await(Ready ready, const char* what) {
        for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{5}; !ready();) {
            Check(std::chrono::steady_clock::now() < end, std::string("timed out: ") + what);
            dispatcher_->Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
    }

    std::optional<WpdAgentStillCaptureJob> Job(std::string run) {
        WpdAgentStillCaptureJob job;
        job.run = [this, run](CameraHoldSession& holds, WpdAgentStillCaptureControl& control) {
            (void)gate_.Wait(1);
            control.stage.store(WpdAgentV3CaptureStatus::Composing);
            (void)gate_.Wait(2);
            bool recorded = true;
            if (!end_.signals.empty()) {
                const auto signals = end_.signals;
                recorded = RunHeldPairCapture(holds, records::HoldsLocation::From(root_), kAliases, digest_,
                    [signals] { return signals; }) == HeldPairCaptureResult::completed;
            }
            holds_recorded_.store(recorded);
            write_hold_.store(end_.write_hold);
            WpdAgentStillCaptureCompletion completion;
            completion.result = end_.result;
            completion.result.run_id = run;
            completion.may_restart = capture_may_restart_;
            if (end_.settings) completion.settings = WpdAgentStillSettingsObservation{digest_, *end_.settings};
            return completion;
        };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        return job;
    }

    Sandbox sandbox_;
    records::TrustedRecordRoot root_;
    std::string digest_;
    // What the worker of the fake capture says about a restart of Live (the product: a complete camera side, no hold and no stop).
    bool capture_may_restart_{};
    Stage2View view_;
    WpdAgentCaptureCloseProgress close_{WpdAgentCaptureCloseProgress::Waiting};
    StepGate gate_;
    CaptureEnd end_;
    std::atomic<bool> holds_recorded_{false};
    std::atomic<bool> write_hold_{false};
    unsigned sequence_{};
    std::optional<Session> session_;
    std::optional<Dispatcher> dispatcher_;
};

std::size_t agreed = 0;

// ---- the fixtures, one by one ----

// A body whose shutter was sent, whose original was published and whose notices were read to the end: its mark is cleared.
CaptureHoldSignals ConfirmedBody(std::string alias) {
    CaptureHoldSignals body;
    body.alias = std::move(alias);
    body.original_published_and_verified = true;
    body.notification_read_complete = true;
    return body;
}

void AgreeFreshAgents() {
    {
        Rig rig;
        rig.Agree("state-hold-records-missing.response.json");
        agreed += rig.agreed_fixtures;
    }
    {
        Rig rig;
        rig.ReleaseHolds();
        rig.Agree("state-initial.response.json");
        rig.BreakHoldsFolder();
        rig.Agree("state-holds-unreadable.response.json");
        agreed += rig.agreed_fixtures;
    }
    {
        // The marks of a capture of an earlier run, read by a new Agent: no outcome of this run was confirmed.
        Rig rig;
        rig.WriteRecords(kRegistration, {{records::HoldFileKind::power_cycle, "CAM-B"}, {records::HoldFileKind::card_check, "CAM-B"}});
        rig.Agree("state-hold-same-camera.response.json");
        agreed += rig.agreed_fixtures;
    }
    {
        Rig rig;
        rig.WriteRecords(kRegistration, {{records::HoldFileKind::power_cycle, "CAM-B"}});
        rig.WriteUnknownRecord();
        rig.Agree("state-hold-unknown-record.response.json");
        agreed += rig.agreed_fixtures;
    }
    {
        Rig rig;
        rig.WriteRecords(kRegistration, {{records::HoldFileKind::power_cycle, "CAM-B"}}, true);
        rig.Agree("state-hold-record-unreadable.response.json");
        agreed += rig.agreed_fixtures;
    }
    {
        // The cameras were registered again: the marks name the registration before.
        RigOptions options;
        options.digest = kNewRegistration;
        Rig rig(options);
        rig.WriteRecords(kRegistration, {{records::HoldFileKind::power_cycle, "CAM-B"}});
        rig.Agree("state-hold-registration-changed.response.json");
        agreed += rig.agreed_fixtures;
    }
}

void AgreeLive() {
    {
        Rig rig;
        rig.ReleaseHolds();
        rig.Agree("state-live.response.json");
        rig.Observe(SameSettings(), SameSettings());
        rig.Agree("state-live-settings-pending.response.json");
        rig.Approve(SameSettings());
        rig.Agree("state-live-manual.response.json");
        // The same state with the row that says the scale of a position set by hand (R-1 of #456): its composite.rows are the sample's own.
        rig.Agree("state-live-pixel-scale.response.json");
        agreed += rig.agreed_fixtures;
    }
    {
        RigOptions options;
        options.focus_offered = true;
        Rig rig(options);
        rig.ReleaseHolds();
        rig.Approve(SameSettings());
        rig.Agree("state-live-ready.response.json");
        // The same live after the estimate button: the stage 2 view says the position came from it (auto-button, serial 1).
        rig.Agree("state-live-auto-adjusted.response.json");
        agreed += rig.agreed_fixtures;
    }
    {
        // The Live View runs with one body of the registered two (#460): the stage 2 view says one camera is live and the other is stopped
        // with no frame, no frame age and no failure sentence, and the session says the camera is absent (FixtureStage2::AbsentAliases).
        // Everything the session decides is compared: the presses that need both bodies and capture.allowed (the sentence of one body and
        // compositeNotReady), the focus rows of the body that was not found, and the cameraMissing row of capture.rows. The rig is the one of
        // state-live-ready: an Agent with the focus entrance, whose approved settings are the same on both bodies.
        RigOptions options;
        options.focus_offered = true;
        Rig rig(options);
        rig.ReleaseHolds();
        rig.Approve(SameSettings());
        rig.Agree("state-live-one-camera-a.response.json");
        rig.Agree("state-live-one-camera-b.response.json");
        agreed += rig.agreed_fixtures;
    }
    {
        // A start of Live View is on its way (#453): the stage 2 view says that both cameras are starting, and the session adds the
        // liveStarting row to capture.rows with the seconds of its own clock. The clock stands still, so the row says 0 seconds.
        RigOptions options;
        options.fixed_clock = true;
        Rig rig(options);
        rig.ReleaseHolds();
        const auto starting = Fixture("state-live-starting.response.json");
        Check(std::ranges::all_of(starting.cameras, [](const auto& camera) { return camera.state == WpdAgentCameraState::Starting; }) &&
                starting.capture.rows.size() == 1U && starting.capture.rows.front().kind == text::kLiveStartingRowKind &&
                starting.capture.rows.front().text == text::LiveStartingRowText(text::LiveElapsedText(0.0)),
            "state-live-starting: both cameras are starting and the one row of capture.rows is the liveStarting row of 0 seconds");
        rig.Agree("state-live-starting.response.json");
        agreed += rig.agreed_fixtures;
    }
}

struct CaptureCase {
    const char* fixture;
    std::vector<CaptureHoldSignals> signals;
    bool approve{true};
    std::optional<std::array<WpdAgentCaptureSettingsValues, 2>> settings{std::array{SameSettings(), SameSettings()}};
    // The power cycle holds the operator releases after the end, before the state is compared.
    std::vector<std::string> released;
    // The Agent keeps Live View stopped for the result (#449): the last row of the state's result is the liveHeld row the session adds.
    bool hold_live{};
    // With hold_live: the capture lets no start of Live View be kept (#453), so the last row of the state's result is the liveStopped
    // row instead.
    bool no_start_kept{};
    // With hold_live: the result is put away before the state is compared (#453). The kept start is sent, the session marks the position
    // machine and adds the drawingSwap row to capture.rows. The Agent is one built with the focus entrance, so that the focus rows of the
    // live cameras are decided.
    bool put_away{};
    // The capture was stopped before its shutters by a settings write that is not confirmed (#458), and the write is still unconfirmed when
    // the state is read: the result says so in its settings row and no row of it speaks of the approval.
    bool write_hold{};
};

bool HasRowOfKind(const std::vector<WpdAgentV3Row>& rows, std::string_view kind) {
    return std::ranges::any_of(rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; });
}

void AgreeCaptures() {
    CaptureHoldSignals unread;
    unread.alias = "CAM-B";
    unread.original_published_and_verified = true;
    CaptureHoldSignals uncertain = unread;
    uncertain.notification_read_complete = true;
    uncertain.shutter_uncertain = true;
    CaptureHoldSignals import_incomplete = ConfirmedBody("CAM-B");
    import_incomplete.authorized_import_incomplete = true;
    auto card_a = ConfirmedBody("CAM-A");
    card_a.card_image = true;
    auto card_b = ConfirmedBody("CAM-B");
    card_b.card_image = true;
    const std::vector<CaptureHoldSignals> cleared{ConfirmedBody("CAM-A"), ConfirmedBody("CAM-B")};

    const std::vector<CaptureCase> cases{
        {"state-capture-composite.response.json", cleared},
        // A composite remade from the saved photos (#445): the session passes the result's version and its row on as they came.
        {"state-capture-composite-revision.response.json", cleared},
        {"state-capture-composite-unmeasured.response.json", cleared},
        {"state-capture-composite-warning.response.json", cleared},
        {"state-capture-corrected.response.json", cleared},
        {"state-capture-kept-by-hand.response.json", cleared},
        {"state-capture-no-condition.response.json", cleared},
        {"state-capture-originals-only.response.json", cleared},
        {"state-capture-deadline.response.json", cleared},
        {"state-capture-failed.response.json", cleared},
        // A capture stopped by a settings write that is not confirmed (#458). The approval is not what stops it: the settings it read are
        // not approved and the state says so (the notice of the settings, ApproveCaptureSettings allowed), and the result says the write.
        // The stage 2 part is the fixture's: the cameras are stopped (no start of Live View was sent after the stop), so the capture row of
        // the state says liveNotRunning although the write is still unconfirmed (settingsWriteHold is said only for a pair that is live).
        {"state-capture-stopped-settings.response.json", cleared, false, std::array{SameSettings(), SameSettings()}, {}, false, false, false,
            true},
        {"state-capture-stopped-settings-mismatch.response.json", cleared, false, std::array{SameSettings(), MismatchedSettings()}},
        {"state-capture-composite-held.response.json", {ConfirmedBody("CAM-A"), unread}},
        {"state-hold-power-cycle.response.json", {ConfirmedBody("CAM-A"), uncertain}},
        {"state-hold-both.response.json", {card_a, import_incomplete}, true, std::array{SameSettings(), SameSettings()}, {"CAM-A"}},
        {"state-hold-card-check.response.json", {ConfirmedBody("CAM-A"), card_b}, true, std::array{SameSettings(), SameSettings()}, {"CAM-B"}},
        // A result on the screen while the Agent keeps the live stopped for it (#449): the cameras are stopped and the session adds the
        // liveHeld row to the state's copy of the result.
        {"state-capture-composite-live-held.response.json", cleared, true, std::array{SameSettings(), SameSettings()}, {}, true},
        // A result of a capture past its deadline in an Agent that keeps the live for a result (#453): the capture lets no start be kept,
        // the cameras are stopped and StartLive is allowed, so the session adds the liveStopped row to the state's copy of the result.
        {"state-capture-composite-live-stopped.response.json", cleared, true, std::array{SameSettings(), SameSettings()}, {}, true, true},
        // The result of a pair capture was put away (#453): the start that was kept is sent (the view shows the cameras live again), the
        // result stays in the state, and the session adds the drawingSwap row to capture.rows from the mark of the position machine.
        {"state-capture-drawing-swap.response.json", cleared, true, std::array{SameSettings(), SameSettings()}, {}, true, false, true},
    };
    bool first = true;
    for (const auto& item : cases) {
        RigOptions options;
        options.hold_live_for_result = item.hold_live;
        options.capture_keeps_no_start = item.no_start_kept;
        options.focus_offered = item.put_away;
        Rig rig(options);
        rig.ReleaseHolds();
        if (item.approve) rig.Approve(SameSettings());
        const auto ended = Fixture(item.fixture);
        Check(ended.capture.result.has_value(), std::string(item.fixture) + ": the fixture has a result");
        // The row that says the live is held, or that it stays stopped, is the session's own: the capture hands its result back without
        // it. A result that was put away has neither (the kept start was sent).
        auto result = *ended.capture.result;
        if (item.hold_live && !item.put_away) {
            const auto kind = item.no_start_kept ? text::kLiveStoppedRowKind : text::kLiveHeldRowKind;
            const auto sentence = item.no_start_kept ? text::kLiveStoppedRowText : text::kLiveHeldRowText;
            Check(!result.rows.empty() && result.rows.back().kind == kind && result.rows.back().text == sentence,
                std::string(item.fixture) + ": the last row of the result is the " + std::string(kind) + " row");
            result.rows.pop_back();
        }
        Check(!HasRowOfKind(result.rows, text::kLiveHeldRowKind) && !HasRowOfKind(result.rows, text::kLiveStoppedRowKind),
            std::string(item.fixture) + ": the result that the capture hands back has no row of the live view");
        if (item.put_away) {
            Check(ended.capture.rows.size() == 1U && ended.capture.rows.front().kind == text::kDrawingSwapRowKind &&
                    ended.capture.rows.front().text == text::kDrawingSwapRowText,
                std::string(item.fixture) + ": the one row of capture.rows is the drawingSwap row");
        }
        if (item.write_hold) {
            // The sentence of a capture stopped for a settings write is the table's: the row of the result and the row of the settings, and
            // neither the row of unapproved settings nor a sentence about the approval.
            const auto expected = text::DescribeResult(text::ResultReason::RegistrationOrWriteHold);
            bool same = result.rows.size() == expected.size();
            for (std::size_t index = 0; same && index < expected.size(); ++index)
                same = result.rows[index].kind == expected[index].kind && result.rows[index].text == expected[index].text;
            Check(same, std::string(item.fixture) + ": the rows of the result are the rows of a stop for a settings write");
            Check(!HasRowOfKind(result.rows, text::kSettingsUnapprovedRowKind) && ended.settings.status == WpdAgentV3SettingsStatus::NotApproved,
                std::string(item.fixture) + ": the capture was not stopped for the approval, which the state still says is missing");
        }
        rig.Capture({item.signals, std::move(result), item.settings, item.write_hold}, first);
        if (!item.released.empty()) {
            rig.Show(item.fixture);
            for (const auto& alias : item.released) rig.ReleasePowerCycle(alias);
        }
        if (item.put_away) {
            // Before the put-away the position machine has no mark: the session says no drawingSwap row for the same view.
            rig.Show(item.fixture);
            Check(!HasRowOfKind(rig.State().capture.rows, text::kDrawingSwapRowKind),
                std::string(item.fixture) + ": no drawingSwap row before the result is put away");
            rig.PutResultAway();
        }
        rig.Agree(item.fixture);
        agreed += rig.agreed_fixtures;
        first = false;
    }
}

// No fixture has a recording destination preparation: its sentences are compared with the table.
void AgreePreparation() {
    RigOptions options;
    options.preparation = true;
    Rig rig(options);
    rig.ReleaseHolds();
    rig.StartPreparation();
    const auto state = rig.State();
    const auto reason = text::DescribePreparationBlock(text::PreparationBlock::Running);
    Agreement agree("recording destination preparation");
    for (const auto& press : state.presses) {
        if (press.press == Press::CapturePair) continue;
        agree.Same("presses allowed", press.allowed, false);
        agree.Text("presses[" + std::string(WpdAgentV3PressName(press.press)) + "].reason", press.reason, reason);
    }
    for (const auto& row : state.focus) {
        for (const auto* action : {&row.auto_focus, &row.focus_near, &row.focus_far}) {
            agree.Same("focus allowed", action->allowed, false);
            agree.Text("focus[" + row.alias + "].reason", action->reason, reason);
        }
    }
    rig.FinishPreparation();
}

// Every state fixture of the folder is one of the fixtures compared above.
void CheckEveryFixtureCompared() {
    std::size_t fixtures_in_folder = 0;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("state-") && name.ends_with(".response.json")) ++fixtures_in_folder;
    }
    // The three progress fixtures are compared once, on the way of the first capture.
    Check(agreed == fixtures_in_folder, "every state fixture is compared with the session's state (" + std::to_string(agreed) +
        " of " + std::to_string(fixtures_in_folder) + ")");
}

} // namespace

int main(int argc, char** argv) {
    try {
        Check(argc == 2, "expected the folder of the v3 fixtures");
        fixtures = argv[1];
        AgreeFreshAgents();
        AgreeLive();
        AgreeCaptures();
        AgreePreparation();
        CheckEveryFixtureCompared();
        Check(undecided_focus_rows == kUndecidedLiveFocusRows.size() * kAliases.size(), "every undecided focus fixture was reached");
        Check(unmeasured_tilts == kMeasuredTilt.size() * kAliases.size(), "every measured tilt fixture was reached");
        std::cout << "Compared " << compared_texts << " sentences of " << agreed << " state fixtures with the session's state; not compared: "
                  << undecided_focus_rows << " live focus rows that the state does not decide, " << unmeasured_tilts
                  << " tilts against the mat, the serials of holds and settings and the run ids\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 fixture agreement: " << error.what() << '\n';
        return 1;
    }
}
