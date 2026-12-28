#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "a0/phase0/experimental/wpd_product_live_loan.hpp"
#include "record_root_test_seam.hpp"
#include "rig_turn_cases.hpp"
#include "wpd_still_fake.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
namespace m2 = a0::m2::experimental;
namespace synthetic = a0::phase0::experimental::pair_synthetic;
using namespace a0::phase0::experimental;

struct FactoryStage {
    enum class StillCloseProgress { waiting, closed, failed };
    struct View {
        std::array<std::wstring, 2> ids;
        AgentCondition condition;
        std::shared_ptr<const FixedPreviewPlan> drawn;
        std::optional<LivePlacementGrant> grant;
        std::shared_ptr<LiveRegistrationRuntime> runtime;
        unsigned unentered_presses{};
        // Which registered bodies were found when Live View started (#460); every body here.
        std::array<bool, 2> present{true, true};
    };
    bool CanFreezeStillView() { return false; }
    bool BeginStillClose() { return false; }
    StillCloseProgress PollStillClose() { return StillCloseProgress::failed; }
    std::optional<View> FreezeStillView(std::uint32_t) { return std::nullopt; }
    bool ReturnToAutomatic(std::uint32_t) { return false; }
    bool EstimateConnected() const { return false; }
    bool EstimateAvailable() const { return false; }
    bool AskEstimate(std::uint32_t) { return false; }
    void EndStillClose() {}
};

// Exercise the native factory's compile contract without taking a real lease,
// opening a native device, or requiring any body in this test process.
[[maybe_unused]] WpdAgentStage3Boundaries<FactoryStage> CompileNativeFactory(
    const records::TrustedRecordRoot& root, const a0::phase0::HardwareProcessLease& lease) {
    struct Registration {
        std::string map_sha256;
        std::array<std::string, 2> identities;
    };
    WpdAgentProductStillHost host{lease, WpdAgentStillClock::now(), [] { return false; },
        [](IPortableDevice*) { return std::string{}; }, [](std::string_view) {}};
    return MakeWpdAgentProductStillBoundaries<FactoryStage>(root, std::move(host),
        [] { return std::optional<Registration>{}; });
}

void Check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

class CaptureSandbox {
public:
    CaptureSandbox() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto now = WpdAgentStillClock::now().time_since_epoch().count();
        path_ = parent_ / ("a0-v3-capture-" + std::to_string(now));
        Check(fs::create_directory(path_), "capture test folder is exclusive");
        records::test_seam::SetKnownFolderBase(path_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }
    ~CaptureSandbox() {
        if (path_.parent_path() == parent_ && path_.filename().native().starts_with(L"a0-v3-capture-")) {
            std::error_code ignored;
            fs::remove_all(path_, ignored);
        }
    }
    [[nodiscard]] const fs::path& Path() const { return path_; }
private:
    fs::path parent_, path_;
};

// A stage 2 for the restart after a capture: Live runs, stops when asked, and starts again when asked. No camera.
struct RestartCounts {
    WpdAgentCameraState camera{WpdAgentCameraState::Stopped};
    bool start_allowed{true};
    unsigned starts{}, stops{}, restart_logs{};
    // The stage 1 session's block (a Live session that was not confirmed closed): read by a stage that can say it (AdjustStage).
    bool stage1_blocked{false};
    // The view of the position machine that AdjustStage gives (#453). Empty: the stage has no view, as before. The marks are what the
    // stage 3 session told it: the result of a pair capture was put away, and the mark taken off.
    std::optional<LivePlacementView> view;
    unsigned marks{}, mark_clears{};
    // Whether an estimate from the Live View can be asked for (the button 自動調整, #437); only AdjustRig gives the session the entrance.
    bool estimate_available{false};
    // The stage 2 session still ends the session before (its hand check or its lanes have not ended): it refuses StartLive (#457).
    bool session_ending{false};
};
class RestartStage final {
public:
    explicit RestartStage(RestartCounts& counts) : counts_(counts) {}
    std::vector<std::string> RegisteredAliases() { return {"CAM-A", "CAM-B"}; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}, {WpdAgentV2StepSize::Pixel, "1 px"}}; }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        WpdAgentV2StatePayload state;
        for (const auto* alias : {"CAM-A", "CAM-B"}) {
            WpdAgentCameraStatus camera;
            camera.alias = alias;
            camera.state = counts_.camera;
            state.cameras.push_back(camera);
            state.level.push_back({alias, "カメラ", WpdAgentV2LevelMark::None, "水準器"});
        }
        const bool running = counts_.camera == WpdAgentCameraState::Live;
        const bool start = counts_.start_allowed && !counts_.session_ending;
        const char* start_reason = counts_.session_ending ? "ライブを停止しています。終わるまでお待ちください" : "ライブを開始できません";
        state.presses = {{WpdAgentV2Press::StartLive, start, start ? "" : start_reason},
            {WpdAgentV2Press::StopLive, running, running ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, running, running ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.step_cameras = {{"CAM-B", "右の映像"}};
        return state;
    }
    // The same decision as the stage 2 session's (WpdCameraAgentV2Session::LiveStartWaitsForSessionEnd).
    bool LiveStartWaitsForSessionEnd() const { return counts_.session_ending; }
    bool Press(const WpdAgentV2Request& request) {
        if (request.press == WpdAgentV2Press::StopLive && counts_.camera == WpdAgentCameraState::Live) {
            ++counts_.stops;
            counts_.camera = WpdAgentCameraState::Stopping;
            counts_.start_allowed = false;
            return true;
        }
        if (request.press == WpdAgentV2Press::StartLive && counts_.start_allowed && !counts_.session_ending) {
            ++counts_.starts;
            counts_.camera = WpdAgentCameraState::Live;
            counts_.start_allowed = false;
            return true;
        }
        return false;
    }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string&) { return WpdAgentV2Rejection::LiveViewFrameUnavailable; }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() {
        return WpdAgentV2Rejection::CompositeFrameUnavailable;
    }
    void Tick() {
        if (counts_.camera == WpdAgentCameraState::Stopping) {
            counts_.camera = WpdAgentCameraState::Stopped;
            counts_.start_allowed = true;
        }
    }
    void RequestStop() {}
    void StopAndClose() {}

private:
    RestartCounts& counts_;
};

// The stage 2 session that ends the session before (its hand check or its lanes have not ended) refuses a StartLive: the stage 3 session says it in the
// row of the state and answers a press with liveRunning, and the restart after a capture is not sent and the host is not told of it (#457). Once the stage 2
// session has ended the session before, a person's StartLive is taken. (RestartStage says the wait through LiveStartWaitsForSessionEnd; the restart with
// no wait is every other scene that uses it, e.g. PhotoCorrectedCaptureRestartsLive.)
void RestartWaitsForTheSessionBefore() {
    const CaptureSandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    const std::string digest(64, 'a');
    RestartCounts counts;
    WpdAgentStage3Boundaries<RestartStage> boundaries{root, [digest] { return digest; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.capture_ready = [](RestartStage&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.before_capture_restart = [&counts] { ++counts.restart_logs; };
    // The product closes a capture by stage 1's state (PollStillClose), not by the row of StartLive, which the wait of stage 2 holds back.
    boundaries.capture_closed = [&counts](RestartStage&) {
        return counts.camera == WpdAgentCameraState::Stopped ? WpdAgentCaptureCloseProgress::Closed : WpdAgentCaptureCloseProgress::Waiting;
    };
    bool finished = false;
    boundaries.freeze_capture = [&](RestartStage&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) -> std::optional<WpdAgentStillCaptureJob> {
        WpdAgentStillCaptureJob job;
        job.run = [run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            WpdAgentStillCaptureCompletion completion;
            completion.result.run_id = run;
            completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
            completion.result.camera_side = WpdAgentV3CameraSide::Complete;
            completion.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
            completion.result.rows = {{"result", "原画像を保存しました"}};
            completion.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
            completion.may_restart = true;
            return completion;
        };
        job.finish = [&finished](const WpdAgentStillCaptureCompletion&) { finished = true; };
        return std::optional{std::move(job)};
    };
    WpdCameraAgentV3Session<RestartStage> session(boundaries, counts);
    const auto first = session.State();
    const auto* state = std::get_if<WpdAgentV3StatePayload>(&first);
    Check(state && state->holds.size() == 1, "the new root has its first hold");
    if (!state) return;
    const auto start_row = [](const WpdAgentV3StatePayload& payload) {
        return std::ranges::find_if(payload.presses, [](const auto& press) { return press.press == WpdAgentV3Press::StartLive; });
    };
    // The first hold is acknowledged while nothing ends.
    WpdAgentV3Request release;
    release.press = WpdAgentV3Press::ReleaseCameraHold;
    release.seen_hold_serial = state->holds.front().hold_serial;
    Check(!session.Press(release), "the synthetic root is acknowledged before the capture");
    // The session before is ending: the row of StartLive says the sentence of the stage 2 session, and a press is answered with liveRunning; nothing is sent.
    counts.session_ending = true;
    const auto waiting = session.State();
    const auto* waiting_state = std::get_if<WpdAgentV3StatePayload>(&waiting);
    Check(waiting_state != nullptr, "the state is read while stage 2 ends the session before");
    if (!waiting_state) return;
    const auto row = start_row(*waiting_state);
    Check(row != waiting_state->presses.end() && !row->allowed && row->reason == "ライブを停止しています。終わるまでお待ちください",
        "the row of StartLive says that the session before is ending");
    WpdAgentV3Request start;
    start.press = WpdAgentV3Press::StartLive;
    const auto refused = session.Press(start);
    Check(refused.has_value() && *refused == WpdAgentV3PressCode::LiveRunning && counts.starts == 0, "a StartLive that stage 2 refuses is answered with liveRunning and sends nothing");
    // A capture ends while the session before is still ending: the restart is not sent, and the host is not told that Live restarted.
    counts.camera = WpdAgentCameraState::Live;
    counts.start_allowed = false;
    WpdAgentV3Request capture;
    capture.press = WpdAgentV3Press::CapturePair;
    capture.seen_serial = 0;
    Check(!session.Press(capture) && counts.stops == 1, "the capture is taken and Live is stopped for it");
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{5}; !finished && WpdAgentStillClock::now() < end;) {
        session.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    Check(finished, "the capture's finish ran");
    for (int tick = 0; tick < 50; ++tick) {
        session.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    Check(counts.camera == WpdAgentCameraState::Stopped && counts.start_allowed, "Live stays stopped after the capture");
    Check(counts.starts == 0 && counts.restart_logs == 0, "the restart after the capture is not sent while stage 2 ends the session before, and the host is not told of it");
    // Stage 2 has ended the session before: the row allows StartLive, and a person's press starts Live once (the host is not told of a restart).
    counts.session_ending = false;
    const auto after = session.State();
    const auto* after_state = std::get_if<WpdAgentV3StatePayload>(&after);
    Check(after_state != nullptr, "the state is read after the wait");
    if (!after_state) return;
    const auto after_row = start_row(*after_state);
    Check(after_row != after_state->presses.end() && after_row->allowed, "the row of StartLive allows it once the session before has ended");
    const auto taken = session.Press(start);
    Check(!taken.has_value() && counts.starts == 1 && counts.restart_logs == 0 && counts.camera == WpdAgentCameraState::Live,
        "a person's StartLive is taken once");
}

// A capture whose verified record is at the level photo-corrected: the record's position is handed to the live view of the frozen session
// by the product's ApplyVerifiedReview (it waits to be drawn in the session after the capture), the capture's finish does not throw, and
// the stage 3 session starts Live again once. A position set by hand is not moved by such a record, and Live starts again as well.
void PhotoCorrectedCaptureRestartsLive() {
    const CaptureSandbox sandbox;
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto profile = synthetic::ReadText(fixture);
    Check(!profile.empty(), "the synthetic rig profile fixture is available");
    const auto settings = synthetic::MakeSettings(sandbox.Path() / "settings", synthetic::ProfileText(profile, false),
        m2::MountOrientation::normal, synthetic::TallRaster());
    const auto condition = ReadAgentCondition(settings.folder);
    Check(condition.Read(), "the product condition reader loaded the generated revision");
    const auto& loaded = *condition.source.loaded_v3;
    const auto make_runtime = [&](std::optional<LivePlacementMachine> carry) {
        LiveRegistrationRuntime::Config config;
        config.base_pose = loaded.condition.base_pose;
        config.condition_sha256 = condition.sha256;
        config.placement = std::move(carry);
        return std::make_shared<LiveRegistrationRuntime>(std::move(config), loaded.profile.parameters);
    };
    // The record of a capture that was given P (serial `given`) and remade its JPEG with a position corrected from the photos.
    const auto corrected_record = [&](std::uint64_t given) {
        m2::SavedFixedCompositeRegistration record;
        record.condition_sha256 = condition.sha256;
        auto pose = loaded.condition.base_pose;
        pose.tx_mm += 0.5;
        record.registration.level.level = m2::GeometryLevel::photo_corrected;
        record.registration.level.mapping = m2::RegisteredMapping{pose, m2::SurfacePlane{}, std::nullopt};
        m2::ConfirmedPosition position;
        position.mapping = m2::RegisteredMapping{loaded.condition.base_pose, m2::SurfacePlane{}, std::nullopt};
        position.serial = given;
        position.condition_sha256 = condition.sha256;
        record.registration.confirmed_position = position;
        record.registration.confirmed_check = m2::ConfirmedPositionCheck{false, 2.0};
        return record;
    };
    // A machine of this condition whose P was set by hand.
    const auto by_hand = [&] {
        LivePlacementMachine machine;
        machine.BeginSession(condition.sha256, loaded.condition.base_pose, false);
        auto pose = loaded.condition.base_pose;
        pose.ty_mm += 0.25;
        const m2::RegisteredMapping stepped{pose, m2::SurfacePlane{}, std::nullopt};
        const auto step = machine.HandStep(m2::HandCounts{0, 12, 0}, LiveHandContext{true, true},
            [&](const m2::RegisteredMapping&, const m2::HandCounts&) {
                LiveHandCheck check;
                check.status = LiveHandCheck::Status::accepted;
                check.mapping = stepped;
                return check;
            });
        Check(step.outcome == LiveHandOutcome::accepted, "the synthetic hand step was taken");
        machine.Committed();
        return machine;
    };

    for (const bool hand : {false, true}) {
        const auto runtime = make_runtime(hand ? std::optional{by_hand()} : std::nullopt);
        const auto before = runtime->Status().placement;
        Check(before.source == (hand ? LivePlacementSource::manual : LivePlacementSource::fixed_condition), "P is as the case says");
        const auto record = corrected_record(before.serial);

        RestartCounts counts;
        const CaptureSandbox records_sandbox;   // a new record root for each case: its first hold is acknowledged below
        const auto root = records::TrustedRecordRoot::ForKnownFolder();
        const std::string digest(64, 'a');
        WpdAgentStage3Boundaries<RestartStage> boundaries{root, [digest] { return digest; }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.capture_ready = [](RestartStage&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.before_capture_restart = [&counts] { ++counts.restart_logs; };
        bool finished = false;
        boundaries.freeze_capture = [&](RestartStage&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t) -> std::optional<WpdAgentStillCaptureJob> {
            WpdAgentStillCaptureJob job;
            job.run = [run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
                WpdAgentStillCaptureCompletion completion;
                completion.result.run_id = run;
                completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
                completion.result.camera_side = WpdAgentV3CameraSide::Complete;
                completion.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
                completion.result.rows = {{"result", "原画像を保存しました"}};
                completion.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                    {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
                completion.may_restart = true;
                return completion;
            };
            // The product's finish: the verified record goes to the frozen session's live view (a throw here keeps Live stopped).
            job.finish = [&, runtime](const WpdAgentStillCaptureCompletion&) {
                wpd_agent_product_still_detail::ApplyVerifiedReview(*runtime, record);
                finished = true;
            };
            return std::optional{std::move(job)};
        };
        WpdCameraAgentV3Session<RestartStage> session(boundaries, counts);
        const auto first = session.State();
        const auto* state = std::get_if<WpdAgentV3StatePayload>(&first);
        Check(state && state->holds.size() == 1, "the new root has its first hold");
        WpdAgentV3Request release;
        release.press = WpdAgentV3Press::ReleaseCameraHold;
        release.seen_hold_serial = state->holds.front().hold_serial;
        Check(!session.Press(release), "the synthetic root is acknowledged before the capture");
        counts.camera = WpdAgentCameraState::Live;
        counts.start_allowed = false;
        WpdAgentV3Request capture;
        capture.press = WpdAgentV3Press::CapturePair;
        capture.seen_serial = 0;
        Check(!session.Press(capture) && counts.stops == 1, "the capture is taken and Live is stopped for it");
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{5}; counts.starts == 0 && WpdAgentStillClock::now() < end;) {
            session.Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        const auto after = runtime->Status().placement;
        Check(finished && counts.starts == 1 && counts.restart_logs == 1 && counts.camera == WpdAgentCameraState::Live,
            "the capture's finish did not throw and Live started again once");
        if (hand) {
            Check(!after.photo_corrected_wanted && after.source == LivePlacementSource::manual && after.serial == before.serial,
                "a position set by hand is not moved by a record corrected from the photos");
        } else {
            Check(after.photo_corrected_wanted && LivePlacementSameMapping(*after.photo_corrected_wanted, record.registration.level.mapping) &&
                after.serial == before.serial && after.source == before.source,
                "the corrected position waits to be drawn in the session after the capture; P stays until then");
        }
    }
}

// The same capture taken by a session that holds Live View stopped for its result (#449): the corrected position is handed to the frozen
// runtime and waits, no start is sent while the result is shown, and P, its source and its serial stay. Putting the result away sends the one
// kept start. The session of Live that begins then is made from the machine of the frozen runtime, as the stage 2 session makes it: its
// first pass draws the corrected position with no estimate, and P becomes it with the source after-capture and the serial one more. The
// stage 2 here draws nothing (RestartStage); the runtime, the machine, the plan and the bake are the product's.
void PhotoCorrectedCaptureWaitsWhileLiveIsHeld() {
    const CaptureSandbox sandbox;
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto profile = synthetic::ReadText(fixture);
    Check(!profile.empty(), "the synthetic rig profile fixture is available");
    const auto mount = m2::MountOrientation::normal;
    const auto settings = synthetic::MakeSettings(sandbox.Path() / "settings", synthetic::ProfileText(profile, false), mount, synthetic::TallRaster());
    const auto condition = ReadAgentCondition(settings.folder);
    Check(condition.Read(), "the product condition reader loaded the generated revision");
    const auto& loaded = *condition.source.loaded_v3;
    const auto make_runtime = [&](std::optional<LivePlacementMachine> carry) {
        LiveRegistrationRuntime::Config config;
        config.base_pose = loaded.condition.base_pose;
        config.condition_sha256 = condition.sha256;
        config.placement = std::move(carry);
        return std::make_shared<LiveRegistrationRuntime>(std::move(config), loaded.profile.parameters);
    };
    const auto runtime = make_runtime(std::nullopt);
    const auto before = runtime->Status().placement;
    Check(before.source == LivePlacementSource::fixed_condition && !before.photo_corrected_wanted, "P is the condition's own position before the capture");

    // The record of a capture that was given P and remade its JPEG with a position corrected from the photos.
    m2::SavedFixedCompositeRegistration record;
    record.condition_sha256 = condition.sha256;
    {
        auto pose = loaded.condition.base_pose;
        pose.tx_mm += 0.5;
        record.registration.level.level = m2::GeometryLevel::photo_corrected;
        record.registration.level.mapping = m2::RegisteredMapping{pose, m2::SurfacePlane{}, std::nullopt};
        m2::ConfirmedPosition position;
        position.mapping = m2::RegisteredMapping{loaded.condition.base_pose, m2::SurfacePlane{}, std::nullopt};
        position.serial = before.serial;
        position.condition_sha256 = condition.sha256;
        record.registration.confirmed_position = position;
        record.registration.confirmed_check = m2::ConfirmedPositionCheck{false, 2.0};
    }
    const auto corrected = record.registration.level.mapping;

    RestartCounts counts;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    const std::string digest(64, 'a');
    WpdAgentStage3Boundaries<RestartStage> boundaries{root, [digest] { return digest; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.capture_ready = [](RestartStage&) { return true; };
    boundaries.capture_lifetime_permits = [] { return true; };
    boundaries.before_capture_restart = [&counts] { ++counts.restart_logs; };
    boundaries.hold_live_for_result = true;
    std::mutex log_mutex;
    std::vector<std::string> restart_lines;
    boundaries.capture_log = [&log_mutex, &restart_lines](std::string_view line) {
        if (line.find("live_restart=") == std::string_view::npos) return;
        const std::lock_guard lock(log_mutex);
        restart_lines.emplace_back(line);
    };
    const auto restart_log = [&log_mutex, &restart_lines] {
        const std::lock_guard lock(log_mutex);
        return restart_lines;
    };
    bool finished = false;
    std::string run_id;
    boundaries.freeze_capture = [&](RestartStage&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
        WpdAgentStillClock::time_point, std::uint32_t) -> std::optional<WpdAgentStillCaptureJob> {
        run_id = id.Str();
        WpdAgentStillCaptureJob job;
        job.run = [run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            WpdAgentStillCaptureCompletion completion;
            completion.result.run_id = run;
            completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
            completion.result.camera_side = WpdAgentV3CameraSide::Complete;
            completion.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
            completion.result.rows = {{"result", "原画像を保存しました"}};
            completion.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
            completion.may_restart = true;
            return completion;
        };
        job.finish = [&, runtime](const WpdAgentStillCaptureCompletion&) {
            wpd_agent_product_still_detail::ApplyVerifiedReview(*runtime, record);
            finished = true;
        };
        return std::optional{std::move(job)};
    };
    WpdCameraAgentV3Session<RestartStage> session(boundaries, counts);
    Check(session.SupportsResultDismiss(), "the session holds Live View for a result that offers a retake");
    const auto first = session.State();
    const auto* state = std::get_if<WpdAgentV3StatePayload>(&first);
    Check(state && state->holds.size() == 1, "the new root has its first hold");
    WpdAgentV3Request release;
    release.press = WpdAgentV3Press::ReleaseCameraHold;
    release.seen_hold_serial = state->holds.front().hold_serial;
    Check(!session.Press(release), "the synthetic root is acknowledged before the capture");
    counts.camera = WpdAgentCameraState::Live;
    counts.start_allowed = false;
    WpdAgentV3Request capture;
    capture.press = WpdAgentV3Press::CapturePair;
    capture.seen_serial = 0;
    Check(!session.Press(capture) && counts.stops == 1, "the capture is taken and Live is stopped for it");
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{5}; !finished && WpdAgentStillClock::now() < end;) {
        session.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    Check(finished && !run_id.empty(), "the capture ended and its finish did not throw");

    // While the result is shown: no start, however often the Agent ticks, and the corrected position waits with P as it was.
    for (int i = 0; i < 5; ++i) session.Tick();
    Check(counts.starts == 0U && counts.restart_logs == 0U && counts.stops == 1U && counts.camera == WpdAgentCameraState::Stopped,
        "no start is sent while the result of the corrected capture is shown");
    Check(restart_log() == std::vector<std::string>{"capture_pair live_restart=held"}, "the one start is kept for the result");
    const auto held = runtime->Status().placement;
    Check(held.photo_corrected_wanted && LivePlacementSameMapping(*held.photo_corrected_wanted, corrected) && !held.capturing,
        "the corrected position waits to be drawn while Live View is held");
    Check(LivePlacementSameMapping(held.mapping, before.mapping) && held.serial == before.serial && held.source == before.source,
        "P, its source and its serial stay while nothing draws the corrected position");

    // The result is put away: the one kept start is sent.
    WpdAgentV3Request dismiss;
    dismiss.press = WpdAgentV3Press::DismissResult;
    dismiss.dismiss_run_id = run_id;
    Check(!session.Press(dismiss), "the put-away of the result is taken");
    Check(counts.starts == 1U && counts.restart_logs == 1U && counts.camera == WpdAgentCameraState::Live,
        "putting the result away sends the one kept start");
    Check(restart_log() == std::vector<std::string>{"capture_pair live_restart=held", "capture_pair live_restart=dismissed"},
        "the log says that the kept start was used by the put-away");
    Check(!session.Press(dismiss) && counts.starts == 1U, "a second put-away sends nothing");

    // The session of Live that this start begins: its runtime is made from the machine of the frozen one, and its first pass draws the
    // corrected position, with no estimate.
    const auto next = make_runtime(runtime->PlacementMachine());
    const auto carried = next->Status().placement;
    Check(carried.photo_corrected_wanted && LivePlacementSameMapping(*carried.photo_corrected_wanted, corrected) && carried.serial == before.serial,
        "the corrected position is carried into the session after the retake, still waiting");
    const auto plan = PlanFixedPreviewV3(loaded, mount, 400, 267);
    Check(!plan.skip && plan.live, "the product can draw the synthetic registered preview");
    next->PublishBase(plan);
    unsigned estimates = 0;
    const LiveEstimator estimator = [&estimates](const LiveJob&, const a0::m2::render::BgrImage&, const a0::m2::render::BgrImage&) {
        ++estimates;
        return LiveEstimateOutcome{};
    };
    const auto pass = next->RunPass(LiveFrameSource{}, estimator);
    Check(!pass.job_ran && pass.rebaked && !pass.rebake_failed && estimates == 0U, "the first pass after the retake bakes the corrected position with no estimate");
    const auto drawn = next->CurrentPlan();
    Check(drawn && drawn->live && LivePlacementSameMapping(drawn->live->baked, corrected) && next->DrawnWithPlacement(drawn),
        "the first picture after the retake is drawn with the corrected position");
    const auto after = next->Status().placement;
    Check(LivePlacementSameMapping(after.mapping, corrected) && after.source == LivePlacementSource::after_capture && after.serial == before.serial + 1U,
        "P is the corrected position, after-capture, with the serial one more");
    Check(!after.photo_corrected_wanted && !after.photo_corrected_not_drawn, "nothing waits and nothing failed to be drawn");
}

void PreflightApprovalAndVerifiedCapture() {
    const CaptureSandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    (void)records::EnsureRootFolders(root);
    CameraHoldSession holds;
    const auto location = records::HoldsLocation::From(root);
    const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
    const std::string digest(64, 'a');
    const auto initial = ReadCameraHolds(holds, location, aliases, digest);
    Check(initial.holds_readable && initial.holds.size() == 1, "new test root has its initial hold");
    const auto& hold = initial.holds.front();
    Check(ReleaseCameraHold(holds, location, aliases, digest, hold.hold_serial, false, true, hold.recovery) ==
        ReleaseCameraHoldResult::released, "synthetic operator acknowledges initial hold");
    const auto run = records::RunId::Check("run-100-1").value();
    WpdAgentStillCaptureRequest request{run, {"CAM-A", "CAM-B"}, digest,
        WpdAgentStillClock::now() + std::chrono::seconds{10}, {}};
    WpdAgentStillCaptureControl control;
    std::array<Fake, 2> body;
    std::array<unsigned, 2> closed{};
    std::array<bool, 2> opened{};
    std::array<ProductCaptureSession, 2> sessions{};
    std::optional<std::pair<std::size_t, ProductCaptureSession>> media_refusal;
    std::vector<std::string> diagnostic_lines;
    // Whether this run may open an exposure session. The approval of the settings no longer decides it (#458): the first run is stopped by a
    // settings write hold that rises while its preflight runs, so that it reads the settings of both bodies and sends no shutter.
    bool may_expose = false;
    bool hold_rises_at_preflight = true;
    bool write_hold = false;
    const auto logged = [&](std::string_view expected) {
        return std::ranges::count_if(diagnostic_lines, [&](const std::string& line) { return line == expected; }) == 1;
    };
    for (auto& camera : body) {
        camera.capture_setting = [](DWORD code) -> std::vector<unsigned char> {
            switch (code) {
            case 0x500e: return {1, 0};
            case 0xd054: return {0};
            case 0x500f: return {100, 0};
            case 0x500d: return {125, 0, 0, 0};
            case 0x5007: return {32, 3};
            case 0x5005: return {2, 0};
            case 0x500b: return {2, 0};
            default: throw std::runtime_error("unexpected synthetic setting");
            }
        };
    }
    WpdAgentStillCaptureBoundaries io;
    io.current_registration_digest = [&] { return digest; };
    io.settings_write_hold = [&] { return write_hold; };
    io.log = [&](std::string_view line) { diagnostic_lines.emplace_back(line); };
    io.open = [&](std::string_view alias, ProductCaptureSession phase) {
        Check(may_expose || phase == ProductCaptureSession::Preflight, "a capture stopped before its exposure never opens an exposure session");
        if (hold_rises_at_preflight && phase == ProductCaptureSession::Preflight) write_hold = true;
        Check(alias == "CAM-A" || alias == "CAM-B", "camera opening uses a registered alias");
        const std::size_t index = alias == "CAM-A" ? 0 : 1;
        Check(!opened[index], "each camera has only one active session");
        opened[index] = true;
        sessions[index] = phase;
        body[index].recording_media.front() = media_refusal == std::pair{index, phase} ? 0 : 1;
        return WpdAgentStillPort{
            [&, index](auto* command) {
                auto reply = body[index].Emulate(command);
                DWORD command_id{};
                if (body[index].current_operation == 0x1009 && reply.results &&
                    command->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &command_id) == S_OK &&
                    command_id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid) {
                    // The shared fake uses three-byte chunks for small protocol tests.
                    Check(reply.results->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64 * 1024) == S_OK,
                        "synthetic object returns a practical transfer chunk size");
                }
                return reply;
            },
            [&, index] { return opened[index]; },
            [&, index] { opened[index] = false; ++closed[index]; return true; }};
    };
    const auto result = RunWpdAgentStillCapture(request, io, root, holds, control);
    Check(result.settings && result.settings->bodies[0] == result.settings->bodies[1] &&
        result.settings->bodies[0][3] == std::vector<unsigned char>{1}, "both WPD preflights returned genuine setting bytes");
    Check(closed == std::array<unsigned, 2>{1, 1} && body[0].shutters == 0 && body[1].shutters == 0 &&
        result.result.camera_side == WpdAgentV3CameraSide::NotSent && result.may_restart && !result.shot_without_approval,
        "a settings write hold closes both cameras, sends no shutter and keeps the one start of Live View (#456)");
    Check(ReadCameraHolds(holds, location, aliases, digest).holds.empty(), "fully observed nonshooting preflight clears its marks");
    Check(result.mat_tilt_sources.empty(), "a capture that sent no shutter hands no originals to the tilt against the mat");
    Check(logged("capture_pair stage=worker outcome=started") &&
        logged("capture_pair stage=preflight outcome=refused camera=CAM-B reason=registration_or_settings_hold") &&
        logged("capture_pair stage=shutter outcome=not_sent camera=CAM-A") &&
        logged("capture_pair stage=shutter outcome=not_sent camera=CAM-B"),
        "a settings write hold names the stopping stage and shows that neither shutter was sent");
    Check(std::ranges::none_of(diagnostic_lines, [](const std::string& line) { return line.find("settings_not_approved") != std::string::npos; }),
        "no line says that the approval stopped the capture (#458)");
    hold_rises_at_preflight = false;
    write_hold = false;

    const auto approval = WpdAgentCaptureApprovalRecord(digest, result.settings->bodies[0]);
    Check(approval == WpdAgentCaptureApprovalRecord(digest, result.settings->bodies[0], result.settings->bodies[1]) &&
        approval.starts_with("{\"schemaVersion\":\"a0.camera-agent.wpd-capture-approved-settings.v1\",\"mapSha256\":\""),
        "matching pairs retain the existing approval format");
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approval.begin(), approval.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    may_expose = true;

    const auto check_media_refusal = [&](std::string_view run_name, std::size_t lane, ProductCaptureSession phase,
        const char* expected_line) {
        media_refusal = std::pair{lane, phase};
        diagnostic_lines.clear();
        WpdAgentStillCaptureRequest refused_request{records::RunId::Check(run_name).value(), {"CAM-A", "CAM-B"}, digest,
            WpdAgentStillClock::now() + std::chrono::seconds{10}, {}};
        WpdAgentStillCaptureControl refused_control;
        const auto refused = RunWpdAgentStillCapture(refused_request, io, root, holds, refused_control);
        Check(logged(expected_line) &&
            logged("capture_pair stage=shutter outcome=not_sent camera=CAM-A") &&
            logged("capture_pair stage=shutter outcome=not_sent camera=CAM-B"),
            "the diagnostic reports the refused camera alias and check stage without attributing a shutter");
        Check(refused.result.camera_side == WpdAgentV3CameraSide::NotSent && body[0].shutters == 0 &&
            body[1].shutters == 0 && !opened[0] && !opened[1] && refused.may_restart && !refused.seam_view,
            "a recording media refusal closes both cameras without a shutter, makes no seam view answer and keeps the one start of Live View (#456)");
        Check(ReadCameraHolds(holds, location, aliases, digest).holds.empty(), "a known nonshooting refusal clears its marks");
    };
    check_media_refusal("run-100-3", 0, ProductCaptureSession::Preflight,
        "capture_recording_media_refused camera=CAM-A stage=check");
    check_media_refusal("run-100-4", 1, ProductCaptureSession::Capture,
        "capture_recording_media_refused camera=CAM-B stage=recheck");
    media_refusal.reset();
    diagnostic_lines.clear();
    const auto closed_before_capture = closed;

    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto profile = synthetic::ReadText(fixture);
    Check(!profile.empty(), "the synthetic rig profile fixture is available");
    const auto mount = m2::MountOrientation::normal;
    const auto settings = synthetic::MakeSettings(sandbox.Path() / "settings", synthetic::ProfileText(profile, false),
        mount, synthetic::TallRaster());
    const auto condition = ReadAgentCondition(settings.folder);
    Check(condition.Read(), "the product condition reader loaded the generated revision");
    const auto drawn = PlanFixedPreviewV3(*condition.source.loaded_v3, mount, 400, 267);
    Check(!drawn.skip && drawn.live, "the product can draw the synthetic registered preview");
    LiveRegistrationRuntime::Config runtime_config;
    runtime_config.base_pose = condition.source.loaded_v3->condition.base_pose;
    runtime_config.condition_sha256 = condition.sha256;
    LiveRegistrationRuntime runtime(std::move(runtime_config), condition.source.loaded_v3->profile.parameters);
    runtime.PublishBase(drawn);
    const auto displayed_plan = runtime.BasePlan();
    const auto frozen = runtime.BeginCapture(displayed_plan);
    Check(frozen.grant.has_value(), "the registered preview supplied a frozen placement");
    const auto setup = wpd_agent_product_still_detail::CaptureSetupFromFrozenView(condition, displayed_plan.get(), frozen.grant);
    Check(setup.geometry.width == 400 && setup.geometry.height == 267 && setup.geometry.overlap == 120 &&
        setup.geometry.vertical == 0 && setup.geometry.revision == frozen.grant->serial && setup.geometry.orientation == mount,
        "the product setup took review geometry from the frozen preview");
    std::vector<std::size_t> shutter_order;
    shutter_order.reserve(body.size());
    for (std::size_t i = 0; i < body.size(); ++i) {
        const auto input = sandbox.Path() / (aliases[i] + ".jpg");
        synthetic::WriteJpeg(input, synthetic::Flat(i == 0 ? 128 : 129));
        body[i].jpeg = synthetic::ReadBytes(input);
        Check(!body[i].jpeg.empty(), "synthetic original was encoded");
        body[i].on_shutter = [&, i] { shutter_order.push_back(i); };
    }
    Check(body[0].jpeg != body[1].jpeg, "the two synthetic originals can be distinguished");

    const auto capture_id = records::RunId::Check("run-100-2").value();
    WpdAgentStillCaptureRequest capture{capture_id, {"CAM-A", "CAM-B"}, digest,
        WpdAgentStillClock::now() + std::chrono::seconds{180}, setup};
    WpdAgentStillCaptureControl capture_control;
    unsigned verified_reviews = 0;
    io.verified_review = [&](const m2::SavedFixedCompositeRegistration&) { ++verified_reviews; };
    const auto capture_started = MatTiltBoard::Clock::now();
    const auto completed = RunWpdAgentStillCapture(capture, io, root, holds, capture_control);
    Check(shutter_order == std::vector<std::size_t>{0, 1} && body[0].shutters == 1 && body[1].shutters == 1,
        "approved capture sent one shutter to each camera in A/B order");
    Check(body[0].object_reads == 1 && body[1].object_reads == 1 &&
        closed[0] == closed_before_capture[0] + 2 && closed[1] == closed_before_capture[1] + 2 &&
        !opened[0] && !opened[1], "both originals were downloaded once and all preflight and capture sessions closed");
    Check(logged("capture_pair stage=preflight outcome=confirmed camera=CAM-A") &&
        logged("capture_pair stage=recheck outcome=confirmed camera=CAM-B") &&
        logged("capture_pair stage=shutter outcome=acknowledged camera=CAM-A") &&
        logged("capture_pair stage=shutter outcome=acknowledged camera=CAM-B") &&
        logged("capture_pair stage=original camera=CAM-A outcome=saved close=confirmed") &&
        logged("capture_pair stage=original camera=CAM-B outcome=saved close=confirmed") &&
        logged("capture_pair stage=merge outcome=saved"), "successful capture traces each stage without repeating a line");
    Check(std::ranges::none_of(diagnostic_lines, [&](const std::string& line) {
        return line.find(digest) != std::string::npos || line.find(capture_id.Str()) != std::string::npos ||
            line.find("shutter_gap") != std::string::npos || line.find("capture_recording_media_refused") != std::string::npos;
    }), "successful capture diagnostics carry neither identifiers nor measurements nor a media refusal");
    Check(completed.result.camera_side == WpdAgentV3CameraSide::Complete && completed.may_restart &&
        ReadCameraHolds(holds, location, aliases, digest).holds.empty(), "verified capture cleared both prospective holds");
    Check(!completed.shot_without_approval, "a capture whose settings match the approval record does not say they were not approved (#458)");
    Check(completed.result.kind == WpdAgentV3ResultKind::Composite && completed.result.images.size() == 3 &&
        verified_reviews == 1 && completed.result.choices == std::vector{WpdAgentV3Choice::Retake, WpdAgentV3Choice::Output},
        "capture produced a verified composite and offered it for output");

    const auto folder = root.Path() / "pairs" / capture_id.Str();
    const auto receipt = m2::LoadSavedStillReview(folder / "review" / "uncalibrated-review.json");
    Check(receipt.pair_id == capture_id.Str() && receipt.fixed_composite_registration &&
        receipt.fixed_composite_registration->condition_sha256 == settings.loaded.file_sha256 &&
        receipt.report_sha256 == synthetic::Sha(receipt.report), "the saved report verifies the pair, condition and report bytes");
    Check(receipt.geometry.width == setup.geometry.width && receipt.geometry.height == setup.geometry.height &&
        receipt.geometry.overlap == setup.geometry.overlap && receipt.geometry.revision == frozen.grant->serial,
        "the verified report kept the product's frozen preview metadata");
    // The answer to seamView made with the result (#351, #418): the result's own run id and digest, the saved JPEG's size.
    Check(completed.seam_view && completed.seam_view->present && completed.seam_view->run_id == completed.result.run_id &&
        completed.seam_view->jpeg_sha256 == completed.result.images.back().sha256 && completed.seam_view->width == receipt.width &&
        completed.seam_view->height == receipt.height && CheckWpdAgentV3SeamView(*completed.seam_view) == nullptr,
        "the capture made the seam view answer of its saved composite with the result's run id and digest");
    // The seam column of the result and the one the window and the crops are made around are one number (design 2.4; ADR-0050 (f)).
    Check(!completed.seam_view->seam.available || completed.result.seam_column == completed.seam_view->seam.column,
        "the result's seam column is the seam column of the seam view");
    Check(completed.seam_view->seam.available || !completed.seam_view->seam.reason.empty(),
        "a seam view without a seam column says why");
    {
        // What the capture really made, written as the pipe writes it and read as the client reads it: the same run, digest and numbers come back.
        const auto wire = BuildWpdAgentV3SeamViewResponse("wd-0901", *completed.seam_view);
        const auto read = ParseWpdAgentV3Response(wire, WpdAgentV3ResponseExpectation::ForSeamView("wd-0901"));
        const auto* back = read.ok ? std::get_if<WpdAgentV3SeamView>(&read.response.payload) : nullptr;
        Check(back != nullptr && back->present && back->run_id == completed.result.run_id && back->jpeg_sha256 == completed.seam_view->jpeg_sha256 &&
            back->seam.column == completed.seam_view->seam.column && back->lines == completed.seam_view->lines && back->title == completed.seam_view->title,
            "the answer of the real capture is read back by the reader of the client as it was written");
    }
    // The window and the result say the same unconfirmed sentence: the first line of the answer's summary is the text of the result's own
    // "unconfirmed" row (ADR-0050 (b)).
    Check(completed.seam_view && !completed.seam_view->summary.empty() &&
        std::ranges::count_if(completed.result.rows, [](const auto& row) { return row.kind == "unconfirmed"; }) == 1 &&
        std::ranges::any_of(completed.result.rows, [&](const auto& row) {
            return row.kind == "unconfirmed" && row.text == completed.seam_view->summary.front(); }),
        "the seam view answer of the capture says first what the result's unconfirmed row says");
    const std::array original_paths{receipt.camera_a_original, receipt.camera_b_original};
    const std::array original_hashes{receipt.camera_a_sha256, receipt.camera_b_sha256};
    const std::array original_sizes{receipt.camera_a_bytes, receipt.camera_b_bytes};
    for (std::size_t i = 0; i < body.size(); ++i) {
        const auto original = folder / "capture" / aliases[i] / "original.jpg";
        const auto& image = completed.result.images[i];
        Check(original_paths[i] == original && synthetic::ReadBytes(original) == body[i].jpeg &&
            original_sizes[i] == body[i].jpeg.size() && original_hashes[i] == synthetic::Sha(original) &&
            image.role == WpdAgentV3ImageRole::Original && image.camera_alias == aliases[i] &&
            image.bytes == original_sizes[i] && image.sha256 == original_hashes[i], "original file, receipt and image identity agree");
    }
    // The two verified originals of the complete pair go to the tilt against the mat (display only), each with the profile of its own camera
    // and the size and digest the capture recorded; the moment is one of the capture.
    {
        const auto& sources = completed.mat_tilt_sources;
        const auto* loaded = setup.selection.loaded ? std::get_if<m2::LoadedFixedCompositeConditionV3>(&*setup.selection.loaded) : nullptr;
        Check(sources.size() == 2 && loaded != nullptr, "a complete pair hands two originals to the tilt against the mat");
        for (std::size_t i = 0; i < sources.size(); ++i) {
            Check(sources[i].camera == aliases[i] && sources[i].original == original_paths[i] && sources[i].sha256 == original_hashes[i] &&
                sources[i].bytes == original_sizes[i] && sources[i].profile && sources[i].profile->picture_width == 7360 &&
                sources[i].profile->picture_height == 4912 && sources[i].taken >= capture_started &&
                sources[i].taken <= MatTiltBoard::Clock::now(), "each source is one verified original with its own camera's profile");
        }
        Check(sources[0].profile->projection.document_to_image == loaded->profile.parameters.camera_a.document_to_image &&
            sources[1].profile->projection.document_to_image == loaded->profile.parameters.camera_b.document_to_image &&
            sources[0].profile->projection.document_to_image != sources[1].profile->projection.document_to_image,
            "camera A is measured with A's profile and camera B with B's");

        // The product's measuring reads each verified original again as stored and measures it with the component. The synthetic originals
        // are of the profile's picture size (7360 x 4912) and flat: the component runs on them, finds no lines of a mat, and refuses them in the
        // group of a mat too small to measure. The same original against a profile of another picture size is refused as not matching the
        // settings. A file that does not match its record is not read.
        WpdAgentStage3Boundaries<FactoryStage> tilt_boundaries{root};
        std::vector<std::string> logged;
        wpd_agent_product_still_detail::AddMatTiltBoundaries(tilt_boundaries, [&](std::string_view line) { logged.emplace_back(line); });
        Check(tilt_boundaries.measure_mat_tilt && tilt_boundaries.mat_tilt_low_priority && tilt_boundaries.mat_tilt_log,
            "the product gives the three boundaries of the tilt against the mat");
        namespace tilt_display = a0::m2::experimental::grid_sheet_tilt_display;
        for (const auto& source : sources) {
            const auto measurement = tilt_boundaries.measure_mat_tilt(source);
            Check(measurement.outcome.has_value() && !measurement.refusal_code.empty() && measurement.result.state == tilt_display::MatTiltState::not_measured &&
                measurement.result.reason == tilt_display::MatTiltReason::mat_too_small,
                "a verified original of the profile's size is measured, and a flat picture is refused as showing no mat");
            if (!source.profile) continue;   // said above: each source has its camera's profile
            auto smaller_profile = source;
            smaller_profile.profile->picture_width /= 2;
            smaller_profile.profile->picture_height /= 2;
            const auto mismatch = tilt_boundaries.measure_mat_tilt(smaller_profile);
            Check(mismatch.result.state == tilt_display::MatTiltState::not_measured &&
                mismatch.result.reason == tilt_display::MatTiltReason::picture_settings_mismatch,
                "a verified original of another size than the profile's is refused as not matching the settings");
        }
        const auto refused = [&](MatTiltSource source) {
            try { (void)tilt_boundaries.measure_mat_tilt(source); }
            catch (const std::exception&) { return true; }
            return false;
        };
        auto other_digest = sources[0];
        other_digest.sha256 = sources[1].sha256;
        auto other_size = sources[0];
        other_size.bytes += 1;
        auto missing = sources[0];
        missing.original = original_paths[0].parent_path() / "missing.jpg";
        Check(refused(other_digest) && refused(other_size) && refused(missing), "an original that does not match its record, or is gone, is not read");
        const int before = GetThreadPriority(GetCurrentThread());
        int inside = before;
        tilt_boundaries.mat_tilt_low_priority([&] { inside = GetThreadPriority(GetCurrentThread()); });
        Check(inside == THREAD_PRIORITY_LOWEST && GetThreadPriority(GetCurrentThread()) == before, "the measuring runs at the lowest priority and gives it back");
        tilt_boundaries.mat_tilt_log("mat_tilt camera=CAM-A");
        Check(logged == std::vector<std::string>{"mat_tilt camera=CAM-A"}, "the line of the log is the host's");
    }
    const auto& composite = completed.result.images.back();
    Check(receipt.jpeg == folder / "review" / "uncalibrated-review.jpg" && receipt.jpeg_bytes > 0 &&
        receipt.jpeg_bytes == fs::file_size(receipt.jpeg) && receipt.jpeg_sha256 == synthetic::Sha(receipt.jpeg) &&
        composite.role == WpdAgentV3ImageRole::Composite && !composite.camera_alias &&
        composite.bytes == receipt.jpeg_bytes && composite.sha256 == receipt.jpeg_sha256,
        "composite file, receipt and image identity agree");

    const auto property_index = [](std::uint32_t code) {
        return static_cast<std::size_t>(FindProductCaptureProperty(code) - kProductCaptureProperties.data());
    };
    const auto& left = result.settings->bodies[0];
    auto right = left;
    right[property_index(0x500fu)] = {200, 0};
    right[property_index(0x500du)] = {250, 0, 0, 0};
    right[property_index(0x5007u)] = {118, 2};
    right[property_index(0x5005u)] = {4, 0};
    right[property_index(0x500bu)] = {3, 0};
    Check(WpdAgentCaptureSettingsPairAllowed(left, right), "all five variable settings can differ between readable bodies");
    auto blocked = right;
    blocked[property_index(0x5004u)].push_back(0);
    Check(ProductCapturePropertyDataAllowed(0x5004u, blocked[property_index(0x5004u)]) &&
        !WpdAgentCaptureSettingsPairAllowed(left, blocked), "a fixed-field difference in length cannot be approved");
    blocked = right;
    blocked[property_index(0x5005u)].pop_back();
    Check(!WpdAgentCaptureSettingsPairAllowed(left, blocked), "allowed differences still require exact individual field lengths");

    std::array readback{left, right};
    bool settings_changed_at_recheck = false;
    for (std::size_t i = 0; i < body.size(); ++i) {
        body[i].shutters = 0;
        body[i].event_sent = false;
        body[i].capture_setting = [&, i](DWORD code) {
            const auto index = property_index(code);
            if (i == 1 && code == 0x5005u && settings_changed_at_recheck && sessions[i] == ProductCaptureSession::Capture)
                return left[index];
            return readback[i][index];
        };
    }
    shutter_order.clear();
    const auto run_readback = [&](std::string_view name) {
        diagnostic_lines.clear();
        WpdAgentStillCaptureControl try_control;
        return RunWpdAgentStillCapture(
            {records::RunId::Check(name).value(), {"CAM-A", "CAM-B"}, digest,
                WpdAgentStillClock::now() + std::chrono::seconds{30}, {}}, io, root, holds, try_control);
    };
    const auto did_not_shoot = [&](const WpdAgentStillCaptureCompletion& attempt) {
        return attempt.result.camera_side == WpdAgentV3CameraSide::NotSent && shutter_order.empty() &&
            !opened[0] && !opened[1] && ReadCameraHolds(holds, location, aliases, digest).holds.empty();
    };
    const auto shot_pair = [&](const WpdAgentStillCaptureCompletion& attempt) {
        return shutter_order == std::vector<std::size_t>{0, 1} && body[0].shutters == 1 && body[1].shutters == 1 &&
            attempt.result.camera_side == WpdAgentV3CameraSide::Complete && attempt.result.images.size() == 2 &&
            !opened[0] && !opened[1] && ReadCameraHolds(holds, location, aliases, digest).holds.empty();
    };
    const auto refused_lines = [&] {
        return std::ranges::count_if(diagnostic_lines, [](const std::string& line) { return line.find("outcome=refused") != std::string::npos; });
    };
    const auto reset_bodies = [&] {
        shutter_order.clear();
        for (auto& camera : body) {
            camera.shutters = 0;
            camera.event_sent = false;
        }
    };
    // The stage lines of the transaction, in order (the lines of the worker that name the run's outcome are left out).
    const auto stage_lines = [&] {
        std::vector<std::string> lines;
        for (const auto& line : diagnostic_lines)
            if (line.starts_with("capture_pair stage=") && !line.starts_with("capture_pair stage=worker ")) lines.push_back(line);
        return lines;
    };
    // #458 UnapprovedSettingsShootWithAWarning: the approval is not a reason to stop. A v1 approval of the left body alone does not
    // approve a differing pair, and the pair is shot; the completion says the settings were not approved, so the session adds the row.
    const auto needs_pair_approval = run_readback("run-100-5");
    Check(shot_pair(needs_pair_approval) && needs_pair_approval.shot_without_approval && needs_pair_approval.settings &&
        needs_pair_approval.settings->bodies == readback && refused_lines() == 0,
        "a v1 approval of the left body alone does not approve a differing pair; the pair is shot and says it was not approved");
    const auto pair_approval = WpdAgentCaptureApprovalRecord(digest, left, right);
    Check(pair_approval.starts_with("{\"schemaVersion\":\"a0.camera-agent.wpd-capture-approved-settings.v2\",\"mapSha256\":\"") &&
        pair_approval != WpdAgentCaptureApprovalRecord(digest, right, left), "the new record binds both sides in order");
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(pair_approval.begin(), pair_approval.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    reset_bodies();
    std::swap(readback[0], readback[1]);
    const auto swapped = run_readback("run-100-6");
    Check(shot_pair(swapped) && swapped.shot_without_approval && refused_lines() == 0,
        "an approval does not match bodies that swapped their values; the pair is shot and says it was not approved");
    std::swap(readback[0], readback[1]);

    // #458 SettingsChangedBeforeTheShutterStillStops: a change between the preflight and a body's recheck still stops before any shutter,
    // whatever the approval says.
    reset_bodies();
    settings_changed_at_recheck = true;
    const auto changed = run_readback("run-100-7");
    Check(did_not_shoot(changed) && !changed.shot_without_approval &&
        logged("capture_pair stage=recheck outcome=refused camera=CAM-B reason=settings_mismatch"),
        "even a permitted property cannot change between preflight and a body's pre-shutter recheck");
    settings_changed_at_recheck = false;
    reset_bodies();
    std::vector<std::string> approved_trace;
    for (std::size_t i = 0; i < body.size(); ++i) {
        body[i].tag = i == 0 ? 'A' : 'B';
        body[i].trace = &approved_trace;
    }
    const auto approved_pair = run_readback("run-100-8");
    const auto approved_stages = stage_lines();
    Check(shot_pair(approved_pair) && !approved_pair.shot_without_approval && refused_lines() == 0,
        "the ordered approved pair with differing settings captures both originals, closes both bodies and needs no warning");

    // A write of the camera settings after the approval (#416, design chapter 5(b)): the record on disk still binds the pair as it was
    // approved and a body now reads another ISO. Since #458 the approval does not stop the capture: the pair is shot, the completion says the
    // settings were not approved, and the commands sent to the cameras are the same as for the approved pair. The settings screen's own hold
    // on capture (the settings write hold) still stops a capture; it is held by the session and the screen's tests.
    reset_bodies();
    std::vector<std::string> unapproved_trace;
    for (auto& camera : body) camera.trace = &unapproved_trace;
    const auto readback_before_write = readback[1];
    readback[1][property_index(0x500fu)] = {0x90, 0x01};
    Check(WpdAgentCaptureApprovalRecord(digest, left, readback[1]) != pair_approval,
        "the pair as the cameras read it after the write is not the pair that the record on disk binds");
    const auto after_write = run_readback("run-100-9");
    const auto unapproved_stages = stage_lines();
    for (auto& camera : body) camera.trace = nullptr;
    Check(shot_pair(after_write) && after_write.shot_without_approval && refused_lines() == 0 &&
        after_write.settings && after_write.settings->bodies == readback,
        "an approval record from before a settings write does not stop the capture; the pair is shot and says it was not approved");
    Check(!approved_trace.empty() && unapproved_trace == approved_trace && unapproved_stages == approved_stages,
        "the commands sent to the cameras and the stages of the transaction are the same whether the approval matches or not");
    const auto record_after = records::ReadApprovedSettings(root);
    Check(record_after && std::ranges::equal(*record_after, pair_approval), "the capture only reads the approval record: it is neither written nor moved");
    readback[1] = readback_before_write;
}

void ProjectVerifiedComposite() {
    m2::SavedStillReview saved;
    saved.jpeg_sha256 = std::string(64, 'd');
    saved.jpeg_bytes = 141;
    saved.fixed_composite_registration.emplace();
    auto& record = *saved.fixed_composite_registration;
    record.registration.photo_correction.emplace();
    record.registration.photo_correction->outcome = "kept-by-hand";
    record.limits.seam_limit_px = 3.1;
    record.registration.gate.after.maximum_px = 4.2;
    record.registration.warning_tolerance = m2::WarningToleranceRecord{3.1, "seam-line"};
    record.seam_column = 200;
    WpdAgentV3Result result;
    result.run_id = "run-100-2";
    result.choices = {WpdAgentV3Choice::Retake};
    result.camera_side = WpdAgentV3CameraSide::Deadline;
    result.record.past_deadline = true;
    wpd_agent_still_capture_detail::AddComposite(result, saved);
    Check(result.choices == std::vector{WpdAgentV3Choice::Retake, WpdAgentV3Choice::Output} &&
        result.kind == WpdAgentV3ResultKind::Composite && result.record.over_line &&
        result.record.photo_correction == WpdAgentV3PhotoCorrection::KeptByHand &&
        result.warnings.size() == 2 && result.images.front().sha256 == saved.jpeg_sha256 &&
        result.seam_column == 200U, "verified composite remains available with over-line and deadline warnings");
}

// ---- Every warning of the registration record reaches the capture result ----

// The seam gate of a saved review: its largest displacement against the tolerance of the warnings (the line of the gate is 3.1).
enum class GateCase { under_tolerance, not_measured, over_tolerance };

void Require(bool value, std::string_view what, std::string_view detail) {
    if (!value) throw std::runtime_error(std::string(what) + ": " + std::string(detail));
}

m2::SavedStillReview SavedReview(GateCase gate, const std::vector<m2::WarningCode>& codes, const char* outcome = "kept-by-hand") {
    m2::SavedStillReview saved;
    saved.jpeg_sha256 = std::string(64, 'd');
    saved.jpeg_bytes = 141;
    saved.fixed_composite_registration.emplace();
    auto& record = *saved.fixed_composite_registration;
    record.registration.photo_correction.emplace();
    record.registration.photo_correction->outcome = outcome;
    record.limits.seam_limit_px = 3.1;
    record.registration.gate.after.maximum_px = gate == GateCase::not_measured ? std::optional<double>{} :
        gate == GateCase::under_tolerance ? std::optional<double>{0.5} : std::optional<double>{4.2};
    record.registration.warning_tolerance = m2::WarningToleranceRecord{gate == GateCase::under_tolerance ? 1.0 : 3.1, "seam-line"};
    record.seam_column = 200;
    for (const auto code : codes) {
        m2::RegistrationWarning warning;
        warning.code = code;
        record.warnings.push_back(warning);
    }
    return saved;
}

WpdAgentV3Result NewResult(bool past_deadline = false) {
    WpdAgentV3Result result;
    result.run_id = "run-100-2";
    result.choices = {WpdAgentV3Choice::Retake};
    if (past_deadline) {
        result.camera_side = WpdAgentV3CameraSide::Deadline;
        result.record.past_deadline = true;
    }
    return result;
}

// Whether the agreement's rules let a code into the warnings of a result with this gate (the rest are said in rows of the kind warningNote).
bool InWarnings(WpdAgentV3WarningCode code, GateCase gate) {
    switch (code) {
    case WpdAgentV3WarningCode::SeamDisplacement: return gate == GateCase::over_tolerance;
    case WpdAgentV3WarningCode::SeamUnmeasurable:
    case WpdAgentV3WarningCode::GateNotRun: return gate == GateCase::not_measured;
    default: return true;
    }
}

std::vector<std::string> RowTexts(const WpdAgentV3Result& result, std::string_view kind) {
    std::vector<std::string> texts;
    for (const auto& row : result.rows) {
        if (row.kind == kind) texts.push_back(row.text);
    }
    return texts;
}

// The sentence of the window for one warning of a record, as the pipe says it.
std::string PipeSentenceOf(const m2::SavedFixedCompositeRegistration& record, std::size_t index) {
    return wpd_agent_still_capture_detail::FitPipeText(
        RegistrationWarningLine(record.warnings.at(index), pair_review_detail::ContextOf(record)));
}

void CheckResultRules(const WpdAgentV3Result& result, std::string_view what) {
    const char* refusal = wpd_agent_v3_detail::CheckResult(result, {});
    Require(refusal == nullptr, what, refusal ? refusal : "");
}

void EveryWarningOfTheRecordReachesTheResult() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    // Every code of the record, from its own tables: a code added there with no code in the agreement fails here and in AddComposite.
    std::vector<m2::WarningCode> codes;
    for (std::size_t i = 0; !m2::WarningCodeText(static_cast<m2::WarningCode>(i)).empty(); ++i) {
        codes.push_back(static_cast<m2::WarningCode>(i));
    }
    Check(codes.size() == m2::kWarningCodeTexts.size() + m2::kWarningCodeTextsV9.size() + m2::kWarningCodeTextsV12.size(), "the codes of the record are the codes of its tables");
    Check(kWpdAgentV3WarningCodeNames.size() == codes.size() + 1U && kWpdAgentV3MaxWarnings == codes.size() + 1U,
        "the agreement has every code of the record and the code of the deadline");
    for (const auto code : codes) {
        const auto name = m2::WarningCodeText(code);
        Require(capture_detail::PipeWarningCodeOf(code) == WpdAgentV3WarningCodeFromName(name).value(), "a code of the record has its own code in the agreement", name);
    }

    for (const auto gate : {GateCase::under_tolerance, GateCase::not_measured, GateCase::over_tolerance}) {
        // Each code alone: in the warnings with the sentence of the window, or in a warningNote row with the same sentence.
        for (const auto code : codes) {
            const auto name = m2::WarningCodeText(code);
            const auto saved = SavedReview(gate, {code});
            const auto& record = *saved.fixed_composite_registration;
            auto result = NewResult();
            capture_detail::AddComposite(result, saved);
            const auto sentence = PipeSentenceOf(record, 0);
            Require(sentence != capture_detail::kUnshowableText, "the sentence of the window passes the rules of the pipe", name);
            const auto pipe = capture_detail::PipeWarningCodeOf(code);
            const auto found = std::ranges::find(result.warnings, pipe, &WpdAgentV3Warning::code);
            const auto notes = RowTexts(result, "warningNote");
            if (InWarnings(pipe, gate)) {
                Require(found != result.warnings.end() && found->text == sentence && notes.empty(), "the warning is in the warnings with the sentence of the window", name);
            } else {
                Require(found == result.warnings.end() && notes == std::vector<std::string>{sentence}, "the warning is in a warningNote row with the sentence of the window", name);
            }
            Require(result.record.decision == WpdAgentV3RecordDecision::AcceptedWithWarnings, "a warning of the record is never accepted without warnings", name);
            CheckResultRules(result, name);
        }

        // All of them in one record: none is dropped, and the result keeps the agreement's rules.
        const auto saved = SavedReview(gate, codes);
        auto result = NewResult();
        capture_detail::AddComposite(result, saved);
        const auto in_warnings = static_cast<std::size_t>(std::ranges::count_if(codes, [&](auto code) {
            return InWarnings(capture_detail::PipeWarningCodeOf(code), gate);
        }));
        Check(result.warnings.size() == in_warnings && RowTexts(result, "warningNote").size() == codes.size() - in_warnings,
            "every warning of the record is in the warnings or in a warningNote row");
        Check(result.record.decision == WpdAgentV3RecordDecision::AcceptedWithWarnings, "all the warnings: accepted with warnings");
        CheckResultRules(result, "a result with every warning of the record");

        // ...and with the deadline of the capture besides, which is a code of the agreement only.
        auto late = NewResult(true);
        capture_detail::AddComposite(late, saved);
        Check(late.warnings.size() == in_warnings + 1U && late.warnings.size() <= kWpdAgentV3MaxWarnings &&
            std::ranges::any_of(late.warnings, [](const auto& warning) { return warning.code == WpdAgentV3WarningCode::CaptureDeadline; }),
            "the deadline is one more warning");
        CheckResultRules(late, "a late result with every warning of the record");

        // The rows: the status lines of an Agent without the estimate (the window's without the button "自動調整"; the default of AddComposite, see
        // RegistrationRowsFollowTheEstimateButton), the tolerance, the notes. The result rows fit the limit.
        std::vector<std::string> status;
        for (auto& line : RegistrationStatusLines(*saved.fixed_composite_registration, false)) {
            auto fitted = capture_detail::FitPipeTextOrEmpty(std::move(line));
            if (!fitted.empty()) status.push_back(std::move(fitted));
        }
        Check(RowTexts(result, "registration") == status && !status.empty() && RowTexts(result, "tolerance").size() == 1U &&
            result.rows.size() <= kWpdAgentV3MaxRows, "the rows say the status lines of the operator app");
    }

    // Without a warning of the record: accepted, and the seam sentences of the gate come from the shared text when the gate asks for them.
    {
        auto none = NewResult();
        capture_detail::AddComposite(none, SavedReview(GateCase::under_tolerance, {}));
        Check(none.warnings.empty() && RowTexts(none, "warningNote").empty() && none.record.decision == WpdAgentV3RecordDecision::Accepted,
            "no warning in the record and none made: accepted");
        auto over = NewResult();
        capture_detail::AddComposite(over, SavedReview(GateCase::over_tolerance, {}));
        Check(over.warnings.size() == 1U && over.warnings.front().code == WpdAgentV3WarningCode::SeamDisplacement &&
            over.warnings.front().text == SeamBeyondToleranceWarningText() && over.record.decision == WpdAgentV3RecordDecision::AcceptedWithWarnings,
            "over the tolerance: the displacement warning with the shared sentence");
        auto unmeasured = NewResult();
        capture_detail::AddComposite(unmeasured, SavedReview(GateCase::not_measured, {}));
        Check(unmeasured.warnings.size() == 1U && unmeasured.warnings.front().code == WpdAgentV3WarningCode::SeamUnmeasurable &&
            unmeasured.warnings.front().text == SeamNotMeasuredWarningText(), "not measured: the warning with the shared sentence");
        CheckResultRules(over, "over the tolerance");
        CheckResultRules(unmeasured, "not measured");
    }

    // A warning that only a warningNote row carries still makes the decision acceptedWithWarnings.
    {
        auto note_only = NewResult();
        capture_detail::AddComposite(note_only, SavedReview(GateCase::under_tolerance, {m2::WarningCode::seam_displacement}));
        Check(note_only.warnings.empty() && RowTexts(note_only, "warningNote").size() == 1U &&
            note_only.record.decision == WpdAgentV3RecordDecision::AcceptedWithWarnings, "a note only: accepted with warnings");
    }

    // The same code twice in the record: one warning, the two sentences joined.
    {
        auto saved = SavedReview(GateCase::under_tolerance, {m2::WarningCode::camera_tilt, m2::WarningCode::camera_tilt});
        saved.fixed_composite_registration->warnings[1].value = 2.0;
        const auto& record = *saved.fixed_composite_registration;
        auto twice = NewResult();
        capture_detail::AddComposite(twice, saved);
        Check(twice.warnings.size() == 1U && twice.warnings.front().text ==
            capture_detail::FitPipeText(RegistrationWarningLine(record.warnings[0], pair_review_detail::ContextOf(record)) + "\xE3\x80\x82" +
                RegistrationWarningLine(record.warnings[1], pair_review_detail::ContextOf(record))), "one code twice: one warning with both sentences");
        CheckResultRules(twice, "one code twice");
    }

    // The first row says a corrected composite when the photos corrected the position.
    {
        auto corrected = NewResult();
        capture_detail::AddComposite(corrected, SavedReview(GateCase::under_tolerance, {}, "corrected"));
        auto kept = NewResult();
        capture_detail::AddComposite(kept, SavedReview(GateCase::under_tolerance, {}, "kept-by-hand"));
        Check(!corrected.rows.empty() && corrected.rows.front().kind == "result" &&
            corrected.rows.front().text == capture_stage_text::DescribeResult(capture_stage_text::ResultReason::CorrectedComposite).front().text &&
            kept.rows.front().text == capture_stage_text::DescribeResult(capture_stage_text::ResultReason::Composite).front().text,
            "the first row says whether the photos corrected the position");
    }
}

// The registration rows of a composite result name the button "自動調整" exactly when the Agent has it (the setup's estimate_button, which the
// product sets from the stage 2 session's EstimateConnected, #437). With it, the rows are the development window's status lines as they are,
// and they name the button where the window's do; without it (an Agent with no entrance of the estimate), no row and no warning names it,
// whatever the record says of the position the JPEG was made with. The window's sentences of the same record do name it, so the flag is what
// keeps it out. The warnings never depend on the flag.
bool NamesTheEstimateButton(const std::string& text) { return text.find("自動調整") != std::string::npos; }

void RegistrationRowsFollowTheEstimateButton() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    namespace gate_state = m2::registration_gate;
    namespace content = m2::content_registration;
    const auto condition = std::string(64, '7');
    const auto position_of = [&](m2::ConfirmedPositionSource source, const std::string& position_condition) {
        m2::ConfirmedPosition position;
        position.mapping = m2::RegisteredMapping{{0.25, 0, 0, 1.5, 0, 0}, {}, std::nullopt};
        position.source = source;
        position.condition_sha256 = position_condition;
        if (source == m2::ConfirmedPositionSource::manual) {
            position.base_source = m2::ConfirmedPositionSource::auto_start;
            position.manual_entered = m2::HandCounts{12, 0, 0};
        }
        return position;
    };
    struct Case {
        const char* what;
        m2::ConfirmedPositionSource source;
        m2::GeometryLevel level;
        bool used;
        std::vector<std::string> reasons;
        bool gate_failed;
        bool beyond;
        bool condition_changed;
    };
    using Source = m2::ConfirmedPositionSource;
    using Level = m2::GeometryLevel;
    const std::vector<Case> cases{
        {"a position of the live view, the gate failed", Source::auto_button, Level::confirmed, true, {}, true, false, false},
        {"a hand position, the gate failed", Source::manual, Level::confirmed, true, {}, true, false, false},
        {"a hand position that was refused, the gate failed", Source::manual, Level::g4, false, {"seam-outside-overlap-at-level"}, true, false, false},
        {"a position of the live view that was refused, the gate failed", Source::auto_start, Level::g4, false, {"output-uncovered-at-level"}, true, false, false},
        {"the estimate is beyond a range", Source::auto_button, Level::confirmed, true, {}, false, true, false},
        {"the condition changed, a position of the live view", Source::auto_button, Level::g3, false, {}, false, false, true},
        {"the condition changed, a hand position", Source::manual, Level::g4, false, {}, false, false, true},
    };
    for (const auto& item : cases) {
        for (const auto gate : {GateCase::under_tolerance, GateCase::not_measured, GateCase::over_tolerance}) {
            auto saved = SavedReview(gate, {});
            auto& record = *saved.fixed_composite_registration;
            record.condition_sha256 = condition;
            record.base_pose = {0.05, 0, 0, 0.5, 0, 0};
            record.registration.confirmed_position = position_of(item.source, item.condition_changed ? std::string(64, '8') : condition);
            record.registration.confirmed_check = m2::ConfirmedPositionCheck{item.used, 1.5};
            record.registration.level.level = item.level;
            record.registration.level.reasons = item.reasons;
            if (item.gate_failed) record.registration.gate.state = gate_state::GateState::fail;
            if (item.beyond) {
                record.registration.registration.has_estimate = true;
                record.registration.registration.state = content::RegistrationState::verified;
                record.registration.registration.exceeded = {content::EnvelopeComponent::position};
            }
            const auto fitted_lines = [&](bool estimate_button) {
                std::vector<std::string> fitted;
                // #467: the Agent's result is shown on the operator app's result screen, which has no button "自動調整" (the argument after the
                // flag is false); the window's own status lines (the default) are checked below against them.
                for (auto& line : RegistrationStatusLines(record, estimate_button, false)) {
                    auto one = capture_detail::FitPipeTextOrEmpty(std::move(line));
                    if (!one.empty()) fitted.push_back(std::move(one));
                }
                return fitted;
            };
            // The window's sentences of the same record (the default of the shared functions) name the button: the cases test something.
            const auto window_lines = RegistrationStatusLines(record);
            Require(std::ranges::any_of(window_lines, NamesTheEstimateButton), "the window's sentences of the same record name the button",
                item.what);
            for (const bool estimate_button : {false, true}) {
                auto result = NewResult();
                capture_detail::AddComposite(result, saved, estimate_button);
                const auto what = std::string(item.what) + (estimate_button ? " / with the button" : " / without the button");
                // The rows are the status lines for this Agent; the sentence of the position is among them (the test would hold for a record
                // that says nothing otherwise), and the request to adjust again is, where the record asks for it.
                const auto lines = RowTexts(result, "registration");
                Require(!lines.empty() && lines == fitted_lines(estimate_button), "the registration rows are the status lines of this Agent", what);
                const auto position_line = capture_detail::FitPipeTextOrEmpty(ConfirmedPositionText(record, estimate_button, false));
                Require(!position_line.empty() && std::ranges::find(lines, position_line) != lines.end(),
                    "the sentence of the position is in the registration rows", what);
                if (item.gate_failed || item.beyond) {
                    Require(std::ranges::any_of(lines, [](const auto& line) { return line.find("合わせ直してください") != std::string::npos; }),
                        "the request to adjust again is in the registration rows", what);
                }
                if (estimate_button) {
                    // With the button: the window's status lines, naming the button where the window's do, with one difference (#467): where the
                    // window says "［自動調整］を押す", the result screen says to go back to the live view with 「撮り直す」 first.
                    Require(lines == fitted_lines(true) && std::ranges::any_of(lines, NamesTheEstimateButton),
                        "an Agent with the button says the window's sentences, which name it", what);
                    if (item.gate_failed || item.beyond) {
                        Require(std::ranges::any_of(lines, [](const auto& line) { return line.find("［撮り直す］で映像に戻ってから［自動調整］を押す") != std::string::npos; }),
                            "the request on the result screen says to go back to the live view first", what);
                        Require(std::ranges::none_of(lines, [](const auto& line) { return line.find("合わせ直してください（［自動調整］を押す）") != std::string::npos; }),
                            "the request on the result screen does not say to press the button there", what);
                    }
                } else {
                    for (const auto& row : result.rows)
                        Require(!NamesTheEstimateButton(row.text), "no row names the button", what + " / " + row.kind);
                }
                for (const auto& warning : result.warnings) Require(!NamesTheEstimateButton(warning.text), "no warning names the button", what);
                CheckResultRules(result, what);
            }
        }
    }
}

// A saved review of a size and with the seam column of every row, which the crops of the seam view are cut from.
m2::SavedStillReview SavedReviewWithSeam(const std::vector<m2::WarningCode>& codes, GateCase gate = GateCase::under_tolerance) {
    auto saved = SavedReview(gate, codes);
    saved.width = 2400;
    saved.height = 1800;
    saved.blend.emplace();
    saved.blend->seam_x.assign(saved.height, 1200U);
    saved.blend->ratio_minimum = 0.95;
    saved.blend->ratio_maximum = 1.05;
    return saved;
}

// The answer to seamView of a saved composite (#351, #418): what the shared MakeSeamView makes of it, in the pipe's form, with the result's own
// run id and digest, every sentence fitted to the rules, the lists cut at the limit, and nothing at all when the answer would break the rules.
void SeamViewAnswerFollowsTheSavedComposite() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    const std::string run = "run-100-2";
    const auto saved = SavedReviewWithSeam({});
    const auto answer = capture_detail::MakeSeamViewAnswer(saved, run, true);
    Check(answer && answer->present && answer->run_id == run && answer->jpeg_sha256 == saved.jpeg_sha256 && answer->width == 2400U &&
        answer->height == 1800U && CheckWpdAgentV3SeamView(*answer) == nullptr,
        "the answer is the saved composite's, with the result's run id and the digest of the JPEG");
    Check(answer->seam.available && answer->seam.reason.empty() && answer->seam.column == 1200U &&
        answer->seam.point.x.lexeme == "1200.5" && answer->seam.point.y.lexeme == "900" && answer->seam.crops.size() == 3U &&
        answer->cell.width == 481U && answer->cell.height == 640U && answer->cell.gap == 8U,
        "the answer carries the seam column, the point of the go-to-seam command, the three crops and the cell");
    for (std::size_t slot = 0; slot < answer->seam.crops.size(); ++slot) {
        const auto& crop = answer->seam.crops[slot];
        Check(crop.slot == static_cast<WpdAgentV3SeamCropSlot>(slot) && crop.left == 960U && crop.width == 481U && crop.height == 640U &&
            crop.seam_index == 240U && !crop.label.empty(), "a crop is the cell around the seam column, in the order top, middle, bottom");
    }
    Check(answer->seam.crops[0].top == 0U && answer->seam.crops[1].top == 580U && answer->seam.crops[2].top == 1160U,
        "the crops start at the first row, in the middle and end at the last row");
    // The sentences are the shared ones, fitted: none names the run, a pair or a camera, and every one passes the rules of the pipe.
    const auto shared = MakeSeamView(saved, true, false);   // #467: the Agent's answer is made for the result screen, which has no button "自動調整"
    Check(answer->title ==capture_detail::FitPipeText(shared.title) && answer->title.find(run) == std::string::npos &&
        answer->help.size() == shared.help.size() && answer->summary.size() == shared.summary.size() &&
        answer->lines == capture_detail::FitPipePanelLines(shared) && !answer->lines.empty(),
        "the title, the help, the summary and the numbers are the shared view's");
    Check(IsWpdAgentV3DisplayText(answer->title) && IsWpdAgentV3DisplayText(answer->labels.open) &&
        IsWpdAgentV3DisplayText(answer->notices.crops_shown) && answer->labels.open == capture_detail::FitPipeText(shared.labels.open),
        "the words of the buttons and the notices are the shared view's and pass the rules");

    // Every warning of the record: the numbers are longer than the limit. Every line that is not a warning stays (the status lines, the
    // brightness ratio and the spaces), the warnings stay from the first on, and the ones that do not fit are the last of them.
    std::vector<m2::WarningCode> codes;
    for (std::size_t i = 0; !m2::WarningCodeText(static_cast<m2::WarningCode>(i)).empty(); ++i) codes.push_back(static_cast<m2::WarningCode>(i));
    const auto many = SavedReviewWithSeam(codes);
    const auto uncut = MakeSeamView(many, true, false);
    const auto cut = capture_detail::MakeSeamViewAnswer(many, run, true);
    const auto fit = [](const std::string& line) { return line.empty() ? std::string{} : capture_detail::FitPipeText(line); };
    const std::size_t others = uncut.lines.size() - uncut.warnings_count;
    Check(uncut.lines.size() > kWpdAgentV3MaxRows && others < kWpdAgentV3MaxRows && uncut.warnings_count > 0 && cut &&
        cut->lines.size() <= kWpdAgentV3MaxRows && CheckWpdAgentV3SeamView(*cut) == nullptr,
        "a record with every warning gives numbers that are over the limit before the cut and within it after");
    if (cut) {
        const std::size_t kept = cut->lines.size() - others;
        Check(kept < uncut.warnings_count && kept > 0, "some of the warnings are cut and some stay");
        bool in_order = cut->lines.size() == others + kept;
        for (std::size_t index = 0; in_order && index < cut->lines.size(); ++index) {
            // The cut line `index` is the shared one at the same place before the run, the one `dropped` further on after the kept warnings.
            const std::size_t dropped = index < uncut.warnings_first + kept ? 0 : uncut.warnings_count - kept;
            in_order = cut->lines[index] == fit(uncut.lines[index + dropped]);
        }
        Check(in_order, "the lines before the warnings, the first warnings and the lines after them stay in the order of the shared view");
        Check(cut->lines.front() == fit(uncut.lines.front()) && cut->lines.back() == fit(uncut.lines.back()) &&
                std::ranges::find(cut->lines, fit(SeamViewBrightnessLine(*many.blend))) != cut->lines.end(),
            "the first status line and the last lines (the brightness ratio) stay");
        Check(std::ranges::all_of(cut->lines, [](const std::string& line) { return IsWpdAgentV3DisplayText(line, true); }),
            "every line of the cut numbers passes the rules");
    }

    // A composite whose seam is not one column has no crops, and says why in a sentence of the rules.
    auto feather = saved;
    feather.blend.reset();
    const auto plain = capture_detail::MakeSeamViewAnswer(feather, run, true);
    Check(plain && plain->present && !plain->seam.available && !plain->seam.reason.empty() && plain->seam.crops.empty() &&
        plain->seam.column == 0U && IsWpdAgentV3DisplayText(plain->seam.reason) && CheckWpdAgentV3SeamView(*plain) == nullptr,
        "a composite with no seam column is still shown, without a seam, with the reason");

    // No answer: a report that is not v8 or v9, a run id that is not one, and a composite with no size.
    auto other = saved;
    other.fixed_composite_registration.reset();
    Check(!capture_detail::MakeSeamViewAnswer(other, run, true), "a report that is not v8 or v9 gives no answer");
    Check(!capture_detail::MakeSeamViewAnswer(saved, "not a run id", true), "a run id that is not one gives no answer");
    Check(!capture_detail::MakeSeamViewAnswer(SavedReview(GateCase::under_tolerance, {}), run, true), "a composite with no size gives no answer");
}

// The seam view of a composite says that the composite is unconfirmed (ADR-0050 (b)): the first line of the summary is the sentence of the live
// composite band and of the result's "unconfirmed" row, from the same function, in the shared view and in the answer, whether or not the seam can
// be looked at, with a record of no warning and of every one, with and without the button. The line that follows is the inspector's own.
void SeamViewSaysUnconfirmedFirst() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    const std::string run = "run-100-2";
    const auto sentence = capture_stage_text::AgentUnconfirmedRowText();
    std::vector<m2::WarningCode> every_code;
    for (std::size_t i = 0; !m2::WarningCodeText(static_cast<m2::WarningCode>(i)).empty(); ++i) every_code.push_back(static_cast<m2::WarningCode>(i));
    auto feather = SavedReviewWithSeam({});
    feather.blend.reset();
    std::size_t shapes = 0;
    for (const auto& saved : {SavedReviewWithSeam({}), SavedReviewWithSeam(every_code), feather}) {
        for (const bool estimate_button : {false, true}) {
            const auto what = std::string(saved.blend ? (saved.fixed_composite_registration->warnings.empty() ? "no warning" : "every warning")
                                                      : "no seam column") + (estimate_button ? " / with the button" : "");
            const auto shared = MakeSeamView(saved, estimate_button, false);
            Require(shared.usable && shared.seam_available == saved.blend.has_value() &&
                shared.summary == std::vector<std::string>{sentence, SeamViewSummaryLine(saved)},
                "the shared view says the unconfirmed sentence first and the inspector's summary line second", what);
            const auto answer = capture_detail::MakeSeamViewAnswer(saved, run, estimate_button);
            Require(answer && answer->summary == shared.summary && answer->summary.size() < kWpdAgentV3MaxRows &&
                answer->summary.front() == sentence && CheckWpdAgentV3SeamView(*answer) == nullptr,
                "the answer carries both lines of the summary, the sentence first, and the limit of the lists does not touch them", what);
            // The result's row and the window's first line are the same text, made by the same function.
            auto result = NewResult();
            capture_detail::AddComposite(result, saved, estimate_button);
            Require(answer && std::ranges::any_of(result.rows, [&](const auto& row) { return row.kind == "unconfirmed" && row.text == answer->summary.front(); }),
                "the result's unconfirmed row and the first line of the seam view are the same text", what);
            if (answer) {
                // The writer's rule: an answer without the sentence first is not an answer.
                auto lacking = *answer;
                lacking.summary.erase(lacking.summary.begin());
                auto swapped = *answer;
                std::swap(swapped.summary[0], swapped.summary[1]);
                auto other = *answer;
                other.summary[0] = "x";
                Require(CheckWpdAgentV3SeamView(lacking) != nullptr && CheckWpdAgentV3SeamView(swapped) != nullptr &&
                    CheckWpdAgentV3SeamView(other) != nullptr, "an answer whose summary does not begin with the sentence is refused", what);
            }
            ++shapes;
        }
    }
    Check(shapes == 6U, "every shape of the seam view was made");
    // A report the window does not show has no summary and no answer: nothing is said where nothing is shown.
    auto other = SavedReviewWithSeam({});
    other.fixed_composite_registration.reset();
    Check(MakeSeamView(other, true).summary.empty() && !capture_detail::MakeSeamViewAnswer(other, run, true),
        "a report that is not shown has no summary line");
    // The sentence is the one of the live band, which passes the rules of the pipe as it is and says the word.
    Check(sentence.find("未確認") != std::string::npos && capture_detail::FitPipeTextOrEmpty(sentence) == sentence,
        "the unconfirmed sentence passes the rules of the pipe as it is");
}

// A list of sentences: each one fitted, an empty line kept where the list may have one, the list cut at the limit.
void SeamViewListsAreFittedAndCut() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    const std::string fixed(capture_detail::kUnshowableText);
    Check(capture_detail::FitPipeLines({"a plain sentence", "", "look at CAM-A", "at 12:30"}, true) ==
            std::vector<std::string>{"a plain sentence", "", fixed, fixed},
        "a numbers list keeps its empty lines and replaces a sentence the rules refuse");
    Check(capture_detail::FitPipeLines({"", "a plain sentence"}, false) == std::vector<std::string>{fixed, "a plain sentence"},
        "a list with no empty line replaces an empty one");
    const std::vector<std::string> twenty(20, "a plain sentence");
    Check(capture_detail::FitPipeLines(twenty, true).size() == kWpdAgentV3MaxRows && capture_detail::FitPipeLines(twenty, false).size() == kWpdAgentV3MaxRows,
        "a list is cut at the limit of the pipe");
    Check(capture_detail::FitPipeLines({}, true).empty(), "an empty list stays empty");

    // The numbers: lines a to t, of which d to m are the run of warnings. Ten other lines stay, six warnings fit, the last four are dropped.
    SeamView panel;
    for (char letter = 'a'; letter <= 't'; ++letter) panel.lines.push_back(std::string("line ") + letter);
    panel.warnings_first = 3;
    panel.warnings_count = 10;
    const auto kept = capture_detail::FitPipePanelLines(panel);
    Check(kept.size() == kWpdAgentV3MaxRows && kept[2] == "line c" && kept[3] == "line d" && kept[8] == "line i" && kept[9] == "line n" &&
            kept.back() == "line t",
        "the lines that are not warnings stay and the warnings are cut from their end");
    panel.lines.insert(panel.lines.begin() + 5, std::string{});
    panel.warnings_count = 11;
    const auto spaced = capture_detail::FitPipePanelLines(panel);
    Check(spaced.size() == kWpdAgentV3MaxRows && spaced[5].empty(), "an empty line of the numbers stays empty");
    panel.warnings_first = 30;
    const auto outside = capture_detail::FitPipePanelLines(panel);
    Check(outside.size() == kWpdAgentV3MaxRows && outside.front() == "line a" && outside.back() == "line o",
        "a run that is not inside the lines counts as no warnings and the list is cut at the limit from its end");
    panel.warnings_first = 0;
    panel.warnings_count = panel.lines.size();
    Check(capture_detail::FitPipePanelLines(panel).size() == kWpdAgentV3MaxRows, "a list that is all warnings is cut at the limit");
    Check(capture_detail::FitPipePanelLines(SeamView{}).empty(), "no numbers stay no numbers");
}

// A result that holds a composite image says that the composite is unconfirmed (ADR-0050): one row of the kind "unconfirmed" with the sentence
// of the live composite band, the second row, right after the result sentence. A result that holds no composite image never has the row.
void RequireUnconfirmedRow(const WpdAgentV3Result& result, std::string_view what) {
    const auto count = std::ranges::count_if(result.rows, [](const auto& row) { return row.kind == "unconfirmed"; });
    Require(result.kind == WpdAgentV3ResultKind::Composite && std::ranges::any_of(result.images,
        [](const auto& image) { return image.role == WpdAgentV3ImageRole::Composite; }), "the result holds a composite image", what);
    Require(count == 1 && result.rows.size() >= 2U && result.rows[0].kind == "result" && result.rows[1].kind == "unconfirmed" &&
        result.rows[1].text == capture_stage_text::AgentUnconfirmedRowText(),
        "a result with a composite image says unconfirmed once, in its second row, with the sentence of the live band", what);
    CheckResultRules(result, what);
}

void CompositeResultsSayUnconfirmed() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    using Reason = capture_stage_text::ResultReason;
    const auto sentence = capture_stage_text::AgentUnconfirmedRowText();
    Check(sentence.find("未確認") != std::string::npos && IsWpdAgentV3DisplayText(sentence) && capture_detail::FitPipeTextOrEmpty(sentence) == sentence,
        "the unconfirmed sentence says the word and passes the rules of the pipe as it is");

    // Through AddComposite, in every shape of a verified composite: the position corrected or kept, the three cases of the gate, with and
    // without the deadline, with and without the button, with no warning of the record and with every one.
    std::vector<m2::WarningCode> every_code;
    for (std::size_t i = 0; !m2::WarningCodeText(static_cast<m2::WarningCode>(i)).empty(); ++i) every_code.push_back(static_cast<m2::WarningCode>(i));
    std::size_t shapes = 0;
    std::size_t largest = 0;
    for (const auto gate : {GateCase::under_tolerance, GateCase::not_measured, GateCase::over_tolerance}) {
        for (const char* outcome : {"kept-by-hand", "corrected"}) {
            for (const auto& codes : {std::vector<m2::WarningCode>{}, every_code}) {
                for (const bool past_deadline : {false, true}) {
                    for (const bool estimate_button : {false, true}) {
                        const auto saved = SavedReview(gate, codes, outcome);
                        auto result = NewResult(past_deadline);
                        capture_detail::AddComposite(result, saved, estimate_button);
                        RequireUnconfirmedRow(result, std::string(outcome) + (codes.empty() ? " / no warning" : " / every warning") +
                            (past_deadline ? " / late" : "") + (estimate_button ? " / with the button" : ""));
                        ++shapes;
                        largest = std::max(largest, result.rows.size());
                    }
                }
            }
        }
    }
    Check(shapes == 48U, "every shape of a verified composite was made");
    // The rows that are added after AddComposite: the hold notice of the capture (always kept) and the settings warning of the session (kept
    // while the rows are under the limit). The largest result still fits the limit of 16 rows with both, so the limit drops none of them.
    Check(largest + 2U <= kWpdAgentV3MaxRows, "the largest composite result and the two rows added after it fit the limit of the rows");
    {
        auto full = NewResult();
        capture_detail::AddComposite(full, SavedReview(GateCase::not_measured, every_code), true);
        capture_detail::AppendRows(full, Reason::HoldNotice);
        full.rows.push_back({"settingsWarning", "settings"});
        Check(full.rows.size() <= kWpdAgentV3MaxRows && full.rows[1].kind == "unconfirmed", "the unconfirmed row stays the second row of the fullest result");
    }
    // A result without a composite image: every reason of the result sentences, and none of them has the row (the row is added by
    // AddComposite and by nothing else).
    for (const auto reason : {Reason::NoPhotograph, Reason::SaveUnavailable, Reason::CoverageShort, Reason::NoCondition, Reason::StoppedBeforeCapture,
            Reason::SettingsMismatch, Reason::RegistrationOrWriteHold, Reason::RecordingDestination, Reason::CaptureUncertain, Reason::Composite,
            Reason::CorrectedComposite, Reason::HoldNotice, Reason::Deadline}) {
        for (const auto& row : capture_stage_text::DescribeResult(reason)) Check(row.kind != "unconfirmed", "no sentence of the result table is the unconfirmed row");
        auto result = NewResult();
        capture_detail::AppendRows(result, reason);
        Check(result.images.empty() && result.kind != WpdAgentV3ResultKind::Composite &&
            std::ranges::none_of(result.rows, [](const auto& row) { return row.kind == "unconfirmed"; }),
            "a result without a composite image has no unconfirmed row");
    }
}

void FitPipeTextKeepsTheRules() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    const std::string letter = "\xE3\x81\x82";
    std::string long_text;
    for (int i = 0; i < 300; ++i) long_text += letter;
    // 300 characters of 3 bytes: cut at the last character boundary that leaves room for the 3 bytes of the ellipsis.
    const auto cut = capture_detail::FitPipeText(long_text);
    Check(cut.size() == 510U && cut.ends_with("\xE2\x80\xA6") && IsWpdAgentV3DisplayText(cut), "a long sentence is cut at a character boundary");
    std::string exact;
    for (int i = 0; i < 170; ++i) exact += letter;
    exact += "ab";
    Check(exact.size() == kWpdAgentMaxTextBytes && capture_detail::FitPipeText(exact) == exact, "a sentence of the limit is kept as it is");
    const auto one_over = capture_detail::FitPipeText(exact + "c");
    Check(one_over.size() <= kWpdAgentMaxTextBytes && one_over.ends_with("\xE2\x80\xA6") && IsWpdAgentV3DisplayText(one_over),
        "a sentence one byte over the limit is cut");
    const std::string fixed(capture_detail::kUnshowableText);
    Check(IsWpdAgentV3DisplayText(fixed), "the fixed sentence passes the rules");
    Check(capture_detail::FitPipeText("look at CAM-A") == fixed && capture_detail::FitPipeText("at 12:30") == fixed && capture_detail::FitPipeText("") == fixed,
        "a sentence the rules refuse becomes the fixed sentence");
    Check(capture_detail::FitPipeTextOrEmpty("look at CAM-B").empty() && capture_detail::FitPipeTextOrEmpty("a plain sentence") == "a plain sentence",
        "the same without the fixed sentence");
}

// ---- The result and the seam view answer are one answer of one saved composite (#351, #418, design 2.4 and 9) ----

// A saved review whose seam column of the record and the seam column of every row of the blend are the same number, as a loaded report has them.
m2::SavedStillReview ConsistentSavedReview(const std::vector<m2::WarningCode>& codes, GateCase gate = GateCase::under_tolerance) {
    auto saved = SavedReviewWithSeam(codes, gate);
    saved.fixed_composite_registration->seam_column = 1200;
    return saved;
}

std::vector<m2::WarningCode> EveryWarningCode() {
    std::vector<m2::WarningCode> codes;
    for (std::size_t i = 0; !m2::WarningCodeText(static_cast<m2::WarningCode>(i)).empty(); ++i) codes.push_back(static_cast<m2::WarningCode>(i));
    return codes;
}

// The seam column of the result is the column of the seam view; the registration rows of the result are the first lines of the numbers of the
// seam view, for an Agent with the estimate button and for one without. Both are made from the same record by the same shared function, so a
// sentence cannot be said in one place and not in the other (the dev review window and the operator app say the same sentence).
void ResultAndSeamViewAreMadeFromOneRecord() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    const std::string run = "run-100-2";
    for (const auto gate : {GateCase::under_tolerance, GateCase::not_measured, GateCase::over_tolerance}) {
        for (const bool estimate_button : {false, true}) {
            const auto saved = ConsistentSavedReview({}, gate);
            auto result = NewResult();
            capture_detail::AddComposite(result, saved, estimate_button);
            const auto answer = capture_detail::MakeSeamViewAnswer(saved, run, estimate_button);
            const auto what = std::string(estimate_button ? "with the button" : "without the button");
            Require(answer && answer->seam.available, "the seam view of a saved composite with a seam column is made", what);
            Require(result.seam_column == answer->seam.column && result.seam_column == 1200U,
                "the seam column of the result is the column of the seam view", what);
            const auto rows = RowTexts(result, "registration");
            Require(!rows.empty() && rows.size() <= answer->lines.size(), "the numbers have the registration rows", what);
            Require(std::equal(rows.begin(), rows.end(), answer->lines.begin()),
                "the registration rows of the result are the first lines of the numbers of the seam view", what);
            // Not only equal to each other: the lines are the status lines of the shared text for this Agent.
            const auto expected = capture_detail::FitPipeTextOrEmpty(ConfirmedPositionText(*saved.fixed_composite_registration, estimate_button, false));
            Require(expected.empty() || std::ranges::find(answer->lines, expected) != answer->lines.end(),
                "the sentence of the position is among the lines of the seam view", what);
        }
    }
    // The button changes the sentence of the position and nothing about the column.
    auto adjusted = ConsistentSavedReview({}, GateCase::over_tolerance);
    auto& record = *adjusted.fixed_composite_registration;
    record.condition_sha256 = std::string(64, '7');
    record.base_pose = {0.05, 0, 0, 0.5, 0, 0};
    record.registration.confirmed_position.emplace();
    record.registration.confirmed_position->mapping = m2::RegisteredMapping{{0.25, 0, 0, 1.5, 0, 0}, {}, std::nullopt};
    record.registration.confirmed_position->source = m2::ConfirmedPositionSource::auto_button;
    record.registration.confirmed_position->condition_sha256 = record.condition_sha256;
    record.registration.confirmed_check = m2::ConfirmedPositionCheck{true, 1.5};
    record.registration.level.level = m2::GeometryLevel::confirmed;
    record.registration.gate.state = m2::registration_gate::GateState::fail;
    const auto with_button = capture_detail::MakeSeamViewAnswer(adjusted, run, true);
    const auto without_button = capture_detail::MakeSeamViewAnswer(adjusted, run, false);
    Check(with_button && without_button && with_button->seam.column == without_button->seam.column &&
        with_button->seam.crops.size() == without_button->seam.crops.size() && with_button->lines != without_button->lines &&
        std::ranges::none_of(without_button->lines, NamesTheEstimateButton),
        "the estimate button changes the sentences of the numbers and not the seam");
}

// Every warning of the record makes the numbers longer than the pipe takes. The cut drops warnings only: the brightness line and the colour line
// of the blend stay (design 2.4), and the numbers stay within the limit.
void ManyWarningsKeepTheBrightnessAndColourLines() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    const std::string run = "run-100-2";
    const auto codes = EveryWarningCode();
    for (const bool measured : {true, false}) {
        auto saved = ConsistentSavedReview(codes);
        saved.blend->color.mode = m2::ColorMatchMode::rgb_paper;
        saved.blend->color.global_measured = measured;
        saved.blend->color.global_gain = {1.021, 0.982, 1.013};
        saved.blend->color.paper_cells = 1234;
        const auto what = std::string(measured ? "colour measured" : "colour not measured");
        const auto uncut = MakeSeamView(saved, true, false);
        const auto answer = capture_detail::MakeSeamViewAnswer(saved, run, true);
        Require(uncut.lines.size() > kWpdAgentV3MaxRows, "the premise: the numbers of every warning are over the limit", what);
        Require(answer && answer->lines.size() <= kWpdAgentV3MaxRows && CheckWpdAgentV3SeamView(*answer) == nullptr,
            "the cut numbers are within the limit and pass the rules", what);
        const auto& lines = answer->lines;
        const auto brightness = std::ranges::find_if(lines, [](const auto& line) { return line.starts_with(seam_view_text::kBrightnessRatioHead); });
        const auto colour = std::ranges::find_if(lines, [](const auto& line) { return line.starts_with(seam_view_text::kColorRatioHead); });
        Require(brightness != lines.end(), "the brightness line stays after the cut", what);
        Require(colour != lines.end(), "the colour line stays after the cut", what);
        Require(brightness < colour && colour + 1 == lines.end(), "the colour line is the last line, after the brightness line", what);
        Require(*colour != std::string(capture_detail::kUnshowableText) && *brightness != std::string(capture_detail::kUnshowableText),
            "the two lines are not replaced by the fixed sentence", what);
        Require(measured == (colour->find(std::string(seam_view_text::kColorRatioNotMeasured)) == std::string::npos),
            "the colour line says whether the ratio was measured", what);
        Require(!measured || colour->find("1234") != std::string::npos, "the colour line carries the number of paper cells", what);
        // The first status line and the first warning stay: the cut is from the end of the run of the warnings.
        Require(!lines.empty() && lines.front() == capture_detail::FitPipeText(uncut.lines.front()),
            "the first status line stays", what);
        Require(lines.size() > uncut.lines.size() - uncut.warnings_count, "some of the warnings stay besides the lines that are not warnings", what);
    }
}

// What the Agent writes for seamView is read by the reader of the client, and the reader gives back the same answer: in a record with a seam, one
// with every warning and the colour line, one for each button, and a composite without a seam column.
void SeamViewAnswerIsReadByTheReaderOfTheClient() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    const std::string run = "run-100-2";
    const std::string request = "wd-0901";
    auto many = ConsistentSavedReview(EveryWarningCode());
    many.blend->color.mode = m2::ColorMatchMode::rgb_paper;
    many.blend->color.global_measured = true;
    many.blend->color.paper_cells = 1234;
    auto without_seam = ConsistentSavedReview({});
    without_seam.blend.reset();
    struct Case {
        const char* what;
        m2::SavedStillReview saved;
        bool estimate_button;
    };
    const std::vector<Case> cases{
        {"a seam, without the button", ConsistentSavedReview({}), false},
        {"a seam, with the button", ConsistentSavedReview({}), true},
        {"every warning and the colour line", many, true},
        {"no seam column", without_seam, true},
    };
    for (const auto& item : cases) {
        const auto answer = capture_detail::MakeSeamViewAnswer(item.saved, run, item.estimate_button);
        Require(answer && answer->present, "the answer is made", item.what);
        const auto json = BuildWpdAgentV3SeamViewResponse(request, *answer);
        const auto read = ParseWpdAgentV3Response(json, WpdAgentV3ResponseExpectation::ForSeamView(request));
        Require(read.ok && read.response.success, "the reader of the client reads what the Agent wrote", item.what);
        const auto* view = std::get_if<WpdAgentV3SeamView>(&read.response.payload);
        Require(view != nullptr && view->present, "the payload is a seam view that is present", item.what);
        Require(view->run_id == answer->run_id && view->jpeg_sha256 == answer->jpeg_sha256 && view->width == answer->width &&
                view->height == answer->height && view->title == answer->title && view->lines == answer->lines &&
                view->help == answer->help && view->summary == answer->summary && view->labels.open == answer->labels.open &&
                view->notices.crops_shown == answer->notices.crops_shown,
            "the reader gives back the answer of the Agent: identity, size and sentences", item.what);
        Require(view->seam.available == answer->seam.available && view->seam.column == answer->seam.column &&
                view->seam.point.x.lexeme == answer->seam.point.x.lexeme && view->seam.point.y.lexeme == answer->seam.point.y.lexeme &&
                view->seam.crops.size() == answer->seam.crops.size() && view->cell.width == answer->cell.width &&
                view->cell.height == answer->cell.height && view->cell.gap == answer->cell.gap,
            "the reader gives back the seam: column, point, crops and cell", item.what);
        for (std::size_t slot = 0; slot < view->seam.crops.size(); ++slot) {
            const auto& read_crop = view->seam.crops[slot];
            const auto& written = answer->seam.crops[slot];
            Require(read_crop.slot == written.slot && read_crop.left == written.left && read_crop.top == written.top &&
                    read_crop.width == written.width && read_crop.height == written.height && read_crop.seam_index == written.seam_index &&
                    read_crop.label == written.label,
                "the reader gives back each crop", item.what);
        }
        // The identity of the answer is the identity a reader checks against the result before it opens the window.
        const auto other = ParseWpdAgentV3Response(json, WpdAgentV3ResponseExpectation::ForSeamView("wd-0902"));
        Require(!other.ok, "an answer of another request is not read", item.what);
    }
}

// ---- One-camera capture (#351, A1a) ----
// RunWpdAgentStillCaptureOne on two synthetic bodies (no camera, no device). The first body is CAM-A and the second is CAM-B. Both bodies
// say each command to one trace, "<tag>:<opcode>[(<argument>)]" with the tag A or B, so that the commands of a capture can be read in order.

using RowList = std::vector<std::pair<std::string, std::string>>;

RowList RowsOfResult(const WpdAgentV3Result& result) {
    RowList rows;
    for (const auto& row : result.rows) rows.emplace_back(std::string(row.kind), std::string(row.text));
    return rows;
}

RowList RowsOfReason(capture_stage_text::ResultReason reason) {
    RowList rows;
    for (auto& row : capture_stage_text::DescribeResult(reason)) rows.emplace_back(std::string(row.kind), std::string(row.text));
    return rows;
}

bool HasAllRows(const RowList& all, const RowList& wanted) {
    return std::ranges::all_of(wanted, [&](const auto& row) { return std::ranges::find(all, row) != all.end(); });
}

// The first entry for the command `entry` ("<tag>:<opcode>"), with or without an argument (the shutter is sent as "<tag>:90c0(ffffffff)").
std::size_t TraceIndex(const std::vector<std::string>& trace, std::string_view entry) {
    for (std::size_t i = 0; i < trace.size(); ++i) {
        if (trace[i] == entry || (trace[i].starts_with(entry) && trace[i][entry.size()] == '(')) return i;
    }
    return std::string::npos;
}

std::size_t TraceCount(const std::vector<std::string>& trace, std::string_view start) {
    return static_cast<std::size_t>(std::ranges::count_if(trace, [&](const std::string& entry) { return entry.starts_with(start); }));
}

std::size_t LineCount(const std::vector<std::string>& lines, std::string_view part) {
    return static_cast<std::size_t>(std::ranges::count_if(lines, [&](const std::string& line) { return line.find(part) != std::string::npos; }));
}

// The number of entries of a folder (the archived hold records of the holds folder, #460).
std::size_t EntryCount(const fs::path& folder) {
    return static_cast<std::size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator{}));
}

std::size_t PropertyIndexOf(std::uint32_t code) {
    return static_cast<std::size_t>(FindProductCaptureProperty(code) - kProductCaptureProperties.data());
}

using BodySettings = std::array<WpdAgentCaptureSettingsValues, 2>;

class OneCameraRig {
public:
    OneCameraRig() : root(records::TrustedRecordRoot::ForKnownFolder()) {
        (void)records::EnsureRootFolders(root);
        const auto initial = ReadCameraHolds(holds, Location(), aliases, digest);
        Check(initial.holds_readable && initial.holds.size() == 1, "a new record root has its initial hold");
        const auto& hold = initial.holds.front();
        Check(ReleaseCameraHold(holds, Location(), aliases, digest, hold.hold_serial, false, true, hold.recovery) ==
            ReleaseCameraHoldResult::released, "the initial hold is acknowledged");
        const auto& originals = Originals();
        for (std::size_t i = 0; i < body.size(); ++i) {
            body[i].tag = i == 0 ? 'A' : 'B';
            body[i].trace = &trace;
            body[i].jpeg = originals[i];
            body[i].capture_setting = [this, i](DWORD code) -> std::vector<unsigned char> {
                for (const auto& [changed_code, bytes] : changed[i]) {
                    if (changed_code == code) return bytes;
                }
                switch (code) {
                case 0x500e: return {1, 0};
                case 0xd054: return {0};
                case 0x500f: return {100, 0};
                case 0x500d: return {125, 0, 0, 0};
                case 0x5007: return {32, 3};
                case 0x5005: return {2, 0};
                case 0x500b: return {2, 0};
                default: throw std::runtime_error("unexpected synthetic setting");
                }
            };
        }
        io.current_registration_digest = [this] { return current_digest.empty() ? digest : current_digest; };
        io.settings_write_hold = [this] { return settings_hold; };
        io.log = [this](std::string_view line) {
            lines.emplace_back(line);
            if (on_line) on_line(line);
        };
        io.verified_review = [this](const m2::SavedFixedCompositeRegistration&) { ++verified_reviews; };
        io.open = [this](std::string_view alias, ProductCaptureSession phase) {
            Check(alias == "CAM-A" || alias == "CAM-B", "camera opening uses a registered alias");
            const std::size_t index = alias == "CAM-A" ? 0 : 1;
            Check(!opened[index], "each camera has only one active session");
            if (on_open) on_open(index, phase);
            opened[index] = true;
            ++opens[index][phase == ProductCaptureSession::Preflight ? 0 : 1];
            body[index].recording_media.front() = media_refusal == std::pair{index, phase} ? 0 : 1;
            return WpdAgentStillPort{
                [this, index](auto* command) {
                    auto reply = body[index].Emulate(command);
                    DWORD command_id{};
                    if (body[index].current_operation == 0x1009 && reply.results &&
                        command->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &command_id) == S_OK &&
                        command_id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid) {
                        Check(reply.results->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64 * 1024) == S_OK,
                            "synthetic object returns a practical transfer chunk size");
                    }
                    return reply;
                },
                [this, index] { return opened[index]; },
                [this, index] {
                    opened[index] = false;
                    ++closed[index];
                    if (on_close) on_close(index);
                    // The close of the session that exposes (the second one of a body) can be made to fail.
                    return !(fail_capture_close[index] && opens[index][1] != 0);
                }};
        };
    }
    OneCameraRig(const OneCameraRig&) = delete;
    OneCameraRig& operator=(const OneCameraRig&) = delete;

    [[nodiscard]] records::HoldsLocation Location() const { return records::HoldsLocation::From(root); }

    // The original of each body: a JPEG of its own, made once for the whole test.
    [[nodiscard]] const std::array<std::vector<unsigned char>, 2>& Originals() const {
        static const auto originals = [&] {
            std::array<std::vector<unsigned char>, 2> made;
            for (std::size_t i = 0; i < made.size(); ++i) {
                const auto input = sandbox.Path() / (aliases[i] + ".jpg");
                synthetic::WriteJpeg(input, synthetic::Flat(i == 0 ? 128 : 129));
                made[i] = synthetic::ReadBytes(input);
                Check(!made[i].empty(), "a synthetic original was encoded");
            }
            Check(made[0] != made[1], "the two synthetic originals can be told apart");
            return made;
        }();
        return originals;
    }

    [[nodiscard]] std::string NextRun() { return "run-200-" + std::to_string(++run_count); }

    // `placement`: the placement of the two bodies that the frozen view was drawn with (#466); empty is today's (CAM-A on the left).
    WpdAgentStillCaptureCompletion RunOne(int target, WpdAgentCapturePurpose purpose = WpdAgentCapturePurpose::one_camera,
        std::optional<m2::RigPlacement> placement = std::nullopt) {
        last_run = NextRun();
        WpdAgentStillCaptureControl control;
        running_control = &control;
        WpdAgentStillCaptureRequest request{records::RunId::Check(last_run).value(), {"CAM-A", "CAM-B"}, digest,
            WpdAgentStillClock::now() + std::chrono::seconds{30}, setup, purpose, target};
        request.rig_placement = placement;
        auto completion = RunWpdAgentStillCaptureOne(request, io, root, holds, control);
        running_control = nullptr;
        return completion;
    }

    // A one-camera capture of a registration of which only the bodies in `present` were found when Live View started (#460).
    WpdAgentStillCaptureCompletion RunOnePresent(int target, std::array<bool, 2> present) {
        last_run = NextRun();
        WpdAgentStillCaptureControl control;
        running_control = &control;
        const WpdAgentStillCaptureRequest request{records::RunId::Check(last_run).value(), {"CAM-A", "CAM-B"}, digest,
            WpdAgentStillClock::now() + std::chrono::seconds{30}, setup, WpdAgentCapturePurpose::one_camera, target, present};
        auto completion = RunWpdAgentStillCaptureOne(request, io, root, holds, control);
        running_control = nullptr;
        return completion;
    }

    // `purpose`: a pair, or a shot of a calibration (both bodies, the same transaction).
    WpdAgentStillCaptureCompletion RunPair(WpdAgentCapturePurpose purpose = WpdAgentCapturePurpose::pair) {
        last_run = NextRun();
        WpdAgentStillCaptureControl control;
        running_control = &control;
        const WpdAgentStillCaptureRequest request{records::RunId::Check(last_run).value(), {"CAM-A", "CAM-B"}, digest,
            WpdAgentStillClock::now() + std::chrono::seconds{30}, setup, purpose};
        auto completion = RunWpdAgentStillCapture(request, io, root, holds, control);
        running_control = nullptr;
        return completion;
    }

    void WriteApproval(const WpdAgentCaptureSettingsValues& left, const WpdAgentCaptureSettingsValues& right) {
        const auto text = WpdAgentCaptureApprovalRecord(digest, left, right);
        records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(text.begin(), text.end()),
            WpdAgentStillClock::now() + std::chrono::seconds{5});
    }

    void Approve(const BodySettings& settings) { WriteApproval(settings[0], settings[1]); }

    [[nodiscard]] bool HoldsEmpty() { return ReadCameraHolds(holds, Location(), aliases, digest).holds.empty(); }
    [[nodiscard]] unsigned Shutters() const { return static_cast<unsigned>(body[0].shutters + body[1].shutters); }

    void ResetCounts() {
        trace.clear();
        lines.clear();
        opens = {};
        closed = {};
        verified_reviews = 0;
    }

    CaptureSandbox sandbox;
    records::TrustedRecordRoot root;
    CameraHoldSession holds;
    const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
    const std::string digest = std::string(64, 'a');
    std::string current_digest;
    std::array<Fake, 2> body;
    std::vector<std::string> trace, lines;
    std::array<bool, 2> opened{};
    std::array<unsigned, 2> closed{};
    std::array<std::array<unsigned, 2>, 2> opens{};   // [body][0: the preflight session, 1: the capture session]
    std::array<std::vector<std::pair<DWORD, std::vector<unsigned char>>>, 2> changed;   // settings that a body reads other than the default
    std::optional<std::pair<std::size_t, ProductCaptureSession>> media_refusal;
    std::function<void(std::string_view)> on_line;
    std::function<void(std::size_t, ProductCaptureSession)> on_open;
    std::function<void(std::size_t)> on_close;                // called when a body's session is closed
    std::array<bool, 2> fail_capture_close{};                 // the close of the capture session of a body is not confirmed
    WpdAgentStillCaptureControl* running_control{};           // the control of the capture that RunOne is running
    WpdAgentStillCaptureSetup setup;                          // what the requests carry as their setup (#463: the placement); empty by default
    unsigned verified_reviews{};
    bool settings_hold{};
    std::string last_run;
    WpdAgentStillCaptureBoundaries io;

private:
    unsigned run_count{};
};

// The settings that both bodies read by default, as a capture reports them: read once from a refused run, and used by every case after it.
// The approval no longer stops a capture (#458): the run is stopped by a settings write hold that rises when the first preflight opens, after
// which the preflight of both bodies still reads their settings and no shutter is sent.
const BodySettings& DefaultBodySettings() {
    static const BodySettings settings = [] {
        OneCameraRig rig;
        rig.on_open = [&rig](std::size_t, ProductCaptureSession) { rig.settings_hold = true; };
        const auto refused = rig.RunPair();
        Check(rig.Shutters() == 0, "the run that reads the default settings sends no shutter");
        Check(refused.settings && refused.settings->bodies[0] == refused.settings->bodies[1], "both bodies gave their settings");
        return refused.settings->bodies;
    }();
    return settings;
}

// What a capture may send to a body: the commands of the read-only preflight and the ones of the shot and the import. Nothing that writes a
// setting, moves the focus or starts the Live View.
bool OnlyAllowedCommands(const std::vector<std::string>& trace) {
    return std::ranges::all_of(trace, [](const std::string& entry) {
        for (const char* allowed : {"90c8", "90c7", "1015", "90c0", "1008", "1009"}) {
            if (entry.size() >= 6 && entry.compare(2, 4, allowed) == 0 && (entry.size() == 6 || entry[6] == '(')) return true;
        }
        return false;
    });
}

// The answers of the purposes: one table for the functions that answer for every purpose. A purpose that is added later changes the
// number of the table's rows and is answered here.
void OneCameraPurposeAnswers() {
    struct Row {
        WpdAgentCapturePurpose purpose;
        bool compose, tilt, review, calibration, one_camera;
    };
    constexpr std::array rows{
        Row{WpdAgentCapturePurpose::pair, true, true, true, false, false},
        Row{WpdAgentCapturePurpose::calibration_mat, false, false, false, true, false},
        Row{WpdAgentCapturePurpose::calibration_drawing, false, false, false, true, false},
        Row{WpdAgentCapturePurpose::calibration_decided, false, false, false, true, false},
        Row{WpdAgentCapturePurpose::one_camera, false, false, false, false, true},
    };
    Check(rows.size() == static_cast<std::size_t>(WpdAgentCapturePurpose::one_camera) + 1,
        "the table has a row for every purpose up to the last one");
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        Check(static_cast<std::size_t>(row.purpose) == i, "the rows of the table are in the order of the purposes");
        Check(ShouldComposeAtCapture(row.purpose) == row.compose, "ShouldComposeAtCapture answers for the purpose");
        Check(ShouldMeasureTilt(row.purpose) == row.tilt, "ShouldMeasureTilt answers for the purpose");
        Check(ShouldApplyVerifiedReview(row.purpose) == row.review, "ShouldApplyVerifiedReview answers for the purpose");
        Check(IsCalibrationCapture(row.purpose) == row.calibration, "IsCalibrationCapture answers for the purpose");
        Check(IsOneCameraCapture(row.purpose) == row.one_camera, "IsOneCameraCapture answers for the purpose");
    }
    static_assert(!IsCalibrationCapture(WpdAgentCapturePurpose::pair) && !IsCalibrationCapture(WpdAgentCapturePurpose::one_camera) &&
        IsCalibrationCapture(WpdAgentCapturePurpose::calibration_mat) && IsCalibrationCapture(WpdAgentCapturePurpose::calibration_drawing) &&
        IsCalibrationCapture(WpdAgentCapturePurpose::calibration_decided), "a one-camera capture is not a calibration shot");
}

// T4, T6, T7 (a saved capture), T8: the shot of one body, its result, its records and the commands it sent, for the target A and the target B.
void OneCameraSavesOnlyTheTarget() {
    const auto& defaults = DefaultBodySettings();
    for (const int target : {0, 1}) {
        const int other = 1 - target;
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.ResetCounts();
        std::optional<std::size_t> marks_at_first_open;
        std::optional<bool> run_mark_at_first_open;
        std::size_t commands_at_first_open{};
        rig.on_open = [&](std::size_t, ProductCaptureSession) {
            if (marks_at_first_open) return;
            const auto now = ReadCameraHolds(rig.holds, rig.Location(), rig.aliases, rig.digest);
            marks_at_first_open = now.holds_readable ? now.holds.size() : std::size_t{999};
            run_mark_at_first_open = fs::exists(rig.root.Path() / "pairs" / rig.last_run / "state" / "one-camera.json");
            commands_at_first_open = rig.trace.size();
        };
        const auto done = rig.RunOne(target);
        const std::string tag_target(1, target == 0 ? 'A' : 'B'), tag_other(1, other == 0 ? 'A' : 'B');
        const auto& alias = rig.aliases[target];

        // The commands: the shutter goes to the target once and to the other body never; the other body gets the read-only preflight only.
        Check(rig.body[target].shutters == 1 && rig.body[other].shutters == 0 &&
            TraceCount(rig.trace, tag_target + ":90c0") == 1 && TraceCount(rig.trace, tag_other + ":90c0") == 0,
            "one shutter, sent to the target only");
        Check(TraceCount(rig.trace, tag_other + ":1008") == 0 && TraceCount(rig.trace, tag_other + ":1009") == 0 &&
            TraceCount(rig.trace, tag_target + ":1009") == 1 && OnlyAllowedCommands(rig.trace),
            "the other body is not asked for an object, the target's object is read once, and no other command is sent");
        Check(rig.opens[other] == std::array<unsigned, 2>{1, 0} && rig.opens[target] == std::array<unsigned, 2>{1, 1} &&
            rig.closed[other] == 1 && rig.closed[target] == 2 && !rig.opened[0] && !rig.opened[1],
            "the other body is opened once for the preflight, the target twice, and every session is closed");
        const auto shutter_at = TraceIndex(rig.trace, tag_target + ":90c0");
        std::size_t other_last = 0;
        for (std::size_t i = 0; i < rig.trace.size(); ++i) {
            if (rig.trace[i].starts_with(tag_other + ":")) other_last = i;
        }
        const auto first_a = TraceIndex(rig.trace, "A:90c8"), first_b = TraceIndex(rig.trace, "B:90c8");
        Check(shutter_at != std::string::npos && other_last < shutter_at && first_a != std::string::npos && first_b != std::string::npos &&
            first_a < first_b, "both bodies are read, A first, before the shutter");
        std::size_t info_index = std::string::npos, object_index = std::string::npos;
        for (std::size_t i = shutter_at + 1; i < rig.trace.size(); ++i) {
            if (rig.trace[i].starts_with(tag_target + ":1008") && info_index == std::string::npos) info_index = i;
            if (rig.trace[i].starts_with(tag_target + ":1009") && object_index == std::string::npos) object_index = i;
        }
        Check(info_index != std::string::npos && object_index != std::string::npos && info_index < object_index,
            "after the shutter the target's object is described and then read");

        // T7: both aliases are held before the first command, and the mark of the run is already written then.
        Check(marks_at_first_open && *marks_at_first_open == 2 && run_mark_at_first_open && *run_mark_at_first_open &&
            commands_at_first_open == 0, "both holds and the mark of the run are written before the first command");
        Check(rig.HoldsEmpty(), "a saved capture clears both holds");

        // T6: the shape of the result.
        const auto folder = rig.root.Path() / "pairs" / rig.last_run;
        // The place of the original is written out as the string that the reader of the operator app builds: pairs/<run>/capture/<alias>/original.jpg.
        const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + alias + "/original.jpg");
        Check(done.result.camera_side == WpdAgentV3CameraSide::Complete && done.may_restart &&
            done.result.kind == WpdAgentV3ResultKind::OriginalsOnly && done.result.images.size() == 1 &&
            done.result.images.front().role == WpdAgentV3ImageRole::Original && done.result.images.front().camera_alias == alias &&
            done.result.images.front().bytes == fs::file_size(original) && done.result.images.front().sha256 == synthetic::Sha(original) &&
            synthetic::ReadBytes(original) == rig.body[target].jpeg,
            "the result has the one original of the target, with the size and the digest of the saved file");
        Check(done.result.choices == std::vector{WpdAgentV3Choice::Retake} && done.result.warnings.empty() && !done.result.seam_column &&
            !done.seam_view && done.mat_tilt_sources.empty() && !done.calibration && rig.verified_reviews == 0,
            "no composite, seam answer, tilt source, calibration end, verified review or choice but the retake");
        Check(done.one_camera && done.one_camera->target == target && done.one_camera->end == WpdAgentOneCameraEnd::saved &&
            done.run, "the completion says which body was shot and that its original was saved");
        Check(!done.settings && !done.shot_without_approval,
            "a one-camera capture keeps no settings and never says that its settings were not approved (#458)");
        const auto setting_reads = [&](const std::string& tag) {
            return TraceCount(rig.trace, tag + ":1015(0000500f)") + TraceCount(rig.trace, tag + ":1015(0000500d)");
        };
        Check(setting_reads(tag_other) == 0 && setting_reads(tag_target) >= 2,
            "the capture settings are read from the target only; the other body's preflight does not read them (#458)");
        std::vector<WpdAgentCameraStatus> cameras(2);
        cameras[0].alias = "CAM-A";
        cameras[1].alias = "CAM-B";
        Check(wpd_agent_v3_detail::CheckResult(done.result, cameras) == nullptr, "the agreement's rules for a result let the result through");

        // T8: the records.
        Check(!fs::exists(folder / "capture" / rig.aliases[other]) && !fs::exists(folder / "review"),
            "nothing is made for the other body, and no review folder is made");
        Check(synthetic::ReadText(folder / "state" / "one-camera.json") == wpd_agent_still_capture_detail::OneCameraRecordText(target),
            "the mark of the run names the target");
        Check(LineCount(rig.lines, "stage=shutter") == 1 && LineCount(rig.lines, "stage=original") == 1 &&
            LineCount(rig.lines, "stage=shutter outcome=acknowledged camera=" + alias) == 1 &&
            LineCount(rig.lines, "stage=merge") == 0, "the log says the shutter and the original of the target only, and no merge");
    }
}

// T5: where a pair capture refuses, a one-camera capture refuses with the same rows, and no shutter goes out anywhere. Since #458 that holds
// for a refusal of the target (or of no body: the registration, a settings write); a state of the other body alone does not stop a
// one-camera capture (OneCameraIgnoresTheOtherBodysState), and the approval stops neither.
void OneCameraRefusesWhereThePairRefuses() {
    const auto& defaults = DefaultBodySettings();
    struct Case {
        const char* what;
        std::function<void(OneCameraRig&)> arrange;
        int body;   // the body whose state refuses; -1 when the refusal is not a body's
    };
    const std::vector<Case> cases{
        {"a fixed setting that the left body reads wrong", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.changed[0].push_back({0xd054, {1}});
        }, 0},
        {"a fixed setting that the right body reads wrong", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.changed[1].push_back({0xd054, {1}});
        }, 1},
        {"a recording place that is not the SDRAM of the left body", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.media_refusal = std::pair{std::size_t{0}, ProductCaptureSession::Preflight};
        }, 0},
        {"a recording place that is not the SDRAM of the right body", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.media_refusal = std::pair{std::size_t{1}, ProductCaptureSession::Preflight};
        }, 1},
        {"Live View on in the left body", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.body[0].live_on = true;
        }, 0},
        {"Live View on in the right body", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.body[1].live_on = true;
        }, 1},
        {"a write of the camera settings in progress", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.settings_hold = true;
        }, -1},
        {"a map that is not the one the capture was asked for", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.current_digest = std::string(64, 'b');
        }, -1},
    };
    for (const auto& item : cases) {
        RowList pair_rows;
        auto pair_side = WpdAgentV3CameraSide::Complete;
        bool pair_holds_empty{};
        bool pair_may_restart{};
        {
            OneCameraRig rig;
            item.arrange(rig);
            const auto pair = rig.RunPair();
            Check(rig.Shutters() == 0 && pair.result.camera_side == WpdAgentV3CameraSide::NotSent && !pair.result.rows.empty(), item.what);
            pair_rows = RowsOfResult(pair.result);
            pair_side = pair.result.camera_side;
            pair_holds_empty = rig.HoldsEmpty();
            pair_may_restart = pair.may_restart;
            // A stop at the checks with no shutter, no hold and every session closed keeps the one start of Live View (#456).
            Check(pair_may_restart == pair_holds_empty, item.what);
        }
        for (const int target : {0, 1}) {
            if (item.body >= 0 && item.body != target) continue;   // the other body's state: OneCameraIgnoresTheOtherBodysState
            OneCameraRig rig;
            item.arrange(rig);
            const auto one = rig.RunOne(target);
            Check(rig.Shutters() == 0 && TraceCount(rig.trace, "A:90c0") == 0 && TraceCount(rig.trace, "B:90c0") == 0, item.what);
            Check(one.result.camera_side == pair_side && RowsOfResult(one.result) == pair_rows && one.result.images.empty() &&
                one.result.kind == WpdAgentV3ResultKind::None && one.result.choices == std::vector{WpdAgentV3Choice::Retake} && one.may_restart == pair_may_restart,
                item.what);
            Check(one.one_camera && one.one_camera->target == target && one.one_camera->end == WpdAgentOneCameraEnd::not_captured, item.what);
            Check(!rig.opened[0] && !rig.opened[1] && rig.HoldsEmpty() == pair_holds_empty, item.what);
        }
    }
}

// #458: the commands that a body was sent, in order, without its tag ("<tag>:<opcode>[(<argument>)]" in the trace).
std::vector<std::string> CommandsSentTo(const std::vector<std::string>& trace, char tag) {
    std::vector<std::string> commands;
    for (const auto& entry : trace) {
        if (entry.size() > 2 && entry[0] == tag) commands.push_back(entry.substr(2));
    }
    return commands;
}

// #458: a capture that a body refuses by its own state before any shutter (Live View on, another quality or size, no focus, or the same
// refusal at the recheck before the exposure) has read the notices of that body to their end once, so that no hold is left: the result
// offers the retake and Live View may start again. The refusal is still the refusal of the state, and the only commands that are added are
// two reads of the notices (0x90C7). A notice of an image or of a card that this last read returns still leaves the hold.
void CaptureRefusedByTheStateOfABodyLeavesNoHold() {
    const auto& defaults = DefaultBodySettings();
    const std::string ready = "90c8", live = "1015(0000d1a2)", quality = "1015(00005004)", size = "1015(00005003)", events = "90c7";
    struct Case {
        const char* what;
        std::function<void(Fake&)> arrange;
        std::vector<std::string> commands;   // what the refused body is sent
    };
    const std::vector<Case> cases{
        {"Live View on", [](Fake& body) { body.live_on = true; }, {ready, live, events, events}},
        {"another quality", [](Fake& body) { body.bad_quality = true; }, {ready, live, quality, events, events}},
        {"another size", [](Fake& body) { body.wrong_size = true; }, {ready, live, quality, size, events, events}},
        {"no focus", [](Fake& body) { body.out_of_focus_before_shutter = true; }, {ready, events, events}},
    };
    const auto run = [](OneCameraRig& rig, int target) { return target < 0 ? rig.RunPair() : rig.RunOne(target); };
    for (const auto& item : cases) {
        for (const int refused : {0, 1}) {
            for (const int target : {-1, 0, 1}) {
                // The state of the other body of a one-camera capture does not stop it (#458): OneCameraIgnoresTheOtherBodysState.
                if (target >= 0 && target != refused) continue;
                OneCameraRig rig;
                rig.Approve(defaults);
                item.arrange(rig.body[refused]);
                const auto done = run(rig, target);
                Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !rig.opened[0] && !rig.opened[1],
                    item.what);
                Check(rig.HoldsEmpty() && done.may_restart, item.what);
                Check(CommandsSentTo(rig.trace, refused == 0 ? 'A' : 'B') == item.commands && OnlyAllowedCommands(rig.trace) &&
                    TraceCount(rig.trace, "A:90c0") == 0 && TraceCount(rig.trace, "B:90c0") == 0, item.what);
            }
        }
    }
    // The refusal at the recheck, in the session that is opened for the exposure.
    for (const int target : {-1, 0, 1}) {
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.on_open = [&rig](std::size_t index, ProductCaptureSession phase) {
            if (phase == ProductCaptureSession::Capture) rig.body[index].live_on = true;
        };
        const auto done = run(rig, target);
        Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !rig.opened[0] && !rig.opened[1] &&
            rig.HoldsEmpty() && done.may_restart, "a refusal at the recheck leaves no hold");
    }
    // A notice of an image or of a card in the read after the refusal still holds the camera, and says that the start is not kept.
    for (const std::uint16_t code : {std::uint16_t{0xc101}, std::uint16_t{0x4002}}) {
        for (const int refused : {0, 1}) {
            for (const int target : {-1, 0, 1}) {
                std::vector<WpdStillEvent> queue;
                queue.push_back({code, 123});
                OneCameraRig rig;
                rig.Approve(defaults);
                rig.body[refused].live_on = true;
                rig.body[refused].camera_queue = &queue;
                const auto done = run(rig, target);
                Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !rig.HoldsEmpty() && !done.may_restart,
                    "a notice read after the refusal keeps the hold");
            }
        }
    }
}

// #458: a capture that stopped at its check says, for each body that the check refused, why. One row follows the reason for each refused
// body, with the word for the body's place and the sentence that the development window says for the same refusal. A pair capture and a
// one-camera capture of either body say the same rows. Each row passes the pipe's rules for a displayed sentence (no alias, at most 512
// bytes, no "N:M", no backslash or "//") and the result stays within the 16 rows of a result.
RowList RefusalRows(const std::vector<std::pair<std::size_t, std::string>>& bodies) {
    RowList rows;
    for (const auto& [body, sentence] : bodies) {
        rows.emplace_back(std::string(still_preflight_text::kRowKinds[body]),
            std::string(still_preflight_text::kBodyWords[body]) + "：" + sentence);
    }
    return rows;
}

// What a capture that was refused at its check says: the rows of the reason, then the rows of the refusals, then the hold row when the
// capture left a hold.
RowList ExpectedStoppedRows(OneCameraRig& rig, capture_stage_text::ResultReason reason, const RowList& refusals) {
    auto rows = RowsOfReason(reason);
    rows.insert(rows.end(), refusals.begin(), refusals.end());
    if (!rig.HoldsEmpty()) {
        const auto hold = RowsOfReason(capture_stage_text::ResultReason::HoldNotice);
        rows.insert(rows.end(), hold.begin(), hold.end());
    }
    return rows;
}

void CheckRefusalRowRules(const WpdAgentV3Result& result, const char* what) {
    std::vector<WpdAgentCameraStatus> cameras(2);
    cameras[0].alias = "CAM-A";
    cameras[1].alias = "CAM-B";
    Check(result.rows.size() <= kWpdAgentV3MaxRows, what);
    Check(wpd_agent_v3_detail::CheckResult(result, cameras) == nullptr, what);
    for (const auto& row : result.rows) {
        Check(IsWpdAgentV3DisplayText(row.text) && row.text.size() <= kWpdAgentMaxTextBytes && !WpdAgentV2TextMentionsCameraAlias(row.text) &&
            row.text.find('\\') == std::string::npos && row.text.find("//") == std::string::npos, what);
    }
}

void CaptureThatStoppedAtItsCheckNamesTheBodyThatRefused() {
    const auto& defaults = DefaultBodySettings();
    struct Case {
        const char* what;
        std::function<void(OneCameraRig&)> arrange;
        std::vector<std::pair<std::size_t, std::string>> refused;
    };
    // #466: each row says the refusal and what to do next (RefusalActionDraft). The focus row names the focus button of its own side.
    const std::string quality = "画質が JPEG Fine になっていません。カメラ本体で画質を JPEG Fine にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません";
    const std::string size = "画像サイズが L になっていません。カメラ本体で画像サイズを L にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません";
    const std::string live = "ライブビューが止まり切っていませんでした。カメラ本体でライブビューが入っていないか確かめ、入っていれば止めてから、もう一度［撮影］を押してください";
    const std::string focus_left = "ピントが合っていないと本体が答えました。［左AF］でピントを合わせてから、もう一度［撮影］を押してください";
    const std::string focus_right = "ピントが合っていないと本体が答えました。［右AF］でピントを合わせてから、もう一度［撮影］を押してください";
    const std::vector<Case> cases{
        {"the quality of the left body", [&](OneCameraRig& rig) { rig.Approve(defaults); rig.body[0].bad_quality = true; }, {{0, quality}}},
        {"the image size of the right body", [&](OneCameraRig& rig) { rig.Approve(defaults); rig.body[1].wrong_size = true; }, {{1, size}}},
        {"Live View on in the left body", [&](OneCameraRig& rig) { rig.Approve(defaults); rig.body[0].live_on = true; }, {{0, live}}},
        {"Live View on in the right body", [&](OneCameraRig& rig) { rig.Approve(defaults); rig.body[1].live_on = true; }, {{1, live}}},
        {"the focus of the left body", [&](OneCameraRig& rig) { rig.Approve(defaults); rig.body[0].out_of_focus_before_shutter = true; }, {{0, focus_left}}},
        {"the focus of the right body", [&](OneCameraRig& rig) { rig.Approve(defaults); rig.body[1].out_of_focus_before_shutter = true; }, {{1, focus_right}}},
        {"the quality of both bodies", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.body[0].bad_quality = true;
            rig.body[1].bad_quality = true;
        }, {{0, quality}, {1, quality}}},
        {"two different refusals", [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            rig.body[0].live_on = true;
            rig.body[1].wrong_size = true;
        }, {{0, live}, {1, size}}},
        // No approval is needed to be refused at the check, and the refusal says nothing about the approval.
        {"the quality of the left body, before any approval", [](OneCameraRig& rig) { rig.body[0].bad_quality = true; }, {{0, quality}}},
    };
    for (const auto& item : cases) {
        RowList pair_rows;
        {
            OneCameraRig rig;
            item.arrange(rig);
            const auto pair = rig.RunPair();
            Check(rig.Shutters() == 0 && pair.result.camera_side == WpdAgentV3CameraSide::NotSent && pair.result.images.empty(), item.what);
            pair_rows = RowsOfResult(pair.result);
            const auto expected = ExpectedStoppedRows(rig, capture_stage_text::ResultReason::StoppedBeforeCapture, RefusalRows(item.refused));
            Check(pair_rows == expected, item.what);
            Check(pair.result.choices == std::vector{WpdAgentV3Choice::Retake}, item.what);
            CheckRefusalRowRules(pair.result, item.what);
        }
        // #458 OneCameraRefusalRowsNameOnlyTheTarget: a one-camera capture stops only for the target's state, and its rows name the target
        // alone; the other body's state of the table is set aside, gets no row, and does not stop a capture of the other body.
        for (const int target : {0, 1}) {
            std::vector<std::pair<std::size_t, std::string>> of_target;
            for (const auto& refusal : item.refused)
                if (refusal.first == static_cast<std::size_t>(target)) of_target.push_back(refusal);
            OneCameraRig rig;
            item.arrange(rig);
            const auto one = rig.RunOne(target);
            if (of_target.empty()) {
                Check(rig.Shutters() == 1 && rig.body[target].shutters == 1 &&
                    std::ranges::none_of(one.result.rows, [](const WpdAgentV3Row& row) { return row.kind.starts_with("refusal"); }), item.what);
                continue;
            }
            const auto expected = ExpectedStoppedRows(rig, capture_stage_text::ResultReason::StoppedBeforeCapture, RefusalRows(of_target));
            Check(rig.Shutters() == 0 && RowsOfResult(one.result) == expected, item.what);
            Check(of_target.size() != item.refused.size() || RowsOfResult(one.result) == pair_rows, item.what);
            CheckRefusalRowRules(one.result, item.what);
        }
    }

    // A body that passed the check and refused only at the recheck right before the shutter says why in the same way. The left body's
    // capture session is the one that reads the focus as lost (for a one-camera capture, the target's).
    for (const int target : {-1, 0, 1}) {
        OneCameraRig rig;
        rig.Approve(defaults);
        const std::size_t refused = target == 1 ? 1U : 0U;
        rig.on_open = [&rig, refused](std::size_t index, ProductCaptureSession phase) {
            if (phase == ProductCaptureSession::Capture && index == refused) rig.body[index].out_of_focus_before_shutter = true;
        };
        const auto completion = target < 0 ? rig.RunPair() : rig.RunOne(target);
        Check(rig.Shutters() == 0 && completion.result.camera_side == WpdAgentV3CameraSide::NotSent, "the recheck refused before any shutter");
        Check(rig.opens[refused][0] == 1U && rig.opens[refused][1] == 1U, "the body passed the check and was opened for the recheck");
        const auto expected = ExpectedStoppedRows(rig, capture_stage_text::ResultReason::StoppedBeforeCapture, RefusalRows({{refused, refused == 1U ? focus_right : focus_left}}));
        Check(RowsOfResult(completion.result) == expected, "the recheck's refusal is said in the result");
        CheckRefusalRowRules(completion.result, "the recheck's refusal");
    }
}

// No row is added where the check did not refuse a body for a reason of its own: a check that passed and stopped for a settings write that
// rose meanwhile, a stop before any body was opened, and a recording destination that the other body's row does not cover. A body refused by
// the recording destination keeps the row that the result has always had for it, and the other body's own refusal is said beside it.
void CaptureThatStoppedForAnotherReasonAddsNoRefusalRow() {
    const auto& defaults = DefaultBodySettings();
    const auto no_refusal_rows = [](const WpdAgentV3Result& result) {
        return std::ranges::none_of(result.rows, [](const WpdAgentV3Row& row) { return row.kind.starts_with("refusal"); });
    };
    {
        OneCameraRig rig;   // both bodies pass the check; a settings write hold rises while the check runs
        rig.Approve(defaults);
        rig.on_open = [&rig](std::size_t, ProductCaptureSession) { rig.settings_hold = true; };
        const auto pair = rig.RunPair();
        Check(rig.Shutters() == 0 && no_refusal_rows(pair.result), "no refusal row when the check passed");
        Check(RowsOfResult(pair.result) == ExpectedStoppedRows(rig, capture_stage_text::ResultReason::RegistrationOrWriteHold, {}),
            "a stop for the settings write says only what it says");
    }
    {
        OneCameraRig rig;   // a write of the camera settings in progress: no body is opened
        rig.Approve(defaults);
        rig.settings_hold = true;
        const auto pair = rig.RunPair();
        Check(rig.Shutters() == 0 && !rig.opened[0] && !rig.opened[1] && no_refusal_rows(pair.result), "no refusal row before any body was opened");
        Check(RowsOfResult(pair.result) == ExpectedStoppedRows(rig, capture_stage_text::ResultReason::StoppedBeforeCapture, {}),
            "a stop before any check says only what it always said");
    }
    {
        OneCameraRig rig;   // the recording destination of the left body only
        rig.Approve(defaults);
        rig.media_refusal = std::pair{std::size_t{0}, ProductCaptureSession::Preflight};
        const auto pair = rig.RunPair();
        Check(rig.Shutters() == 0 && no_refusal_rows(pair.result), "the recording destination has its own row, and no refusal row");
        Check(RowsOfResult(pair.result) == ExpectedStoppedRows(rig, capture_stage_text::ResultReason::RecordingDestination, {}),
            "the recording destination says what it always said");
    }
    {
        OneCameraRig rig;   // the recording destination of the left body, the quality of the right body
        rig.Approve(defaults);
        rig.media_refusal = std::pair{std::size_t{0}, ProductCaptureSession::Preflight};
        rig.body[1].bad_quality = true;
        const auto pair = rig.RunPair();
        Check(rig.Shutters() == 0, "no shutter");
        Check(RowsOfResult(pair.result) == ExpectedStoppedRows(rig, capture_stage_text::ResultReason::RecordingDestination,
            RefusalRows({{1, "画質が JPEG Fine になっていません。カメラ本体で画質を JPEG Fine にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません"}})), "the right body's own refusal is said beside the recording destination row");
        CheckRefusalRowRules(pair.result, "the recording destination and a refusal");
    }
}

// The rows of every refusal of the table, for each body and for every pair of bodies, made by the function the capture calls, on a pair that
// the check refused or the recheck refused. A pair that was exposed, that completed, or whose reason is not one of the two gets no row, and
// a result that is nearly full takes as many rows as fit and drops none of its own.
void CheckRefusalRowsCoverEveryKindAndRespectTheLimits() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    using Kind = StillPreflightKind;
    const auto id = records::RunId::Check("run-200-1").value();
    const std::vector<Kind> kinds{Kind::None, Kind::Event, Kind::LiveViewOn, Kind::Quality, Kind::Size, Kind::RecordingMedia, Kind::NotSettled,
        Kind::NotReady, Kind::OutOfFocus, Kind::Identity, Kind::Transport, Kind::Close, Kind::DeadlineStop, Kind::LiveViewOff};
    const auto refused_pair = [](Kind left, Kind right, std::optional<std::uint16_t> code = 0xc102) {
        VerifiedStillPair pair;
        const std::array<Kind, 2> kind{left, right};
        for (std::size_t i = 0; i < 2; ++i) {
            pair.preflight_checked[i] = true;
            pair.preflight[i].kind = kind[i];
            pair.preflight[i].event_code = kind[i] == Kind::Event ? code : std::nullopt;
            pair.preflight[i].closed = true;
            pair.preflight[i].ready = false;
        }
        return pair;
    };
    const auto has_row = [](Kind kind) { return kind != Kind::None && kind != Kind::RecordingMedia; };
    for (const auto left : kinds) {
        for (const auto right : kinds) {
            const auto pair = refused_pair(left, right);
            auto result = capture_detail::EmptyResult(id, capture_stage_text::ResultReason::StoppedBeforeCapture);
            const auto before = result.rows.size();
            capture_detail::AddCheckRefusalRows(result, pair, capture_stage_text::ResultReason::StoppedBeforeCapture);
            const auto added = result.rows.size() - before;
            Check(added == (has_row(left) ? 1U : 0U) + (has_row(right) ? 1U : 0U), "one row for each body that has a refusal of its own");
            CheckRefusalRowRules(result, "a row of the table");
            if (has_row(left) && has_row(right)) {
                Check(result.rows[before].kind == "refusalLeft" && result.rows[before + 1].kind == "refusalRight", "the left body's row comes first");
            }
        }
    }
    {
        // Not an unexposed refusal of the check: no row.
        auto exposed = refused_pair(Kind::Quality, Kind::Quality);
        exposed.shutter_dispatched[0] = true;
        auto uncertain = refused_pair(Kind::Quality, Kind::Quality);
        uncertain.holds[1].shutter_uncertain = true;
        auto complete = refused_pair(Kind::Quality, Kind::Quality);
        complete.complete = true;
        const auto passed = [] {
            VerifiedStillPair pair;
            for (std::size_t i = 0; i < 2; ++i) {
                pair.preflight_checked[i] = true;
                pair.preflight[i].ready = true;
                pair.preflight[i].closed = true;
            }
            return pair;
        }();
        for (const VerifiedStillPair* pair : std::initializer_list<const VerifiedStillPair*>{&exposed, &uncertain, &complete, &passed}) {
            auto result = capture_detail::EmptyResult(id, capture_stage_text::ResultReason::StoppedBeforeCapture);
            const auto before = result.rows.size();
            capture_detail::AddCheckRefusalRows(result, *pair, capture_stage_text::ResultReason::StoppedBeforeCapture);
            Check(result.rows.size() == before, "a pair that was exposed, completed or not refused gets no refusal row");
        }
        const auto refused = refused_pair(Kind::Quality, Kind::Size);
        for (const auto reason : {capture_stage_text::ResultReason::NoPhotograph, capture_stage_text::ResultReason::SaveUnavailable,
                 capture_stage_text::ResultReason::SettingsMismatch, capture_stage_text::ResultReason::RegistrationOrWriteHold,
                 capture_stage_text::ResultReason::CaptureUncertain, capture_stage_text::ResultReason::Composite,
                 capture_stage_text::ResultReason::HoldNotice, capture_stage_text::ResultReason::Deadline}) {
            auto result = capture_detail::EmptyResult(id, reason);
            const auto before = result.rows.size();
            capture_detail::AddCheckRefusalRows(result, refused, reason);
            Check(result.rows.size() == before, "a reason that is not a stop at the check gets no refusal row");
        }
        auto recording = capture_detail::EmptyResult(id, capture_stage_text::ResultReason::RecordingDestination);
        const auto recording_before = recording.rows.size();
        capture_detail::AddCheckRefusalRows(recording, refused, capture_stage_text::ResultReason::RecordingDestination);
        Check(recording.rows.size() == recording_before + 2U, "the recording destination's stop says what each body answered too");
        // #458: the other body of a one-camera capture whose own state was set aside did not stop the capture and gets no row.
        for (std::size_t other = 0; other < 2; ++other) {
            auto tolerated = refused_pair(Kind::Quality, Kind::Size);
            tolerated.preflight_tolerated[other] = true;
            auto result = capture_detail::EmptyResult(id, capture_stage_text::ResultReason::StoppedBeforeCapture);
            const auto before = result.rows.size();
            capture_detail::AddCheckRefusalRows(result, tolerated, capture_stage_text::ResultReason::StoppedBeforeCapture);
            Check(result.rows.size() == before + 1U && result.rows.back().kind == (other == 0 ? "refusalRight" : "refusalLeft"),
                "a body whose state was set aside gets no refusal row; the target's row is still said");
        }
    }
    {
        // The recheck: a body that passed the check and refused at the recheck. A body that passed both says nothing.
        VerifiedStillPair pair;
        for (std::size_t i = 0; i < 2; ++i) {
            pair.preflight_checked[i] = true;
            pair.preflight[i].ready = true;
            pair.preflight[i].closed = true;
        }
        pair.preflight_complete = true;
        pair.recheck_refused[1] = true;
        pair.recheck[1].kind = Kind::NotReady;
        auto result = capture_detail::EmptyResult(id, capture_stage_text::ResultReason::StoppedBeforeCapture);
        const auto before = result.rows.size();
        capture_detail::AddCheckRefusalRows(result, pair, capture_stage_text::ResultReason::StoppedBeforeCapture);
        Check(result.rows.size() == before + 1U && result.rows.back().kind == "refusalRight" &&
            result.rows.back().text == "右のカメラ：本体が 10 秒たっても準備中のままでした。カメラ本体の処理が終わるのを待ってから、もう一度［撮影］を押してください。続く時は、カメラの電源を入れ直してください", "the recheck's refusal of the right body is said");
        CheckRefusalRowRules(result, "the recheck's row");
    }
    {
        // The rows of a result are limited to kWpdAgentV3MaxRows: the rows already there stay, and a row that does not fit is left out.
        const auto pair = refused_pair(Kind::Quality, Kind::Size);
        for (const std::size_t room : {0U, 1U, 2U, 3U}) {
            auto result = capture_detail::EmptyResult(id, capture_stage_text::ResultReason::StoppedBeforeCapture);
            while (result.rows.size() + room < kWpdAgentV3MaxRows) result.rows.push_back({"padding", "詰め物"});
            const auto kept = result.rows;
            capture_detail::AddCheckRefusalRows(result, pair, capture_stage_text::ResultReason::StoppedBeforeCapture);
            Check(result.rows.size() == std::min<std::size_t>(kWpdAgentV3MaxRows, kept.size() + 2U) && result.rows.size() <= kWpdAgentV3MaxRows,
                "a full result takes as many rows as fit");
            Check(std::equal(kept.begin(), kept.end(), result.rows.begin(), [](const auto& a, const auto& b) { return a.kind == b.kind && a.text == b.text; }),
                "no row of the result is dropped for a refusal row");
        }
    }
}

// T4 (#458 RegistrationOrWriteHoldStillStops): the registration and the settings write hold are read again right before the first shutter of
// the transaction, whichever body that shutter is for. The line that the capture logs when it has rechecked the last body to be exposed is
// the last thing before the shutter; at that line a settings write hold rises, or the registration changes, as another part could make them.
// No shutter goes out. The pair is checked the same way (once, before A: its behaviour is as it was). The approval record is not read there:
// another approval written at that line does not stop the capture (UnapprovedSettingsShootWithAWarningRow).
void RegistrationOrWriteHoldStillStops() {
    const auto& defaults = DefaultBodySettings();
    struct Case {
        const char* what;
        int target;   // -1: a pair
        const char* line;
    };
    const std::vector<Case> cases{
        {"pair", -1, "capture_pair stage=recheck outcome=confirmed camera=CAM-B"},
        {"target A", 0, "capture_pair stage=recheck outcome=confirmed camera=CAM-A"},
        {"target B", 1, "capture_pair stage=recheck outcome=confirmed camera=CAM-B"},
    };
    for (const auto& item : cases) {
        for (const bool registration : {false, true}) {
            OneCameraRig rig;
            rig.Approve(defaults);
            bool changed = false;
            rig.on_line = [&](std::string_view line) {
                if (line == item.line && !changed) {
                    changed = true;
                    if (registration) rig.current_digest = std::string(64, 'b');
                    else rig.settings_hold = true;
                }
            };
            const auto refused = item.target < 0 ? rig.RunPair() : rig.RunOne(item.target);
            Check(changed, item.what);
            Check(rig.Shutters() == 0 && TraceCount(rig.trace, "A:90c0") == 0 && TraceCount(rig.trace, "B:90c0") == 0 &&
                refused.result.camera_side == WpdAgentV3CameraSide::NotSent && refused.may_restart && !rig.opened[0] && !rig.opened[1] &&
                !refused.shot_without_approval, item.what);
            Check(HasAllRows(RowsOfResult(refused.result), RowsOfReason(capture_stage_text::ResultReason::RegistrationOrWriteHold)), item.what);
            Check(item.target < 0 || (refused.one_camera && refused.one_camera->end == WpdAgentOneCameraEnd::not_captured), item.what);
            Check(rig.HoldsEmpty(), item.what);
        }
    }
    // With the approval left as it was written, the same arrangements shoot: a pair twice, a one-camera capture once.
    for (const auto& item : cases) {
        OneCameraRig again;
        again.Approve(defaults);
        const auto shot = item.target < 0 ? again.RunPair() : again.RunOne(item.target);
        Check(shot.result.camera_side == WpdAgentV3CameraSide::Complete && again.Shutters() == (item.target < 0 ? 2U : 1U), item.what);
    }
}

// #458: the approval is not a reason to stop. Another approval written at the last line before the shutter is not read there: the capture is
// taken, and a pair whose approval matched at its check does not say otherwise. With no approval at all the pair is shot and its completion
// says the settings were not approved (the session adds the row); a one-camera capture never reads the approval and never says it.
void UnapprovedSettingsShootWithAWarningRow() {
    const auto& defaults = DefaultBodySettings();
    auto other_iso = defaults[0];
    other_iso[PropertyIndexOf(0x500fu)] = {0x90, 0x01};
    struct Case {
        const char* what;
        int target;   // -1: a pair
        const char* line;
    };
    const std::vector<Case> cases{
        {"pair", -1, "capture_pair stage=recheck outcome=confirmed camera=CAM-B"},
        {"target A", 0, "capture_pair stage=recheck outcome=confirmed camera=CAM-A"},
        {"target B", 1, "capture_pair stage=recheck outcome=confirmed camera=CAM-B"},
    };
    for (const auto& item : cases) {
        OneCameraRig rig;
        rig.Approve(defaults);
        bool changed = false;
        rig.on_line = [&](std::string_view line) {
            if (line == item.line && !changed) {
                changed = true;
                rig.WriteApproval(other_iso, defaults[1]);
            }
        };
        const auto shot = item.target < 0 ? rig.RunPair() : rig.RunOne(item.target);
        Check(changed && shot.result.camera_side == WpdAgentV3CameraSide::Complete && rig.Shutters() == (item.target < 0 ? 2U : 1U) &&
            !shot.shot_without_approval, item.what);
    }
    // No approval at all: the pair is shot and says its settings were not approved; the one-camera capture is shot and says nothing of it.
    for (const auto& item : cases) {
        OneCameraRig rig;
        const auto shot = item.target < 0 ? rig.RunPair() : rig.RunOne(item.target);
        Check(shot.result.camera_side == WpdAgentV3CameraSide::Complete && rig.Shutters() == (item.target < 0 ? 2U : 1U) &&
            shot.shot_without_approval == (item.target < 0) &&
            std::ranges::none_of(rig.lines, [](const std::string& line) { return line.find("outcome=refused") != std::string::npos; }), item.what);
    }
    // The commands sent to both bodies are the same whether the approval matches or not.
    {
        OneCameraRig approved;
        approved.Approve(defaults);
        (void)approved.RunPair();
        OneCameraRig unapproved;
        unapproved.WriteApproval(other_iso, defaults[1]);
        const auto shot = unapproved.RunPair();
        Check(shot.shot_without_approval && !approved.trace.empty() && unapproved.trace == approved.trace,
            "the commands sent to the cameras are the same whether the approval matches or not");
    }
}

// #458: the rules of a pair's settings still stop the pair before any shutter, whatever the approval says: a body that is not in manual
// exposure or whose auto ISO is on, and two bodies that differ outside the five settings that may differ. The synthetic body answers the
// quality and the size itself, so a difference between the bodies in a fixed field is checked on the rule that the transaction calls.
void PairRuleStillStops() {
    const auto& defaults = DefaultBodySettings();
    for (const bool approved : {false, true}) {
        for (const std::size_t body : {std::size_t{0}, std::size_t{1}}) {
            for (const auto& [code, value] : std::vector<std::pair<DWORD, std::vector<unsigned char>>>{{0xd054, {1}}, {0x500e, {2, 0}}}) {
                OneCameraRig rig;
                if (approved) rig.Approve(defaults);
                rig.changed[body].push_back({code, value});
                const auto done = rig.RunPair();
                Check(rig.Shutters() == 0 && TraceCount(rig.trace, "A:90c0") == 0 && TraceCount(rig.trace, "B:90c0") == 0 &&
                    done.result.camera_side == WpdAgentV3CameraSide::NotSent && !done.shot_without_approval && rig.opens[0][1] == 0 &&
                    rig.opens[1][1] == 0, "a body outside the fixed settings stops the pair before any exposure, approved or not");
            }
        }
    }
    auto fixed_difference = defaults[1];
    fixed_difference[PropertyIndexOf(0x5004u)] = {2, 0};
    Check(ProductCapturePropertyDataAllowed(0x5004u, fixed_difference[PropertyIndexOf(0x5004u)]) &&
        !WpdAgentCaptureSettingsPairAllowed(defaults[0], fixed_difference),
        "two bodies that differ in a fixed field, each allowed alone, break the pair rule that stops the pair");
}

// #458 OneCameraIgnoresTheOtherBodysState: a one-camera capture is not stopped by the other body's own state (Live View on, another quality
// or size, no focus, the recording destination, a fixed setting that only the other body reads wrong), with or without an approval. The other
// body is still opened, read to the end of its notices and closed once, and is sent no shutter and nothing of the exposure.
void OneCameraIgnoresTheOtherBodysState() {
    const auto& defaults = DefaultBodySettings();
    struct Case {
        const char* what;
        std::function<void(OneCameraRig&, std::size_t)> arrange;
    };
    const std::vector<Case> cases{
        {"Live View on", [](OneCameraRig& rig, std::size_t other) { rig.body[other].live_on = true; }},
        {"another quality", [](OneCameraRig& rig, std::size_t other) { rig.body[other].bad_quality = true; }},
        {"another size", [](OneCameraRig& rig, std::size_t other) { rig.body[other].wrong_size = true; }},
        {"no focus", [](OneCameraRig& rig, std::size_t other) { rig.body[other].out_of_focus_before_shutter = true; }},
        {"the recording destination", [](OneCameraRig& rig, std::size_t other) {
            rig.media_refusal = std::pair{other, ProductCaptureSession::Preflight};
        }},
        {"auto ISO on", [](OneCameraRig& rig, std::size_t other) { rig.changed[other].push_back({0xd054, {1}}); }},
    };
    for (const auto& item : cases) {
        for (const int target : {0, 1}) {
            for (const bool approved : {false, true}) {
                const auto other = static_cast<std::size_t>(1 - target);
                const std::string tag_other(1, other == 0 ? 'A' : 'B');
                OneCameraRig rig;
                if (approved) rig.Approve(defaults);
                item.arrange(rig, other);
                const auto done = rig.RunOne(target);
                Check(rig.body[target].shutters == 1 && rig.body[other].shutters == 0 && TraceCount(rig.trace, tag_other + ":90c0") == 0 &&
                    done.result.camera_side == WpdAgentV3CameraSide::Complete && done.one_camera &&
                    done.one_camera->end == WpdAgentOneCameraEnd::saved, item.what);
                Check(rig.opens[other] == std::array<unsigned, 2>{1, 0} && rig.closed[other] == 1 && !rig.opened[0] && !rig.opened[1] &&
                    TraceCount(rig.trace, tag_other + ":1008") == 0 && TraceCount(rig.trace, tag_other + ":1009") == 0, item.what);
                Check(std::ranges::none_of(done.result.rows, [](const WpdAgentV3Row& row) {
                    return row.kind.starts_with("refusal") || row.kind == capture_stage_text::kSettingsUnapprovedRowKind ||
                        row.kind == "settingsWarning";
                }) && !done.settings && !done.shot_without_approval, item.what);
                Check(LineCount(rig.lines, "one_camera_other_tolerated") <= 1 && rig.HoldsEmpty() && done.may_restart, item.what);
            }
        }
    }
}

// #460 OneCameraAbsentBodyIsNeverOpenedNorMarked: a body that Live View did not find is not opened, is sent nothing, gets no hold mark and has
// no record written, moved or cleared; the body that was found is shot and saved as in any one-camera capture. The mark of the found body is
// written before the first command, and a saved capture clears it.
void OneCameraAbsentBodyIsNeverOpenedNorMarked() {
    const auto& defaults = DefaultBodySettings();
    for (const int target : {0, 1}) {
        const int other = 1 - target;
        std::array<bool, 2> present{true, true};
        present[static_cast<std::size_t>(other)] = false;
        const std::string tag_target(1, target == 0 ? 'A' : 'B'), tag_other(1, other == 0 ? 'A' : 'B');
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.ResetCounts();
        std::optional<std::size_t> marks_at_first_open;
        std::optional<std::string> mark_alias;
        std::optional<bool> other_mark_at_first_open;
        std::size_t commands_at_first_open{};
        rig.on_open = [&](std::size_t, ProductCaptureSession) {
            if (marks_at_first_open) return;
            const auto now = ReadCameraHolds(rig.holds, rig.Location(), rig.aliases, rig.digest);
            marks_at_first_open = now.holds_readable ? now.holds.size() : std::size_t{999};
            if (now.holds_readable && !now.holds.empty()) mark_alias = now.holds.front().alias;
            other_mark_at_first_open = fs::exists(rig.root.Path() / "holds" / (rig.aliases[other] + ".power-cycle"));
            commands_at_first_open = rig.trace.size();
        };
        const auto done = rig.RunOnePresent(target, present);
        Check(rig.body[target].shutters == 1 && rig.body[other].shutters == 0 && TraceCount(rig.trace, tag_target + ":90c0") == 1 &&
            TraceCount(rig.trace, tag_other + ":") == 0 && OnlyAllowedCommands(rig.trace),
            "the found body is shot once and the body that was not found is sent no command at all");
        Check(rig.opens[other] == std::array<unsigned, 2>{0, 0} && rig.closed[other] == 0 && rig.opens[target] == std::array<unsigned, 2>{1, 1} &&
            rig.closed[target] == 2 && !rig.opened[0] && !rig.opened[1],
            "the body that was not found is never opened; the found body is opened twice and every session is closed");
        Check(marks_at_first_open && *marks_at_first_open == 1 && mark_alias && *mark_alias == rig.aliases[target] && other_mark_at_first_open &&
            !*other_mark_at_first_open && commands_at_first_open == 0, "only the found body is marked, before the first command");
        Check(rig.HoldsEmpty() && EntryCount(rig.root.Path() / "holds" / "cleared") == 1 && EntryCount(rig.root.Path() / "holds" / "released") == 0 &&
            !fs::exists(rig.root.Path() / "holds" / (rig.aliases[other] + ".power-cycle")) &&
            !fs::exists(rig.root.Path() / "holds" / (rig.aliases[other] + ".card-check")),
            "a saved capture clears the one mark, and nothing was written, moved or released for the other body");
        Check(done.result.camera_side == WpdAgentV3CameraSide::Complete && done.may_restart && done.one_camera && done.one_camera->target == target &&
            done.one_camera->end == WpdAgentOneCameraEnd::saved && done.result.kind == WpdAgentV3ResultKind::OriginalsOnly &&
            done.result.images.size() == 1 && done.result.images.front().camera_alias == rig.aliases[target] && !done.settings && !done.shot_without_approval,
            "the result is the saved original of the found body");
        Check(std::ranges::none_of(done.result.rows, [](const WpdAgentV3Row& row) { return row.kind.starts_with("refusal"); }),
            "no body is named as refused");
        Check(LineCount(rig.lines, "stage=one_camera outcome=other_absent camera=" + rig.aliases[other]) == 1 &&
            LineCount(rig.lines, "stage=preflight outcome=confirmed camera=" + rig.aliases[other]) == 0 &&
            LineCount(rig.lines, "stage=preflight_open") == 1, "the log says the other body is absent and shows no preflight of it");
        const auto folder = rig.root.Path() / "pairs" / rig.last_run;
        Check(!fs::exists(folder / "capture" / rig.aliases[other]) && fs::exists(folder / "capture" / rig.aliases[target] / "original.jpg"),
            "the original is saved for the found body only");
    }
}

// What a body that Live View found still does to a capture when the other body is absent: its own refusal stops it with no shutter, a settings
// write hold or a changed registration stops it before any command, and in each case the hold of the absent body is not written.
void OneCameraWithAnAbsentBodyStillStopsWhereItStops() {
    const auto& defaults = DefaultBodySettings();
    for (const int target : {0, 1}) {
        const int other = 1 - target;
        std::array<bool, 2> present{true, true};
        present[static_cast<std::size_t>(other)] = false;
        const std::string tag_other(1, other == 0 ? 'A' : 'B');
        {   // The target's own state stops it before the shutter, as with both bodies present.
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.body[target].live_on = true;
            const auto done = rig.RunOnePresent(target, present);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && TraceCount(rig.trace, tag_other + ":") == 0 &&
                rig.opens[other] == std::array<unsigned, 2>{0, 0} && done.one_camera && done.one_camera->end == WpdAgentOneCameraEnd::not_captured,
                "the state of the found body stops the capture and the other body is never opened");
            Check(rig.HoldsEmpty() && !fs::exists(rig.root.Path() / "holds" / (rig.aliases[other] + ".power-cycle")) &&
                EntryCount(rig.root.Path() / "holds" / "cleared") == 1, "the one mark was cleared and none was written for the other body");
        }
        {   // A pending image of the found body keeps its hold, and only its hold.
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.body[target].pending = true;
            const auto done = rig.RunOnePresent(target, present);
            const auto left = ReadCameraHolds(rig.holds, rig.Location(), rig.aliases, rig.digest);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !done.may_restart && left.holds_readable &&
                !left.holds.empty() && std::ranges::all_of(left.holds, [&](const auto& hold) { return hold.alias == rig.aliases[target]; }) &&
                TraceCount(rig.trace, tag_other + ":") == 0,
                "a pending image of the found body keeps its hold; the absent body has none");
            Check(!fs::exists(rig.root.Path() / "holds" / (rig.aliases[other] + ".power-cycle")), "no mark exists for the absent body");
        }
        {   // A settings write hold: no body is opened, the mark of the found body is cleared.
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.settings_hold = true;
            const auto done = rig.RunOnePresent(target, present);
            Check(rig.trace.empty() && rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && rig.HoldsEmpty() &&
                EntryCount(rig.root.Path() / "holds" / "cleared") == 1 &&
                !fs::exists(rig.root.Path() / "holds" / (rig.aliases[other] + ".power-cycle")),
                "a settings write hold sends nothing, and the absent body is not marked");
            // The rows are the ones of the same stop with both bodies present (the hold is read before any body is opened).
            OneCameraRig both;
            both.Approve(defaults);
            both.settings_hold = true;
            const auto with_both = both.RunOne(target);
            Check(!done.result.rows.empty() && RowsOfResult(done.result) == RowsOfResult(with_both.result),
                "the rows of a settings write hold are those of the same stop with both bodies present");
        }
    }
}

// A hold that already exists stays exactly as it is, and stops a one-camera capture of the found body whichever body it belongs to: what is
// read is every registered body, not the found ones. Nothing is sent, nothing is written and the record is byte for byte the same.
void OneCameraWithAnAbsentBodyRespectsAnExistingHold() {
    const auto& defaults = DefaultBodySettings();
    for (const int held : {0, 1}) {
        for (const int target : {0, 1}) {
            const int other = 1 - target;
            std::array<bool, 2> present{true, true};
            present[static_cast<std::size_t>(other)] = false;
            OneCameraRig rig;
            rig.Approve(defaults);
            // A first capture of both bodies stops on a pending image of the body `held`, and that body's mark stays.
            rig.body[held].pending = true;
            (void)rig.RunOne(0);
            const auto record = rig.root.Path() / "holds" / (rig.aliases[held] + ".power-cycle");
            const auto left = ReadCameraHolds(rig.holds, rig.Location(), rig.aliases, rig.digest);
            Check(left.holds_readable && !left.holds.empty() && left.holds.front().alias == rig.aliases[held] && fs::is_regular_file(record),
                "the first capture left the hold of the body that showed the pending image");
            const auto before = synthetic::ReadText(record);
            const auto registration_before = synthetic::ReadText(rig.root.Path() / "holds" / "registration.json");
            const auto cleared_before = EntryCount(rig.root.Path() / "holds" / "cleared");
            const auto released_before = EntryCount(rig.root.Path() / "holds" / "released");
            rig.body[held].pending = false;
            rig.ResetCounts();
            const auto done = rig.RunOnePresent(target, present);
            Check(rig.trace.empty() && rig.Shutters() == 0 && rig.opens == std::array<std::array<unsigned, 2>, 2>{} &&
                done.result.camera_side == WpdAgentV3CameraSide::NotSent && !done.may_restart &&
                done.one_camera && done.one_camera->end == WpdAgentOneCameraEnd::not_captured,
                "an existing hold of either body stops the capture before any command");
            Check(HasAllRows(RowsOfResult(done.result), RowsOfReason(capture_stage_text::ResultReason::HoldNotice)), "the rows say a hold stops it");
            Check(synthetic::ReadText(record) == before && synthetic::ReadText(rig.root.Path() / "holds" / "registration.json") == registration_before &&
                EntryCount(rig.root.Path() / "holds" / "cleared") == cleared_before && EntryCount(rig.root.Path() / "holds" / "released") == released_before,
                "the existing record, the registration and the archives are byte for byte as they were");
            Check(!fs::exists(rig.root.Path() / "holds" / (rig.aliases[other] + ".power-cycle")) || other == held,
                "no mark was written for the body that was not found");
            Check(!rig.HoldsEmpty(), "the hold is still there");
        }
    }
}

// A target that Live View did not find ends the capture before the run folder, any hold or any command: the entrance refuses it (the session
// does not ask for it, and this is the last stop).
void OneCameraWithAnAbsentTargetSendsNothing() {
    const auto& defaults = DefaultBodySettings();
    for (const int target : {0, 1}) {
        for (const bool other_present : {false, true}) {
            std::array<bool, 2> present{true, true};
            present[static_cast<std::size_t>(target)] = false;
            present[static_cast<std::size_t>(1 - target)] = other_present;
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.ResetCounts();
            const auto done = rig.RunOnePresent(target, present);
            Check(rig.trace.empty() && rig.Shutters() == 0 && rig.opens == std::array<std::array<unsigned, 2>, 2>{} && rig.HoldsEmpty() &&
                !fs::exists(rig.root.Path() / "pairs" / rig.last_run) && !fs::exists(rig.root.Path() / "holds" / "CAM-A.power-cycle") &&
                !fs::exists(rig.root.Path() / "holds" / "CAM-B.power-cycle") && EntryCount(rig.root.Path() / "holds" / "cleared") == 0,
                "nothing is opened, sent, marked or made for a target that was not found");
            Check(done.result.camera_side == WpdAgentV3CameraSide::NotSent && !done.may_restart && done.one_camera &&
                done.one_camera->target == target && done.one_camera->end == WpdAgentOneCameraEnd::not_captured && done.result.images.empty(),
                "the completion says the target was not captured");
            Check(HasAllRows(RowsOfResult(done.result), RowsOfReason(capture_stage_text::ResultReason::StoppedBeforeCapture)),
                "the rows are the ones of a capture that stopped before it began");
            Check(LineCount(rig.lines, "reason=one_camera_target_absent") == 1, "the log says why");
        }
    }
}

// With both bodies present, naming `present` changes nothing: the commands, the log lines, the records and the answer are those of a call
// that does not name it, and the other body is still opened once, read and closed (OneCameraIgnoresTheOtherBodysState).
void OneCameraWithBothBodiesPresentIsUnchanged() {
    const auto& defaults = DefaultBodySettings();
    for (const int target : {0, 1}) {
        OneCameraRig implicit;
        implicit.Approve(defaults);
        implicit.ResetCounts();
        const auto a = implicit.RunOne(target);
        OneCameraRig spelled;
        spelled.Approve(defaults);
        spelled.ResetCounts();
        const auto b = spelled.RunOnePresent(target, {true, true});
        Check(implicit.trace == spelled.trace && !implicit.trace.empty() && implicit.lines == spelled.lines && implicit.opens == spelled.opens &&
            implicit.closed == spelled.closed && RowsOfResult(a.result) == RowsOfResult(b.result) &&
            a.result.camera_side == b.result.camera_side && a.may_restart == b.may_restart && a.one_camera && b.one_camera &&
            a.one_camera->end == b.one_camera->end && implicit.HoldsEmpty() && spelled.HoldsEmpty(),
            "naming both bodies present gives the commands, the log, the sessions and the answer of an unnamed call");
        Check(spelled.opens[static_cast<std::size_t>(1 - target)] == std::array<unsigned, 2>{1, 0} &&
            LineCount(spelled.lines, "other_absent") == 0 && EntryCount(spelled.root.Path() / "holds" / "cleared") == 2,
            "the other body is still opened once for the preflight, and both marks are cleared");
    }
}

// #458 OneCameraStillStopsOnTheOtherBodysNotices: the other body's notices (an image or a card, a notice left from the last shot, a pending
// image) still stop a one-camera capture with no shutter, and the hold of the other body stays where a notice of an image or a card was
// read. The other body's preflight is called once.
void OneCameraStillStopsOnTheOtherBodysNotices() {
    const auto& defaults = DefaultBodySettings();
    for (const int target : {0, 1}) {
        const auto other = static_cast<std::size_t>(1 - target);
        const std::string tag_other(1, other == 0 ? 'A' : 'B');
        {   // A pending image (0xC101) at the preflight.
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.body[other].pending = true;
            const auto done = rig.RunOne(target);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !rig.HoldsEmpty() && !done.may_restart &&
                rig.opens[other][0] == 1 && rig.opens[other][1] == 0, "a pending image of the other body stops the capture");
        }
        {   // A notice left from the last shot (0xC102).
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.body[other].preflight_event = 0xc102;
            rig.body[other].repeat_preflight_event = true;
            const auto done = rig.RunOne(target);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && rig.opens[other][0] == 1,
                "a notice of the other body stops the capture");
        }
        // The other body's state with a notice of an image or a card read after it: the state is no longer set aside.
        for (const std::uint16_t code : {std::uint16_t{0xc101}, std::uint16_t{0x4002}}) {
            std::vector<WpdStillEvent> queue;
            queue.push_back({code, 123});
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.body[other].live_on = true;
            rig.body[other].camera_queue = &queue;
            const auto done = rig.RunOne(target);
            Check(rig.Shutters() == 0 && TraceCount(rig.trace, tag_other + ":90c0") == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent &&
                !rig.HoldsEmpty() && !done.may_restart, "a notice of an image or a card of the other body stops the capture");
        }
    }
}

// #456: a pair capture or a one-camera capture that stopped at its checks before any shutter was handed to the transport keeps the one start
// of Live View, as a completed capture does, so that the retake brings Live View back. It does so only while no hold was raised, no stop was
// requested and every session it opened was closed. A capture that sent, or may have sent, a shutter keeps the old rule (T7, M1).
void CaptureThatStoppedAtItsChecksKeepsTheStartOfLiveView() {
    const auto& defaults = DefaultBodySettings();
    struct Case {
        const char* what;
        int target;   // -1: a pair
        const char* line;   // the last line before the shutter
    };
    const std::vector<Case> cases{
        {"pair", -1, "capture_pair stage=recheck outcome=confirmed camera=CAM-B"},
        {"target A", 0, "capture_pair stage=recheck outcome=confirmed camera=CAM-A"},
        {"target B", 1, "capture_pair stage=recheck outcome=confirmed camera=CAM-B"},
    };
    const auto run = [](OneCameraRig& rig, int target) { return target < 0 ? rig.RunPair() : rig.RunOne(target); };
    // How the stop at the checks is made: a settings write hold rises at the last line before the shutter, as the settings screen could
    // (#458: the approval no longer stops a capture).
    const auto stop_at_the_checks = [&](OneCameraRig& rig, const Case& item) {
        rig.on_line = [&rig, &item, changed = false](std::string_view line) mutable {
            if (line == item.line && !changed) {
                changed = true;
                rig.settings_hold = true;
            }
        };
    };
    for (const auto& item : cases) {
        {   // The stop at the checks with nothing else wrong keeps the start, and the result offers the retake alone.
            OneCameraRig rig;
            rig.Approve(defaults);
            stop_at_the_checks(rig, item);
            const auto done = run(rig, item.target);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && done.may_restart && rig.HoldsEmpty() &&
                !rig.opened[0] && !rig.opened[1], item.what);
            Check(done.result.choices == std::vector{WpdAgentV3Choice::Retake} && done.result.images.empty(), item.what);
            // The sentences of the result name the stop; none of them tells the operator to close the app or to start it again.
            for (const auto& row : done.result.rows)
                Check(row.text.find("アプリを閉じ") == std::string::npos && row.text.find("開き直") == std::string::npos &&
                    row.text.find("起動し直") == std::string::npos, item.what);
        }
        {   // A stop request before the shutter: no shutter is sent and the start is not kept.
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.on_line = [&rig, &item](std::string_view line) {
                if (line == item.line && rig.running_control) rig.running_control->stop_requested.store(true);
            };
            const auto done = run(rig, item.target);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !done.may_restart, item.what);
        }
        {   // A close of the session that was opened for the exposure is not confirmed: the start is not kept.
            OneCameraRig rig;
            rig.Approve(defaults);
            stop_at_the_checks(rig, item);
            rig.fail_capture_close = {true, true};
            const auto done = run(rig, item.target);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !done.may_restart, item.what);
        }
        {   // A hold raised by a pending image at the first check: the start is not kept, and the hold stays.
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.body[0].pending = true;
            const auto done = run(rig, item.target);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !done.may_restart && !rig.HoldsEmpty(),
                item.what);
        }
    }
    // A capture that sent a shutter keeps the old rule: a shutter that is not confirmed (its dispatch may have reached the body) keeps no start.
    for (const int target : {-1, 0, 1}) {
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.body[0].reject_shutter = true;
        rig.body[1].reject_shutter = true;
        const auto done = run(rig, target);
        Check(rig.Shutters() >= 1 && done.result.camera_side == WpdAgentV3CameraSide::Uncertain && !done.may_restart, "an unconfirmed shutter keeps no start");
    }
}

// T7: the holds follow the facts of the capture. A failed import of the target keeps the holds; a shutter that is not confirmed is sent
// once, keeps them too, and says it is uncertain. Neither sends anything to the other body.
void OneCameraHoldsStayWhereTheCaptureFailed() {
    const auto& defaults = DefaultBodySettings();
    struct Case {
        const char* what;
        std::function<void(OneCameraRig&, int)> arrange;
        WpdAgentOneCameraEnd end;
        WpdAgentV3CameraSide side;
    };
    const std::vector<Case> cases{
        {"an import that fails", [](OneCameraRig& rig, int target) { rig.body[target].reject_object_end = true; },
            WpdAgentOneCameraEnd::not_captured, WpdAgentV3CameraSide::Failed},
        {"a shutter that is not confirmed", [](OneCameraRig& rig, int target) { rig.body[target].reject_shutter = true; },
            WpdAgentOneCameraEnd::uncertain, WpdAgentV3CameraSide::Uncertain},
    };
    for (const auto& item : cases) {
        for (const int target : {0, 1}) {
            const int other = 1 - target;
            OneCameraRig rig;
            rig.Approve(defaults);
            item.arrange(rig, target);
            const auto done = rig.RunOne(target);
            Check(rig.body[target].shutters == 1 && rig.body[other].shutters == 0 && !rig.opened[0] && !rig.opened[1], item.what);
            Check(done.one_camera && done.one_camera->target == target && done.one_camera->end == item.end &&
                done.result.camera_side == item.side && !done.may_restart && !rig.HoldsEmpty(), item.what);
            // The other body's hold is gone: only the target is named by what is left.
            const auto left = ReadCameraHolds(rig.holds, rig.Location(), rig.aliases, rig.digest);
            Check(left.holds_readable && std::ranges::none_of(left.holds, [&](const auto& hold) { return hold.alias == rig.aliases[other]; }),
                item.what);
            Check(done.result.images.empty() && done.result.kind == WpdAgentV3ResultKind::None && !done.calibration && !done.seam_view &&
                done.mat_tilt_sources.empty() && rig.verified_reviews == 0, item.what);
            Check(HasAllRows(RowsOfResult(done.result), RowsOfReason(capture_stage_text::ResultReason::HoldNotice)), item.what);
            if (item.end == WpdAgentOneCameraEnd::uncertain)
                Check(HasAllRows(RowsOfResult(done.result), RowsOfReason(capture_stage_text::ResultReason::CaptureUncertain)), item.what);
        }
    }
}

// M1: the shutter was sent and the original was published, but the capture does not count it as saved: a stop request that came after the
// shutter, or a close of the exposing session that was not confirmed. The result says it could not be confirmed (no image, the sentence of an
// uncertain shot), not that no photograph was made; the shutter went out once; the original stays in the run's folder.
void OneCameraShotWithAnOriginalThatIsNotCountedIsUncertain() {
    const auto& defaults = DefaultBodySettings();
    struct Case {
        const char* what;
        std::function<void(OneCameraRig&, int)> arrange;
    };
    const std::vector<Case> cases{
        {"a stop request after the shutter", [](OneCameraRig& rig, int target) {
            rig.on_close = [&rig, target](std::size_t index) {
                if (index == static_cast<std::size_t>(target) && rig.closed[index] == 2 && rig.running_control)
                    rig.running_control->stop_requested.store(true);
            };
        }},
        {"a close of the exposing session that is not confirmed", [](OneCameraRig& rig, int target) {
            rig.fail_capture_close[target] = true;
        }},
    };
    for (const auto& item : cases) {
        for (const int target : {0, 1}) {
            const int other = 1 - target;
            OneCameraRig rig;
            rig.Approve(defaults);
            item.arrange(rig, target);
            const auto done = rig.RunOne(target);
            const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + rig.aliases[target] + "/original.jpg");
            Check(rig.body[target].shutters == 1 && rig.body[other].shutters == 0 && TraceCount(rig.trace, "A:90c0") + TraceCount(rig.trace, "B:90c0") == 1,
                item.what);
            Check(fs::exists(original) && synthetic::ReadBytes(original) == rig.body[target].jpeg, item.what);
            Check(done.one_camera && done.one_camera->target == target && done.one_camera->end == WpdAgentOneCameraEnd::uncertain &&
                done.result.camera_side == WpdAgentV3CameraSide::Uncertain && !done.result.record.past_deadline && !done.may_restart, item.what);
            Check(done.result.images.empty() && done.result.kind == WpdAgentV3ResultKind::None &&
                done.result.choices == std::vector{WpdAgentV3Choice::Retake}, item.what);
            Check(HasAllRows(RowsOfResult(done.result), RowsOfReason(capture_stage_text::ResultReason::CaptureUncertain)) &&
                !HasAllRows(RowsOfResult(done.result), RowsOfReason(capture_stage_text::ResultReason::NoPhotograph)), item.what);
            Check(!rig.opened[0] && !rig.opened[1], item.what);
        }
    }
}

// What a capture that cannot start sends: no command and no run for a target that is not 0 or 1 or for a purpose that is not a one-camera
// one, and no command when the run's folder cannot be made.
void OneCameraStartsOnlyWithAValidTargetAndRun() {
    const auto& defaults = DefaultBodySettings();
    OneCameraRig rig;
    rig.Approve(defaults);
    rig.ResetCounts();
    for (const int target : {-1, 2, 7}) {
        const auto done = rig.RunOne(target);
        Check(done.one_camera && done.one_camera->target == -1 && done.one_camera->end == WpdAgentOneCameraEnd::not_captured &&
            !done.run && done.result.images.empty() && !done.may_restart, "a target that is not 0 or 1 sends nothing and makes no run");
    }
    const auto as_pair = rig.RunOne(0, WpdAgentCapturePurpose::pair);
    Check(as_pair.one_camera && as_pair.one_camera->end == WpdAgentOneCameraEnd::not_captured && !as_pair.run,
        "a purpose that is not a one-camera one sends nothing and makes no run");
    const auto as_calibration = rig.RunOne(0, WpdAgentCapturePurpose::calibration_mat);
    Check(as_calibration.one_camera && !as_calibration.run && !as_calibration.calibration, "a calibration purpose is refused as well");
    // A run folder that is there already: the run cannot be made, so no command goes out.
    const auto name = rig.NextRun();
    fs::create_directories(rig.root.Path() / "pairs" / name);
    WpdAgentStillCaptureControl control;
    const WpdAgentStillCaptureRequest request{records::RunId::Check(name).value(), {"CAM-A", "CAM-B"}, rig.digest,
        WpdAgentStillClock::now() + std::chrono::seconds{30}, {}, WpdAgentCapturePurpose::one_camera, 0};
    const auto blocked = RunWpdAgentStillCaptureOne(request, rig.io, rig.root, rig.holds, control);
    Check(rig.trace.empty() && rig.Shutters() == 0 && blocked.one_camera && blocked.one_camera->end == WpdAgentOneCameraEnd::not_captured &&
        !blocked.run && blocked.result.images.empty() && !blocked.result.rows.empty() && !blocked.may_restart,
        "a run folder that cannot be made sends no command and ends the capture as not captured");
    // The aliases are the registered pair, as for a pair capture.
    WpdAgentStillCaptureControl other_control;
    const WpdAgentStillCaptureRequest odd_aliases{records::RunId::Check(rig.NextRun()).value(), {"CAM-A", "CAM-C"}, rig.digest,
        WpdAgentStillClock::now() + std::chrono::seconds{30}, {}, WpdAgentCapturePurpose::one_camera, 0};
    const auto odd = RunWpdAgentStillCaptureOne(odd_aliases, rig.io, rig.root, rig.holds, other_control);
    Check(rig.trace.empty() && !odd.run && odd.one_camera && odd.one_camera->end == WpdAgentOneCameraEnd::not_captured,
        "aliases that are not the registered pair send nothing");
}

// T14: the end of a capture's job. A one-camera capture (like a calibration shot) gives the live view no position corrected from its photos
// even when a verified review is at hand; a pair capture gives it. The row of the hand presses that were dropped is made for any capture.
void OneCameraFinishLeavesThePositionAlone() {
    const CaptureSandbox sandbox;
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto profile = synthetic::ReadText(fixture);
    Check(!profile.empty(), "the synthetic rig profile fixture is available");
    const auto settings = synthetic::MakeSettings(sandbox.Path() / "settings", synthetic::ProfileText(profile, false),
        m2::MountOrientation::normal, synthetic::TallRaster());
    const auto condition = ReadAgentCondition(settings.folder);
    Check(condition.Read(), "the product condition reader loaded the generated revision");
    const auto& loaded = *condition.source.loaded_v3;
    struct Stage {
        unsigned closes{};
        void EndStillClose() { ++closes; }
    };
    for (const auto purpose : {WpdAgentCapturePurpose::pair, WpdAgentCapturePurpose::one_camera, WpdAgentCapturePurpose::calibration_mat}) {
        LiveRegistrationRuntime::Config config;
        config.base_pose = loaded.condition.base_pose;
        config.condition_sha256 = condition.sha256;
        const auto runtime = std::make_shared<LiveRegistrationRuntime>(std::move(config), loaded.profile.parameters);
        const auto before = runtime->Status().placement;
        m2::SavedFixedCompositeRegistration record;
        record.condition_sha256 = condition.sha256;
        auto pose = loaded.condition.base_pose;
        pose.tx_mm += 0.5;
        record.registration.level.level = m2::GeometryLevel::photo_corrected;
        record.registration.level.mapping = m2::RegisteredMapping{pose, m2::SurfacePlane{}, std::nullopt};
        m2::ConfirmedPosition position;
        position.mapping = m2::RegisteredMapping{loaded.condition.base_pose, m2::SurfacePlane{}, std::nullopt};
        position.serial = before.serial;
        position.condition_sha256 = condition.sha256;
        record.registration.confirmed_position = position;
        record.registration.confirmed_check = m2::ConfirmedPositionCheck{false, 2.0};
        Stage stage;
        wpd_agent_product_still_detail::FinishProductCapture(stage, runtime, std::optional{record}, purpose);
        const auto after = runtime->Status().placement;
        Check(stage.closes == 1, "the finish closes the still of the stage 2 session once");
        Check(after.serial == before.serial && after.source == before.source, "the finish does not move P");
        if (purpose == WpdAgentCapturePurpose::pair) {
            Check(after.photo_corrected_wanted.has_value(), "a pair capture gives the live view its corrected position");
        } else {
            Check(!after.photo_corrected_wanted.has_value(), "a capture that is not a pair gives the live view no corrected position");
        }
    }
    {
        Stage stage;
        wpd_agent_product_still_detail::FinishProductCapture(stage, std::shared_ptr<LiveRegistrationRuntime>{},
            std::optional<m2::SavedFixedCompositeRegistration>{}, WpdAgentCapturePurpose::one_camera);
        Check(stage.closes == 1, "a freeze that gave no runtime still closes the still");
    }
    WpdAgentStillCaptureCompletion completion;
    wpd_agent_product_still_detail::AddUnenteredPressRow(completion, 0);
    Check(completion.result.rows.empty(), "no dropped press, no row");
    wpd_agent_product_still_detail::AddUnenteredPressRow(completion, 2);
    Check(completion.result.rows.size() == 1 && completion.result.rows.front().kind == "handNotice" &&
        completion.result.rows.front().text == LiveCaptureUnenteredAskText(2), "the presses that were dropped are counted in a row");
    // A capture of one camera says it in the sentence of the development window's one-camera result (no JPEG or live position to speak of).
    WpdAgentStillCaptureCompletion one_camera;
    wpd_agent_product_still_detail::AddUnenteredPressRow(one_camera, 0, false);
    Check(one_camera.result.rows.empty(), "no dropped press, no row for one camera either");
    wpd_agent_product_still_detail::AddUnenteredPressRow(one_camera, 2, false);
    Check(one_camera.result.rows.size() == 1 && one_camera.result.rows.front().kind == "handNotice" &&
        one_camera.result.rows.front().text == LiveCaptureUnenteredResultText(2, false) &&
        one_camera.result.rows.front().text != LiveCaptureUnenteredResultText(2) &&
        one_camera.result.rows.front().text.find("JPEG") == std::string::npos,
        "a capture of one camera counts the dropped presses in the sentence of one camera");
    Check(IsWpdAgentV3DisplayText(one_camera.result.rows.front().text) && IsWpdAgentV3Text(one_camera.result.rows.front().text),
        "the sentence of one camera passes the text rule of a result row");
    // The estimate just before the shot decided no position (#467): one row with the reason, only when it did.
    const std::vector<std::string> not_decided_reasons{"too-dark", "unique-blocks"};
    WpdAgentStillCaptureCompletion decided;
    wpd_agent_product_still_detail::AddEstimateNotDecidedRow(decided, false, not_decided_reasons);
    Check(decided.result.rows.empty(), "an estimate that was not left undecided adds no row");
    WpdAgentStillCaptureCompletion undecided;
    wpd_agent_product_still_detail::AddEstimateNotDecidedRow(undecided, true, not_decided_reasons);
    Check(undecided.result.rows.size() == 1 && undecided.result.rows.front().kind == "handNotice" &&
        undecided.result.rows.front().text == LiveEstimateNotDecidedBeforeCaptureText(not_decided_reasons),
        "an estimate left undecided is said in one row with its reasons");
    Check(IsWpdAgentV3DisplayText(undecided.result.rows.front().text) && IsWpdAgentV3Text(undecided.result.rows.front().text),
        "the not-decided sentence passes the text rule of a result row");
    WpdAgentStillCaptureCompletion full;
    for (std::size_t i = 0; i < kWpdAgentV3MaxRows; ++i) full.result.rows.push_back({"handNotice", "row"});
    wpd_agent_product_still_detail::AddEstimateNotDecidedRow(full, true, not_decided_reasons);
    Check(full.result.rows.size() == kWpdAgentV3MaxRows, "a full list of rows takes no further row");
}

} // namespace

// M1 (#351): the entrance of a pair capture refuses a request of the one-camera purpose or one that names a body, before any camera, record or
// run is touched, and says only what a capture that stopped before it began says. The pair request with no target is unchanged (the other
// tests of this file run it).
void PairEntranceRefusesTheOneCameraPurpose() {
    struct Case {
        const char* what;
        WpdAgentCapturePurpose purpose;
        int target;
    };
    const std::vector<Case> cases{
        {"one-camera purpose with a target", WpdAgentCapturePurpose::one_camera, 0},
        {"one-camera purpose with no target", WpdAgentCapturePurpose::one_camera, -1},
        {"pair purpose with a target", WpdAgentCapturePurpose::pair, 1},
    };
    for (const auto& item : cases) {
        OneCameraRig rig;
        rig.last_run = rig.NextRun();
        WpdAgentStillCaptureControl control;
        const WpdAgentStillCaptureRequest request{records::RunId::Check(rig.last_run).value(), {"CAM-A", "CAM-B"}, rig.digest,
            WpdAgentStillClock::now() + std::chrono::seconds{30}, {}, item.purpose, item.target};
        const auto refused = RunWpdAgentStillCapture(request, rig.io, rig.root, rig.holds, control);
        Check(refused.result.camera_side == WpdAgentV3CameraSide::NotSent && !refused.may_restart && !refused.run && !refused.one_camera &&
            refused.result.images.empty() && refused.mat_tilt_sources.empty() && !refused.seam_view, item.what);
        Check(rig.Shutters() == 0 && !rig.opened[0] && !rig.opened[1] && rig.opens[0][0] == 0 && rig.opens[1][0] == 0, item.what);
        Check(HasAllRows(RowsOfResult(refused.result), RowsOfReason(capture_stage_text::ResultReason::StoppedBeforeCapture)) &&
            RowsOfResult(refused.result).size() == RowsOfReason(capture_stage_text::ResultReason::StoppedBeforeCapture).size(), item.what);
        Check(rig.HoldsEmpty(), item.what);
    }
}

// ---- The hand adjustment of the result screen and the remake from the two saved photos (#445) ----

// The root of the hand amount of a composite, one row of the table each, and the position and the intent record of a version made from it.
// Pure: no session, no file.
void ResultRootFollowsTheCapturesPosition() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    using Source = m2::ConfirmedPositionSource;
    const auto same = [](const m2::RegisteredMapping& a, const m2::RegisteredMapping& b) { return LivePlacementSameMapping(a, b); };
    m2::RegisteredMapping corrected;
    corrected.pose.tx_mm = 0.5;
    m2::RegisteredMapping hand_base;
    hand_base.pose.ty_mm = 0.25;
    m2::RegisteredMapping given_mapping;
    given_mapping.pose.rz_deg = 0.1;

    // Row 1: the position corrected from the photos, with count 0 and the base after-capture; none without the corrected position.
    WpdAgentStillCaptureSetup setup;
    m2::SavedFixedCompositeRegistration photo;
    photo.registration.level.level = m2::GeometryLevel::photo_corrected;
    Check(!capture_detail::ResultRootOf(photo, setup), "a correction from the photos without its position has no root");
    photo.registration.photo_correction.emplace();
    photo.registration.photo_correction->corrected_mapping = corrected;
    auto root = capture_detail::ResultRootOf(photo, setup);
    Check(root && root->kind == WpdAgentResultRootKind::photo_corrected && same(root->base, corrected) && root->counts.IsZero() &&
        root->base_source == Source::after_capture, "row 1: the corrected position, count 0, base after-capture");

    // Row 2: a position set by hand: the hand base of the frozen view, the capture's count and the base's source; nothing close without the base.
    m2::SavedFixedCompositeRegistration manual;
    manual.registration.level.level = m2::GeometryLevel::confirmed;
    m2::ConfirmedPosition hand;
    hand.mapping = given_mapping;
    hand.source = Source::manual;
    hand.base_source = Source::auto_start;
    hand.manual_entered = m2::HandCounts{8, -4, 3};
    hand.serial = 9;
    manual.registration.confirmed_position = hand;
    Check(!capture_detail::ResultRootOf(manual, setup), "a position set by hand without the hand base has no root");
    setup.hand_base = hand_base;
    root = capture_detail::ResultRootOf(manual, setup);
    Check(root && root->kind == WpdAgentResultRootKind::hand && same(root->base, hand_base) && root->counts == m2::HandCounts{8, -4, 3} &&
        root->base_source == Source::auto_start, "row 2: the hand base, the capture's count and the base's source");
    manual.registration.confirmed_position->base_source = Source::manual;
    Check(!capture_detail::ResultRootOf(manual, setup), "a hand base whose own source is manual has no root");

    // Row 3: a position not set by hand that made the composite; the levels g1 to g3 have no root whatever was given.
    m2::SavedFixedCompositeRegistration confirmed;
    confirmed.registration.level.level = m2::GeometryLevel::confirmed;
    m2::ConfirmedPosition button;
    button.mapping = given_mapping;
    button.source = Source::auto_button;
    confirmed.registration.confirmed_position = button;
    root = capture_detail::ResultRootOf(confirmed, setup);
    Check(root && root->kind == WpdAgentResultRootKind::confirmed && same(root->base, given_mapping) && root->counts.IsZero() &&
        root->base_source == Source::auto_button, "row 3: the given position, count 0, its own source");
    for (const auto level : {m2::GeometryLevel::g1, m2::GeometryLevel::g2, m2::GeometryLevel::g3}) {
        confirmed.registration.level.level = level;
        Check(!capture_detail::ResultRootOf(confirmed, setup), "the levels g1 to g3 have no root");
    }

    // Row 4: the condition's own position, of the condition the capture composed with only.
    const CaptureSandbox sandbox;
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto profile = synthetic::ReadText(fixture);
    Check(!profile.empty(), "the synthetic rig profile fixture is available");
    const auto settings = synthetic::MakeSettings(sandbox.Path() / "settings", synthetic::ProfileText(profile, false),
        m2::MountOrientation::normal, synthetic::TallRaster());
    m2::SavedFixedCompositeRegistration g4;
    g4.registration.level.level = m2::GeometryLevel::g4;
    g4.condition_sha256 = settings.loaded.file_sha256;
    WpdAgentStillCaptureSetup condition_setup;
    Check(!capture_detail::ResultRootOf(g4, condition_setup), "g4 without the condition of the capture has no root");
    condition_setup.selection.loaded = settings.loaded;
    root = capture_detail::ResultRootOf(g4, condition_setup);
    Check(root && root->kind == WpdAgentResultRootKind::condition && root->counts.IsZero() && root->base_source == Source::fixed_condition,
        "row 4: the condition's own position, count 0, base fixed-condition");
    g4.condition_sha256 = std::string(64, 'f');
    Check(!capture_detail::ResultRootOf(g4, condition_setup), "g4 of another condition has no root");

    // The position of a version: root + delta. A total of 0 is the base with the base's source; any other total is a hand position with the
    // solved mapping and the total. The serial is the given position's and the condition the report's.
    WpdAgentRemakeBasis basis;
    basis.run_id = "run-100-2";
    basis.condition_sha256 = std::string(64, 'b');
    basis.prior_report_sha256 = std::string(64, 'e');
    basis.given = hand;
    const WpdAgentResultRoot hand_root{WpdAgentResultRootKind::hand, hand_base, m2::HandCounts{8, -4, 3}, Source::auto_start};
    auto position = WpdAgentRemakePositionOf(basis, hand_root, m2::HandCounts{-8, 4, -3}, given_mapping);
    Check(position.source == Source::auto_start && same(position.mapping, hand_base) && !position.manual_entered && !position.base_source &&
        position.serial == 9U && position.condition_sha256 == basis.condition_sha256, "a total of 0 is the base with its own source");
    position = WpdAgentRemakePositionOf(basis, hand_root, {}, given_mapping);
    Check(position.source == Source::manual && position.base_source == Source::auto_start &&
        position.manual_entered == m2::HandCounts{8, -4, 3} && same(position.mapping, given_mapping),
        "a delta of 0 on a hand root is the capture's own hand position");
    bool refused = false;
    try {
        const WpdAgentResultRoot edge{WpdAgentResultRootKind::hand, hand_base,
            m2::HandCounts{std::numeric_limits<std::int32_t>::max(), 0, 0}, Source::auto_start};
        (void)WpdAgentRemakePositionOf(basis, edge, m2::HandCounts{4, 0, 0}, given_mapping);
    } catch (const std::out_of_range&) {
        refused = true;
    }
    Check(refused, "a total out of the range of the counts is refused, never rounded to the end");

    // The intent record: one line, the fields in order, the counts of the root, the delta and the total.
    const auto intent = WpdAgentRevisionIntentText(basis, hand_root, 3, 2, m2::HandCounts{4, 0, 0});
    Check(intent.starts_with("{\"schema\":\"a0.wpd-result-revision.v2\",\"runId\":\"run-100-2\",\"revision\":3,\"shownRevision\":2,") &&
        intent.find("\"prior\":{\"path\":\"review/uncalibrated-review.json\",\"sha256\":\"" + basis.prior_report_sha256 + "\"}") != std::string::npos &&
        intent.find("\"kind\":\"hand\",\"baseSource\":\"auto-start\"") != std::string::npos &&
        intent.find("\"delta\":{\"seamDx\":4,\"seamDy\":0,\"rotation\":0}") != std::string::npos &&
        intent.find("\"total\":{\"seamDx\":12,\"seamDy\":-4,\"rotation\":3}") != std::string::npos &&
        intent.back() == '}' && intent.find('\n') == std::string::npos, "the intent record says the version, its root and its amounts");

    // The log lines of #445 name no run, no path and no measured position.
    Check(capture_detail::RemakeTimeLine(2, 1234.4, nullptr) ==
        "pair_review_revision_ms revision=2 total_ms=1234 composite_ms=none gate_ms=none", "the time line of a remake");
    Check(LiveEstimateRefusedLine({}, LivePlacementSource::fixed_condition) ==
        "live_estimate_refused reasons=none source=" + std::string(LivePlacementSourceCode(LivePlacementSource::fixed_condition)),
        "a refused estimate with no reason says none");
    Check(LiveEstimateRefusedLine({"no-overlap", "low-texture"}, LivePlacementSource::manual) ==
        "live_estimate_refused reasons=no-overlap,low-texture source=" + std::string(LivePlacementSourceCode(LivePlacementSource::manual)),
        "a refused estimate lists its reasons in order");
}

// A stage 2 for the result screen: Live as RestartStage runs it, and the condition that the live view draws with (ConditionInForce), which a
// test may change or take away.
class AdjustStage final {
public:
    AdjustStage(RestartCounts& counts, const std::optional<AgentCondition>& condition) : live_(counts), counts_(counts), condition_(condition) {}
    std::vector<std::string> RegisteredAliases() { return live_.RegisteredAliases(); }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return live_.StepSizes(); }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        auto state = live_.State();
        // A stage 2 with a position machine (#453) has drawn its composite, as the product's does once a position is said.
        if (counts_.view) {
            if (auto* payload = std::get_if<WpdAgentV2StatePayload>(&state)) {
                payload->composite.status = WpdAgentV2CompositeStatus::Drawn;
                payload->composite.frame_number = 1;
            }
        }
        return state;
    }
    bool Press(const WpdAgentV2Request& request) { return live_.Press(request); }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string& alias) { return live_.Frame(alias); }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() { return live_.CompositeFrame(); }
    void Tick() { live_.Tick(); }
    void RequestStop() { live_.RequestStop(); }
    void StopAndClose() { live_.StopAndClose(); }
    std::optional<AgentCondition> ConditionInForce() const { return condition_; }
    // What the session reads to answer readSendsEnded (#451): the block of the stage 1 session is the test's, and no Live worker is ever busy.
    bool LiveBlocked() const { return counts_.stage1_blocked; }
    bool LiveWorkersIdle() const { return true; }
    // The position machine's view and its mark of a result that was put away (#453); only a test that gives `view` has them in effect.
    std::optional<LivePlacementView> PlacementView() const { return counts_.view; }
    void MarkPlacementResultClosed() {
        ++counts_.marks;
        if (counts_.view) counts_.view->result_closed = true;
    }
    void ClearPlacementResultClosed() {
        ++counts_.mark_clears;
        if (counts_.view) counts_.view->result_closed = false;
    }

private:
    RestartStage live_;
    RestartCounts& counts_;
    const std::optional<AgentCondition>& condition_;
};

void WriteTestText(const fs::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    Check(static_cast<bool>(out), "a file of the test was written");
}

// Every folder and file under `folder`, with the bytes of each file.
std::map<std::string, std::string> TreeOf(const fs::path& folder) {
    std::map<std::string, std::string> tree;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        tree[fs::relative(entry.path(), folder).generic_string()] = entry.is_directory() ? std::string("<folder>") : synthetic::ReadText(entry.path());
    }
    return tree;
}

std::vector<std::string> NamesIn(const fs::path& folder) {
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(folder)) names.push_back(entry.path().filename().generic_string());
    std::ranges::sort(names);
    return names;
}

// The check of a hand step on the result screen: a total of at most `limit` counts along the seam is taken (0.0625 mm and 0.05 degree a count),
// a larger one is outside the envelope.
LiveHandCheck StepsWithin(std::int32_t limit, const m2::RegisteredMapping& base, const m2::HandCounts& total) {
    LiveHandCheck check;
    if (total.seam_dx > limit || total.seam_dx < -limit) {
        check.status = LiveHandCheck::Status::refused_envelope;
        check.exceeded = {"position"};
        return check;
    }
    check.status = LiveHandCheck::Status::accepted;
    check.mapping = m2::RegisteredMapping{base.pose, base.surface, std::nullopt};
    check.mapping.pose.tx_mm += 0.0625 * total.seam_dx;
    check.mapping.pose.rz_deg += 0.05 * total.rotation;
    return check;
}
LiveHandCheck SmallStepsOnly(const m2::RegisteredMapping& base, const m2::HandCounts& total) { return StepsWithin(12, base, total); }

// The shade a fake preview draws for a position (#446): 1 for the root's own position, 2 + the total along the seam otherwise, so that the
// picture of a crop tells which Δ it was drawn for.
std::uint8_t PreviewShade(const m2::ConfirmedPosition& position) {
    if (!position.manual_entered) return 1U;
    return static_cast<std::uint8_t>(2 + (position.manual_entered->seam_dx & 0x3F));
}

// The encoder the tests give the session: a JPEG of SOI, the first pixel and EOI, so that a crop's picture names the shade it was drawn with.
std::vector<std::uint8_t> ShadeJpeg(const WpdAgentPreviewCropPixels& frame) {
    if (frame.bytes.size() < 4U) return {};
    return {0xFFU, 0xD8U, frame.bytes[0], frame.bytes[1], frame.bytes[2], 0xFFU, 0xD9U};
}

// The shade in the picture of a crop made by ShadeJpeg (0: none).
std::uint8_t ShadeOf(const std::optional<WpdAgentV3ResultPreviewCrop>& crop) {
    if (!crop || crop->jpeg.size() != 7U) return 0U;
    return static_cast<std::uint8_t>(crop->jpeg[2]);
}

// A stage 3 session whose pair capture is a fake that makes a real run folder (its two originals and its version 1 report) and the basis of
// a remake: the real making of a version's folder and intent record (PrepareRemake), and a compose that writes the version's report into its
// folder, can be held running, and can be told to fail. No camera, no image, no writer.
struct AdjustRig {
    CaptureSandbox sandbox;
    records::TrustedRecordRoot root{records::TrustedRecordRoot::ForKnownFolder()};
    fs::path settings_folder;
    AgentCondition condition;
    std::optional<AgentCondition> in_force;
    m2::RegisteredMapping base;
    std::optional<WpdAgentResultRoot> next_root;              // the root the next capture leaves
    std::optional<m2::ConfirmedPosition> next_given;          // the position the next capture was given
    RestartCounts counts;
    std::mutex mutex;
    std::condition_variable changed;
    bool hold{false};                                         // a remake waits while this is set
    bool remaking{false};                                     // a remake waits now
    bool fail{false};                                         // the next remake makes no composite
    std::vector<m2::ConfirmedPosition> positions;             // the positions the remakes were given, in order
    std::vector<std::string> log;
    std::atomic<unsigned> captures{0};
    std::atomic<unsigned> checkers{0};
    std::string last_run_id;                                  // written by the capture's worker before `captures` is counted
    std::optional<records::RecordRun> last_run;
    // How the next capture ends (#449): whether the host lets Live start after it, whether the result offers a retake, and the rows the
    // result is padded to (0: not padded).
    bool may_restart{true};
    bool offer_retake{true};
    std::size_t pad_rows{0};
    // The worker of the next capture throws before it makes anything: the session ends that capture as one that was stopped.
    bool capture_fails{false};
    // The next capture stops at its checks before any shutter and says so as the capture's own function does (#456): the result of the stop
    // with the retake, no image, and `may_restart` as the capture decided it.
    bool stopped_at_checks{false};
    // Rows the capture adds after its composite (a mark of the calibration, a notice of the hold, of the hand and of the settings): they
    // are in the result of the capture and not in the result of a remake, which is made from the copy taken before them (M-7).
    RowList extra_rows;
    // The rows a remake is padded to with rows that the limit of the rows may drop (0: not padded).
    std::size_t pad_remake_rows{0};
    std::optional<WpdAgentV3Result> before_composite;          // the result of the last capture before its composite was added
    RowList made_rows;                                        // the rows of the result the last capture made
    // The check of a step (#446): the largest total it takes, whether a check waits, and the totals checked, in order.
    std::int32_t step_limit{12};
    bool check_hold{false};                                   // a check waits while this is set
    bool checking{false};                                     // a check waits now
    std::vector<m2::HandCounts> checked;
    // The preview of a remake (#446): fakes of the load and the drawing that read and write nothing.
    bool preview_hold{false};                                 // a drawing waits while this is set
    bool drawing{false};                                      // a drawing waits now
    std::optional<m2::RemakePreviewFailure> load_failure;     // the next load fails so
    bool draw_out_of_memory{false};                           // the next drawing runs out of memory
    std::atomic<unsigned> loads{0};
    std::atomic<unsigned> draws{0};                           // counted when a drawing ends
    std::vector<m2::ConfirmedPosition> drawn;                 // the positions the drawings were given, in order
    std::weak_ptr<const m2::RemakePreviewSource> source;      // the photos the last load gave
    // The clock of the session (#453): a test moves it by hand.
    WpdAgentStillClock::time_point clock_now{WpdAgentStillClock::now()};
    // The keep of a position as the calibration (#471): a stand-in for the host that reads and writes nothing. The requests it was given, in
    // order, and what it answers next.
    std::vector<WpdAgentHandKeepRequest> keeps;
    WpdAgentHandKeepOutcome keep_answer;
    std::optional<WpdCameraAgentV3Session<AdjustStage>> session;

    // `hold_live`: the host holds Live View stopped for a result that offers a retake (#449; WpdAgentStage3Boundaries::hold_live_for_result).
    // `with_keep`: the Agent was given the keep of a position as the calibration (#471).
    explicit AdjustRig(bool with_checker = true, bool with_preview = true, bool hold_live = false, bool with_keep = false) {
        const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
        const auto profile = synthetic::ReadText(fixture);
        Check(!profile.empty(), "the synthetic rig profile fixture is available");
        const auto settings = synthetic::MakeSettings(sandbox.Path() / "settings", synthetic::ProfileText(profile, false),
            m2::MountOrientation::normal, synthetic::TallRaster());
        settings_folder = settings.folder;
        condition = ReadAgentCondition(settings.folder);
        Check(condition.Read(), "the product condition reader loaded the generated revision");
        in_force = condition;
        base = m2::RegisteredMapping{condition.source.loaded_v3->condition.base_pose, m2::SurfacePlane{}, std::nullopt};
        next_root = WpdAgentResultRoot{WpdAgentResultRootKind::confirmed, base, {}, m2::ConfirmedPositionSource::auto_button};

        WpdAgentStage3Boundaries<AdjustStage> boundaries{root, [] { return std::string(64, 'a'); }};
        boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        boundaries.capture_ready = [](AdjustStage&) { return true; };
        boundaries.capture_lifetime_permits = [] { return true; };
        boundaries.before_capture_restart = [this] { ++counts.restart_logs; };
        boundaries.hold_live_for_result = hold_live;
        boundaries.clock = [this] { return clock_now; };
        boundaries.auto_adjust_available = [this](AdjustStage&) { return counts.estimate_available; };
        boundaries.auto_adjust = [](AdjustStage&, std::uint32_t) { return true; };
        boundaries.capture_log = [this](std::string_view line) {
            const std::lock_guard lock(mutex);
            log.emplace_back(line);
        };
        if (with_checker) {
            boundaries.result_hand_checker = [this](const m2::LoadedFixedCompositeConditionV3&) {
                ++checkers;
                return LiveHandChecker{[this](const m2::RegisteredMapping& base, const m2::HandCounts& total) {
                    std::int32_t limit = 12;
                    {
                        std::unique_lock lock(mutex);
                        checked.push_back(total);
                        checking = true;
                        changed.notify_all();
                        (void)changed.wait_for(lock, std::chrono::seconds{10}, [this] { return !check_hold; });
                        checking = false;
                        limit = step_limit;
                    }
                    return StepsWithin(limit, base, total);
                }};
            };
        }
        if (with_preview) boundaries.result_preview_encoder = ShadeJpeg;
        if (with_keep) {
            boundaries.recalibration.keep_hand = [this](const WpdAgentHandKeepRequest& request) {
                const std::lock_guard lock(mutex);
                keeps.push_back(request);
                return keep_answer;
            };
        }
        boundaries.freeze_capture = [this](AdjustStage&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t) -> std::optional<WpdAgentStillCaptureJob> {
            WpdAgentStillCaptureJob job;
            job.run = [this, id](CameraHoldSession&, WpdAgentStillCaptureControl&) { return Captured(id); };
            job.finish = [](const WpdAgentStillCaptureCompletion&) {};
            return std::optional{std::move(job)};
        };
        session.emplace(std::move(boundaries), counts, in_force);
        const auto first = session->State();
        const auto* state = std::get_if<WpdAgentV3StatePayload>(&first);
        Check(state && state->holds.size() == 1, "the new root has its first hold");
        WpdAgentV3Request release;
        release.press = WpdAgentV3Press::ReleaseCameraHold;
        release.seen_hold_serial = state->holds.front().hold_serial;
        Check(!session->Press(release), "the synthetic root is acknowledged before the capture");
        counts.camera = WpdAgentCameraState::Live;
        counts.start_allowed = false;
    }
    AdjustRig(const AdjustRig&) = delete;
    AdjustRig& operator=(const AdjustRig&) = delete;
    ~AdjustRig() {
        {
            const std::lock_guard lock(mutex);
            hold = false;
            check_hold = false;
            preview_hold = false;
        }
        changed.notify_all();
    }

    // The capture's worker: the run folder with the two originals and the version 1 report, the result with its composite, and the basis.
    WpdAgentStillCaptureCompletion Captured(const records::RunId& id) {
        if (capture_fails) throw std::runtime_error("test: the worker of the capture fails");
        if (stopped_at_checks) {
            WpdAgentStillCaptureCompletion stopped;
            stopped.result = wpd_agent_still_capture_detail::EmptyResult(id, capture_stage_text::ResultReason::StoppedBeforeCapture);
            stopped.may_restart = may_restart;
            last_run_id = id.Str();
            ++captures;
            return stopped;
        }
        const auto run = records::RecordRun::CreateExclusive(root, id);
        records::CreateRunPart(run, records::RunPart::review);
        WriteTestText(run.Path() / "review" / "uncalibrated-review.json", "version 1");
        for (const char* alias : {"CAM-A", "CAM-B"}) {
            fs::create_directories(run.Path() / "capture" / alias);
            WriteTestText(run.Path() / "capture" / alias / "original.jpg", alias);
        }
        WpdAgentStillCaptureCompletion completion;
        auto& result = completion.result;
        result.run_id = id.Str();
        result.camera_side = WpdAgentV3CameraSide::Complete;
        if (offer_retake) result.choices = {WpdAgentV3Choice::Retake};
        result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
            {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
        const auto before = result;
        before_composite = before;
        wpd_agent_still_capture_detail::AddComposite(result, SavedReview(GateCase::under_tolerance, {}));
        for (const auto& [kind, text] : extra_rows) result.rows.push_back({kind, text});
        while (pad_rows != 0U && result.rows.size() < pad_rows) result.rows.push_back({"result", "テスト用の行"});
        made_rows = RowsOfResult(result);
        // The seam view of the composite: its three crops are where the preview draws (#446).
        completion.seam_view = wpd_agent_still_capture_detail::MakeSeamViewAnswer(SavedReviewWithSeam({}), id.Str(), false);
        completion.may_restart = may_restart;
        WpdAgentRemakeBasis basis;
        basis.run_id = id.Str();
        basis.root = next_root;
        basis.condition_sha256 = condition.sha256;
        basis.prior_report_sha256 = std::string(64, 'e');
        basis.given = next_given;
        basis.condition = std::make_shared<const m2::LoadedFixedCompositeConditionV3>(*condition.source.loaded_v3);
        basis.prepare = [run](records::ReviewRevisionNumber revision, const std::vector<unsigned char>& intent) {
            return wpd_agent_still_capture_detail::PrepareRemake(run, revision, intent);
        };
        basis.compose = [this, run, before](records::ReviewRevisionNumber revision, const m2::ConfirmedPosition& position,
            WpdAgentStillClock::time_point) { return Remade(run, before, revision, position); };
        basis.load_preview = [this](const m2::ConfirmedPosition&) { return LoadedPreview(); };
        basis.draw_preview = [this](const WpdAgentPreviewSource& photos, const m2::ConfirmedPosition& position,
            std::span<const m2::RasterRect> rects, unsigned threads) { return DrawnPreview(photos, position, rects, threads); };
        completion.remake = std::move(basis);
        last_run_id = id.Str();
        last_run = run;
        ++captures;
        return completion;
    }

    // The remake's worker: waits while the test holds it, then writes the version's report into the version's folder only.
    WpdAgentRemakeOutcome Remade(const records::RecordRun& run, const WpdAgentV3Result& before, records::ReviewRevisionNumber revision,
        const m2::ConfirmedPosition& position) {
        WpdAgentRemakeOutcome outcome;
        try {
            bool failed = false;
            {
                std::unique_lock lock(mutex);
                positions.push_back(position);
                remaking = true;
                changed.notify_all();
                (void)changed.wait_for(lock, std::chrono::seconds{10}, [this] { return !hold; });
                remaking = false;
                failed = std::exchange(fail, false);
            }
            if (failed) {
                outcome.end = WpdAgentRemakeEnd::composite_unavailable;
                return outcome;
            }
            WriteTestText(records::RevisionReviewPath(run, revision) / "uncalibrated-review.json", "version " + std::to_string(revision.Value()));
            auto result = before;
            wpd_agent_still_capture_detail::AddComposite(result, SavedReview(GateCase::under_tolerance, {}), false, revision.Value());
            while (pad_remake_rows != 0U && result.rows.size() < pad_remake_rows) result.rows.push_back({"warningNote", "テスト用の行"});
            outcome.seam_view = wpd_agent_still_capture_detail::MakeSeamViewAnswer(SavedReviewWithSeam({}), before.run_id, false);
            outcome.end = WpdAgentRemakeEnd::saved;
            outcome.result = std::move(result);
        } catch (...) {
            outcome = {};
        }
        return outcome;
    }

    // The rows that the remake of `revision` makes by itself (the capture's own rows are not among them), padded as the rig pads them.
    RowList RemadeRows(std::uint32_t revision) const {
        auto result = before_composite.value();
        wpd_agent_still_capture_detail::AddComposite(result, SavedReview(GateCase::under_tolerance, {}), false, revision);
        while (pad_remake_rows != 0U && result.rows.size() < pad_remake_rows) result.rows.push_back({"warningNote", "テスト用の行"});
        return RowsOfResult(result);
    }

    // The load of the preview's photos: reads nothing. The photos cannot be made by a test (the type is opaque), so a counted stand-in is
    // given whose pointer is never read; the rig keeps a weak reference to see when the session lets it go.
    WpdAgentPreviewSource LoadedPreview() {
        ++loads;
        std::optional<m2::RemakePreviewFailure> failure;
        {
            const std::lock_guard lock(mutex);
            failure = std::exchange(load_failure, std::nullopt);
        }
        if (failure) throw m2::RemakePreviewUnavailable(*failure, "test: the load fails");
        const auto owner = std::make_shared<int>(0);
        WpdAgentPreviewSource photos(owner, reinterpret_cast<const m2::RemakePreviewSource*>(owner.get()));
        const std::lock_guard lock(mutex);
        source = photos;
        return photos;
    }

    // The drawing of the preview: waits while the test holds it, then gives each rectangle in the shade of its position. Writes nothing.
    WpdAgentPreviewDrawing DrawnPreview(const WpdAgentPreviewSource& photos, const m2::ConfirmedPosition& position,
        std::span<const m2::RasterRect> rects, unsigned threads) {
        bool out_of_memory = false;
        {
            std::unique_lock lock(mutex);
            drawn.push_back(position);
            drawing = true;
            changed.notify_all();
            (void)changed.wait_for(lock, std::chrono::seconds{10}, [this] { return !preview_hold; });
            drawing = false;
            out_of_memory = std::exchange(draw_out_of_memory, false);
        }
        ++draws;
        if (out_of_memory) throw std::bad_alloc();
        if (!photos || threads < 1U || threads > 256U)
            throw m2::RemakePreviewUnavailable(m2::RemakePreviewFailure::internal, "test: not the photos or not the threads");
        WpdAgentPreviewDrawing drawing_made;
        for (const auto& rect : rects) {
            drawing_made.regions.push_back(a0::m2::render::BgrImage{rect.width, rect.height,
                std::vector<std::uint8_t>(static_cast<std::size_t>(rect.width) * rect.height * 3U, PreviewShade(position))});
        }
        drawing_made.held_bytes = 3U * 1024U * 1024U;
        return drawing_made;
    }

    // Takes a pair capture and waits until its result is shown and Live runs again.
    std::string Capture() {
        const unsigned before = captures.load();
        const unsigned starts = counts.starts;
        WpdAgentV3Request capture;
        capture.press = WpdAgentV3Press::CapturePair;
        capture.seen_serial = 0;
        Check(!session->Press(capture), "the pair capture is taken");
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{10}; WpdAgentStillClock::now() < end;) {
            session->Tick();
            if (captures.load() == before + 1U && counts.starts == starts + 1U) {
                const auto answer = session->ResultAdjust();
                if (answer.run_id && *answer.run_id == last_run_id) return last_run_id;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error("the pair capture did not end with Live started again");
    }

    // Takes a pair capture and waits until its result is shown, whether or not Live starts again (#449).
    std::string CaptureShown() {
        const unsigned before = captures.load();
        WpdAgentV3Request capture;
        capture.press = WpdAgentV3Press::CapturePair;
        capture.seen_serial = 0;
        Check(!session->Press(capture), "the pair capture is taken");
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{10}; WpdAgentStillClock::now() < end;) {
            session->Tick();
            if (captures.load() == before + 1U) {
                const auto answer = session->ResultAdjust();
                if (answer.run_id && *answer.run_id == last_run_id) return last_run_id;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error("the pair capture did not show its result");
    }

    // The press that puts the result of `run` away (#449). The session answers no refusal for it.
    std::optional<WpdAgentV3PressCode> Dismiss(const std::string& run) {
        WpdAgentV3Request request;
        request.press = WpdAgentV3Press::DismissResult;
        request.dismiss_run_id = run;
        return session->Press(request);
    }

    WpdAgentV3StatePayload StatePayload() {
        const auto state = session->State();
        const auto* payload = std::get_if<WpdAgentV3StatePayload>(&state);
        Check(payload != nullptr, "the state keeps the rules of the client");
        return *payload;
    }

    // The lines of the capture log about the start of Live View (#449), in order.
    std::vector<std::string> LiveRestartLog() {
        const std::lock_guard lock(mutex);
        std::vector<std::string> lines;
        for (const auto& line : log) {
            if (line.find("live_restart=") != std::string::npos) lines.push_back(line);
        }
        return lines;
    }

    std::optional<WpdAgentV3PressCode> Adjust(WpdAgentV3ResultAdjustAction action, WpdAgentV2Direction direction = WpdAgentV2Direction::Right,
        WpdAgentV2StepSize size = WpdAgentV2StepSize::Coarse) {
        const auto answer = session->ResultAdjust();
        WpdAgentV3Request request;
        request.press = WpdAgentV3Press::AdjustResult;
        request.adjust_action = action;
        request.adjust_run_id = answer.run_id.value_or(std::string{});
        request.seen_adjust_serial = answer.adjust_serial;
        request.direction = direction;
        request.size = size;
        return session->Press(request);
    }

    std::optional<WpdAgentV3PressCode> PressOnly(WpdAgentV3Press press) {
        WpdAgentV3Request request;
        request.press = press;
        return session->Press(request);
    }

    // Ticks until no check of a step and no remake runs, and gives the answer; every answer on the way keeps the rules of the client.
    WpdAgentV3ResultAdjust Settle() {
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{10}; WpdAgentStillClock::now() < end;) {
            session->Tick();
            auto answer = session->ResultAdjust();
            const char* broken = CheckWpdAgentV3ResultAdjust(answer);
            Require(broken == nullptr, "the answer to resultAdjust keeps its rules", broken ? broken : "");
            // The sentence of a check, with or without the steps that wait behind it (#446).
            const bool checking = std::ranges::any_of(answer.rows, [](const std::string& row) {
                return row.starts_with(result_adjust_text::CheckingText());
            });
            const bool keeping = std::ranges::find(answer.rows, result_adjust_text::KeepingText()) != answer.rows.end();
            if (answer.status != WpdAgentV3ResultAdjustStatus::Remaking && !checking && !keeping) return answer;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error("the result screen did not settle");
    }

    // A step pressed on the answer whose adjustSerial is `seen` (the screen presses on before it has read the answer of its last press).
    std::optional<WpdAgentV3PressCode> StepOn(std::uint32_t seen, WpdAgentV2Direction direction = WpdAgentV2Direction::Right,
        WpdAgentV2StepSize size = WpdAgentV2StepSize::Fine, WpdAgentV3ResultAdjustAction action = WpdAgentV3ResultAdjustAction::Step) {
        WpdAgentV3Request request;
        request.press = WpdAgentV3Press::AdjustResult;
        request.adjust_action = action;
        request.adjust_run_id = last_run_id;
        request.seen_adjust_serial = seen;
        request.direction = direction;
        request.size = size;
        return session->Press(request);
    }

    // The answer to resultPreview, held to the rules of the client.
    WpdAgentV3ResultPreview Preview(std::optional<WpdAgentV3SeamCropSlot> slot = std::nullopt, std::uint32_t serial = 0) {
        auto answer = session->ResultPreviewAnswer(slot, serial);
        const char* broken = CheckWpdAgentV3ResultPreview(answer);
        Require(broken == nullptr, "the answer to resultPreview keeps its rules", broken ? broken : "");
        return answer;
    }

    // Ticks until the result screen settles and the preview neither loads nor draws, and gives the preview's answer. Every answer on the
    // way that carries a crop carries the one of the Δ entered then (`shade_now` gives its shade; 0: not looked at).
    WpdAgentV3ResultPreview SettlePreview(const std::function<std::uint8_t()>& shade_now = {}) {
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{10}; WpdAgentStillClock::now() < end;) {
            (void)Settle();
            const auto state = Preview();
            if (shade_now) {
                const auto top = Preview(WpdAgentV3SeamCropSlot::Top, state.preview_serial);
                Check(!top.crop || ShadeOf(top.crop) == shade_now(), "a crop is never one of another Δ than the one entered");
            }
            if (state.status != WpdAgentV3ResultPreviewStatus::Loading && state.status != WpdAgentV3ResultPreviewStatus::Drawing) return state;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error("the preview did not settle");
    }

    // Ticks until `ready` holds (read under the rig's lock).
    void TickUntil(const std::function<bool()>& ready, const char* what) {
        for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{10}; WpdAgentStillClock::now() < end;) {
            session->Tick();
            {
                const std::lock_guard lock(mutex);
                if (ready()) return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        throw std::runtime_error(what);
    }

    void HoldCheck(bool value) {
        {
            const std::lock_guard lock(mutex);
            check_hold = value;
        }
        changed.notify_all();
    }

    void HoldPreview(bool value) {
        {
            const std::lock_guard lock(mutex);
            preview_hold = value;
        }
        changed.notify_all();
    }

    bool SourceHeld() {
        const std::lock_guard lock(mutex);
        return !source.expired();
    }

    void Hold(bool value) {
        {
            const std::lock_guard lock(mutex);
            hold = value;
        }
        changed.notify_all();
    }

    bool Logged(std::string_view part) {
        const std::lock_guard lock(mutex);
        return std::ranges::any_of(log, [part](const std::string& line) { return line.find(part) != std::string::npos; });
    }

    std::optional<WpdAgentV3Result> ShownResult() {
        const auto state = session->State();
        const auto* payload = std::get_if<WpdAgentV3StatePayload>(&state);
        Check(payload != nullptr, "the state keeps the rules of the client");
        return payload->capture.result;
    }

    [[nodiscard]] fs::path RunPath() const { return last_run.value().Path(); }

    // The requests the stand-in of the keep was given so far (#471).
    std::vector<WpdAgentHandKeepRequest> Keeps() {
        const std::lock_guard lock(mutex);
        return keeps;
    }
    void AnswerKeep(WpdAgentHandKeepEnd end, std::string revision_sha256 = {}, bool may_be_written = false, double seen_difference_px = 0) {
        const std::lock_guard lock(mutex);
        keep_answer = {};
        keep_answer.seen_difference_px = seen_difference_px;
        keep_answer.end = end;
        keep_answer.sequence = end == WpdAgentHandKeepEnd::kept ? 2U : 0U;
        keep_answer.revision_sha256 = std::move(revision_sha256);
        keep_answer.may_be_written = may_be_written;
    }
};

bool HasRow(const WpdAgentV3ResultAdjust& answer, const std::string& row) {
    return std::ranges::find(answer.rows, row) != answer.rows.end();
}

// A step of the result screen is checked as a live hand step is; one that the check refuses, and one whose sum leaves the range of the counts,
// leave the entered amount as it was. Reset takes the amount off, and a remake with nothing new to make does nothing. An answer the Agent has
// not given and another run are refused (an older answer from the basis on is taken for a step since #446: ResultStepsPressedQuicklyAllEnter).
void ResultStepKeepsTheAmountWhenRefused() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    namespace say = result_adjust_text;
    AdjustRig rig;
    {
        const auto none = rig.session->ResultAdjust();
        Check(!none.run_id && !none.available && none.rows.empty() && CheckWpdAgentV3ResultAdjust(none) == nullptr,
            "before a capture the answer has no result and offers nothing");
    }
    const auto run = rig.Capture();
    auto answer = rig.Settle();
    Check(answer.available && answer.revision == 1U && answer.entered == say::EnteredText({}) && answer.rows == std::vector{say::HeadingText(), say::OnlyThisSheetText()} &&
        answer.allowed == WpdAgentV3ResultAdjustAllowed{true, false, false}, "a composite with a root is offered with nothing entered");

    WpdAgentV3Request old;
    old.press = WpdAgentV3Press::AdjustResult;
    old.adjust_action = Action::Step;
    old.adjust_run_id = run;
    old.seen_adjust_serial = answer.adjust_serial + 1U;
    Check(rig.session->Press(old) == Code::SeenSerialChanged, "a press made on another answer is refused");
    old.seen_adjust_serial = answer.adjust_serial;
    old.adjust_run_id = "run-1-1";
    Check(rig.session->Press(old) == Code::CompositeNotReady, "a press for a result that is not shown is refused");

    const auto coarse = LiveHandCountsOf(LiveHandButton::right, false);
    Check(!rig.Adjust(Action::Step), "a step is taken");
    answer = rig.Settle();
    Check(answer.entered == say::EnteredText(coarse) && answer.allowed == WpdAgentV3ResultAdjustAllowed{true, true, true} &&
        rig.checkers.load() == 1U, "an accepted step enters its amount; reset and remake can be pressed");
    const auto serial = answer.adjust_serial;
    Check(!rig.Adjust(Action::Step), "a second step is taken to the check");
    answer = rig.Settle();
    Check(answer.adjust_serial != serial && answer.entered == say::EnteredText(coarse) &&
        std::ranges::any_of(answer.rows, [](const std::string& row) { return row.starts_with("範囲の端です"); }),
        "a step the check refuses leaves the amount and says why");

    Check(!rig.Adjust(Action::Reset), "reset is taken");
    answer = rig.Settle();
    Check(answer.entered == say::EnteredText({}) && answer.allowed == WpdAgentV3ResultAdjustAllowed{true, false, false} &&
        answer.rows == std::vector{say::HeadingText(), say::OnlyThisSheetText()}, "reset takes the amount off and the refusal with it");
    Check(!rig.Adjust(Action::Remake) && !fs::exists(rig.RunPath() / "review-r0002") && !fs::exists(rig.RunPath() / "state"),
        "a remake of what is shown makes nothing");

    // A capture given a position set by hand at the end of the range: the next step leaves the range and is refused, unchecked.
    const auto fine = LiveHandCountsOf(LiveHandButton::right, true);
    m2::HandCounts edge;
    edge.seam_dx = fine.seam_dx > 0 ? std::numeric_limits<std::int32_t>::max() : std::numeric_limits<std::int32_t>::min();
    rig.next_root = WpdAgentResultRoot{WpdAgentResultRootKind::hand, rig.base, edge, m2::ConfirmedPositionSource::fixed_condition};
    m2::ConfirmedPosition given;
    given.mapping = rig.base;
    given.source = m2::ConfirmedPositionSource::manual;
    given.base_source = m2::ConfirmedPositionSource::fixed_condition;
    given.manual_entered = edge;
    given.serial = 4;
    given.condition_sha256 = rig.condition.sha256;
    rig.next_given = given;
    (void)rig.Capture();
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a step out of the range is taken as a press");
    answer = rig.Settle();
    LiveHandResult range;
    range.outcome = LiveHandOutcome::refused_range;
    Check(answer.entered == say::EnteredText({}) && HasRow(answer, say::StepRefusedText(range)) && rig.checkers.load() == 1U,
        "a sum out of the range is refused before the check and the amount stays");
}

// A remake makes its own folder and intent record and nothing else: the originals, the version 1 report and the condition stay byte for byte,
// earlier versions stay, a folder that is there already is not used and its number is not used again, and a failed remake keeps the version
// that is shown.
void ResultRemakeWritesOnlyItsOwnVersion() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    using Source = m2::ConfirmedPositionSource;
    namespace say = result_adjust_text;
    AdjustRig rig;
    const auto run_id = rig.Capture();
    const auto run = rig.RunPath();
    const auto originals = TreeOf(run / "capture");
    const auto first = TreeOf(run / "review");
    const auto settings = TreeOf(rig.settings_folder);
    const auto coarse = LiveHandCountsOf(LiveHandButton::right, false);

    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.Settle();
    // The folder of version 2 is there already: refused, nothing written, and the number is not used again.
    Check(fs::create_directory(run / "review-r0002"), "a folder of version 2 is left in the run");
    Check(rig.Adjust(Action::Remake) == Code::CompositeNotReady && rig.Logged("reason=folder_exists") &&
        fs::is_empty(run / "review-r0002") && !fs::exists(run / "state" / "revision-0002.json"),
        "a version whose folder is there is refused and writes nothing");
    auto answer = rig.Settle();
    Check(answer.revision == 1U && answer.allowed.remake, "the shown version stays and a remake can be pressed again");

    Check(!rig.Adjust(Action::Remake), "the remake of version 3 starts");
    answer = rig.Settle();
    Check(answer.revision == 3U && answer.status == WpdAgentV3ResultAdjustStatus::Idle && answer.entered == say::EnteredText(coarse) &&
        !answer.allowed.remake && answer.allowed.reset, "version 3 is shown with the amount it was made with");
    const auto shown = rig.ShownResult();
    Check(shown && shown->revision == 3U && std::ranges::any_of(shown->rows, [](const auto& row) { return row.kind == "revision"; }),
        "the state's result is version 3 and says so");
    const auto intent3 = synthetic::ReadText(run / "state" / "revision-0003.json");
    Check(intent3.starts_with("{\"schema\":\"a0.wpd-result-revision.v2\",\"runId\":\"" + run_id +
        "\",\"revision\":3,\"shownRevision\":1,") &&
        intent3.find("\"delta\":{\"seamDx\":" + std::to_string(coarse.seam_dx) + ",\"seamDy\":0,\"rotation\":0}") != std::string::npos,
        "the intent record of version 3 is written before it is made");
    Check(synthetic::ReadText(run / "review-r0003" / "uncalibrated-review.json") == "version 3", "version 3 is in its own folder");

    // Back to 0: version 4 is the root's base with the root's source.
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Left), "a step back is taken");
    answer = rig.Settle();
    Check(answer.entered == say::EnteredText({}) && answer.allowed.remake, "a sum of 0 is entered without a check and can be made");
    Check(!rig.Adjust(Action::Remake), "the remake of version 4 starts");
    answer = rig.Settle();
    Check(answer.revision == 4U && synthetic::ReadText(run / "state" / "revision-0004.json").find("\"revision\":4,\"shownRevision\":3,") !=
        std::string::npos, "version 4 is made from version 3 on the screen");
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.positions.size() == 2U, "two remakes were composed");
        const auto& hand = rig.positions[0];
        const auto& back = rig.positions[1];
        Check(hand.source == Source::manual && hand.base_source == Source::auto_button && hand.manual_entered == coarse &&
            hand.mapping.pose.tx_mm == rig.base.pose.tx_mm + 0.0625 * coarse.seam_dx && hand.condition_sha256 == rig.condition.sha256,
            "version 3 was made with the solved hand position, its total and the root's source");
        Check(back.source == Source::auto_button && !back.manual_entered && LivePlacementSameMapping(back.mapping, rig.base),
            "version 4 was made with the root's base and source");
    }

    // A remake that makes no composite: the shown version, its folder and its record stay; the failed version's folder stays as it was left.
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a fine step is taken");
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.fail = true;
    }
    Check(!rig.Adjust(Action::Remake), "the remake of version 5 starts");
    answer = rig.Settle();
    Check(answer.revision == 4U && answer.status == WpdAgentV3ResultAdjustStatus::Failed &&
        HasRow(answer, say::RemakeFailedText(say::RemakeFailure::composite_unavailable)) && answer.allowed.remake,
        "a failed remake says why and keeps version 4");
    Check(fs::is_directory(run / "review-r0005") && fs::exists(run / "state" / "revision-0005.json"), "the failed version's folder and record stay");

    // What the remakes left in the run: their folders and their intent records, nothing else; the rest byte for byte.
    Check(NamesIn(run) == std::vector<std::string>{"capture", "review", "review-r0002", "review-r0003", "review-r0004", "review-r0005", "state"},
        "the remakes add their own folders and the state folder only");
    Check(NamesIn(run / "state") == std::vector<std::string>{"revision-0003.json", "revision-0004.json", "revision-0005.json"},
        "an intent record for each version that was started");
    Check(TreeOf(run / "capture") == originals && TreeOf(run / "review") == first && TreeOf(rig.settings_folder) == settings,
        "the originals, the version 1 report and the condition are not touched");
    Check(synthetic::ReadText(run / "review-r0003" / "uncalibrated-review.json") == "version 3" &&
        synthetic::ReadText(run / "review-r0004" / "uncalibrated-review.json") == "version 4", "earlier versions stay");
}

// While a remake runs: no camera is used, so Live, the hand steps of the live view and back to automatic keep their own rules; the capture
// row says the capture's refusal; every other press waits for the remake. The state keeps the rules of the client all along.
void ResultRemakeHoldsOnlyWhatItMust() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    using Press = WpdAgentV3Press;
    namespace say = result_adjust_text;
    AdjustRig rig;
    const auto run = rig.Capture();
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.Settle();
    rig.Hold(true);
    Check(!rig.Adjust(Action::Remake), "the remake starts");

    const auto answer = rig.session->ResultAdjust();
    Check(CheckWpdAgentV3ResultAdjust(answer) == nullptr && answer.status == WpdAgentV3ResultAdjustStatus::Remaking &&
        answer.allowed == WpdAgentV3ResultAdjustAllowed{} && answer.rows.size() == 3U && answer.rows[0] == say::HeadingText() &&
        answer.rows[1] == say::OnlyThisSheetText() && answer.rows[2].starts_with(say::RemakingReasonText()),
        "the answer says the remake runs and allows nothing, with the scope of the adjustment right after the heading");

    const auto state_variant = rig.session->State();
    const auto* state = std::get_if<WpdAgentV3StatePayload>(&state_variant);
    Check(state != nullptr && state->presses.size() == kWpdAgentV3Presses.size(), "the state during a remake keeps the rules of the client");
    Check(state->capture.result && state->capture.result->run_id == run, "the shown result stays while it is made again");
    for (const auto& row : state->presses) {
        if (row.press == Press::StartLive) {
            Check(!row.allowed && row.reason == "ライブを開始できません", "StartLive keeps the live view's own row");
        } else if (row.press == Press::StopLive || row.press == Press::StepPosition) {
            Check(row.allowed, "StopLive and the live hand step keep the live view's own rows");
        } else if (row.press == Press::CapturePair) {
            Check(!row.allowed && !row.reason.empty(), "a capture waits for the remake");
        } else if (row.press != Press::ReturnToAutomatic) {
            Check(!row.allowed && row.reason == say::RemakingReasonText(), "every other press says the remake runs");
        }
    }
    for (const auto press : {Press::ReleaseCameraHold, Press::ApproveCaptureSettings, Press::AutoFocus, Press::FocusNear, Press::FocusFar,
             Press::AutoAdjust, Press::PrepareRecordingDestination, Press::CapturePair}) {
        Check(rig.PressOnly(press) == Code::CaptureRunning, "a press that would use the cameras or the result waits for the remake");
    }
    Check(rig.Adjust(Action::Step) == Code::CaptureRunning && rig.Adjust(Action::Reset) == Code::CaptureRunning,
        "the result screen's own buttons wait for the remake");

    // Live stops and starts again while the remake runs.
    const auto stops = rig.counts.stops;
    const auto starts = rig.counts.starts;
    Check(!rig.PressOnly(Press::StopLive) && rig.counts.stops == stops + 1U, "Live can be stopped during a remake");
    rig.session->Tick();
    Check(!rig.PressOnly(Press::StartLive) && rig.counts.starts == starts + 1U, "Live can be started during a remake");

    rig.Hold(false);
    const auto done = rig.Settle();
    Check(done.revision == 2U && done.status == WpdAgentV3ResultAdjustStatus::Idle && done.allowed.step, "the remake ends and version 2 is shown");
    const auto after = rig.session->State();
    const auto* ended = std::get_if<WpdAgentV3StatePayload>(&after);
    Check(ended != nullptr && std::ranges::any_of(ended->presses, [](const auto& row) {
        return row.press == Press::ReleaseCameraHold || row.press == Press::AutoAdjust;
    }), "the state after the remake is the ordinary one again");
}

// A remake needs the condition the capture composed with: none drawn refuses it for now; another one refuses it for good (the screen says
// so and offers nothing more). No folder and no record is made either way.
void ResultRemakeRefusesAnotherCondition() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    namespace say = result_adjust_text;
    AdjustRig rig;
    (void)rig.Capture();
    const auto run = rig.RunPath();
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.Settle();

    rig.in_force.reset();
    Check(rig.Adjust(Action::Remake) == Code::CompositeNotReady, "with no condition drawn a remake is refused");
    auto answer = rig.Settle();
    Check(answer.available && answer.allowed.remake, "a condition that is not drawn yet refuses for now only");

    auto other = rig.condition;
    other.sha256 = std::string(64, 'f');
    // The condition that is drawn is the loaded one; `sha256` is the file on disk.
    if (other.source.loaded_v3) other.source.loaded_v3->file_sha256 = std::string(64, 'f');
    rig.in_force = other;
    Check(rig.Adjust(Action::Remake) == Code::CompositeNotReady && rig.Logged("reason=condition_changed"),
        "with another condition drawn a remake is refused");
    answer = rig.Settle();
    Check(!answer.available && answer.rows == std::vector{say::ConditionChangedText()} && answer.allowed == WpdAgentV3ResultAdjustAllowed{} &&
        answer.revision == 1U, "the screen says the calibration changed and offers nothing");
    rig.in_force = rig.condition;
    Check(rig.Adjust(Action::Remake) == Code::CompositeNotReady && !rig.session->ResultAdjust().available,
        "the condition of the capture drawn again does not bring the offer back");
    Check(!fs::exists(run / "review-r0002") && !fs::exists(run / "state"), "a refused remake makes no folder and no record");
}

// The next capture's result replaces the hand adjustment: its own root, nothing entered, version 1. A capture with no root is not offered.
bool SamePose(const m2::content_registration::PoseParameters& left, const m2::content_registration::PoseParameters& right) {
    return left.rx_deg == right.rx_deg && left.ry_deg == right.ry_deg && left.rz_deg == right.rz_deg && left.tx_mm == right.tx_mm &&
        left.ty_mm == right.ty_mm && left.tz_percent == right.tz_percent;
}

// #471: the position that the hand amount gives is kept as the calibration. The host is asked on the condition of the result with the pose
// that a remake composes with, the screen says what came of it, and the adjustment goes on from the revision that was placed.
void ResultKeepMakesThePositionTheCalibration() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    using End = WpdAgentHandKeepEnd;
    namespace say = result_adjust_text;
    AdjustRig rig(true, true, false, true);
    (void)rig.Capture();
    auto answer = rig.Settle();
    Check(answer.available && answer.rows == std::vector{say::HeadingText(), say::OnlyThisSheetText(true)} &&
        answer.allowed == WpdAgentV3ResultAdjustAllowed{true, false, false, false},
        "with nothing entered nothing can be kept, and the scope row names the keep");
    Check(rig.Adjust(Action::Keep) == Code::CompositeNotReady && rig.Keeps().empty(), "a keep with nothing entered is refused and the host is not asked");

    Check(!rig.Adjust(Action::Step), "a step is taken");
    answer = rig.Settle();
    Check(answer.allowed == WpdAgentV3ResultAdjustAllowed{true, true, true, true}, "the position that was entered can be kept");
    Check(rig.StepOn(answer.adjust_serial - 1U, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine, Action::Keep) == Code::SeenSerialChanged &&
        rig.Keeps().empty(), "a keep pressed on an older answer is refused");

    const std::string kept_sha(64, 'c');
    rig.AnswerKeep(End::kept, kept_sha);
    Check(!rig.Adjust(Action::Keep), "a keep is taken");
    answer = rig.Settle();
    auto keeps = rig.Keeps();
    Require(keeps.size() == 1U, "the host is asked once for one keep", "");
    Check(keeps[0].condition_sha256 == rig.condition.sha256 && keeps[0].threads >= 1U && keeps[0].threads <= 256U,
        "the host is asked on the condition that the composite was made with");
    Check(keeps[0].surface.IsZero() && !HasRow(answer, say::KeepPositionOnlyText()), "a position on the table plane is given with no paper surface");
    Check(HasRow(answer, say::KeptText()) && answer.allowed == WpdAgentV3ResultAdjustAllowed{true, true, true, false} && answer.revision == 1U &&
        rig.Logged("stage=keep outcome=kept"), "the screen says that the position was kept; the result and the amount stay");

    // The live session still draws with the condition of the capture (Live View reads the new revision at its next start): the revision
    // that was placed is known to be in force, so the composite is still made again, with the pose that was kept.
    Check(!rig.Adjust(Action::Remake), "a remake is taken after the keep");
    answer = rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        Check(answer.revision == 2U && rig.positions.size() == 1U && SamePose(rig.positions.back().mapping.pose, keeps[0].pose),
            "the remake composes with the pose that was kept");
    }
    Check(HasRow(answer, say::KeptText()) && !answer.allowed.keep, "the amount on the screen is still the one that was kept");

    // A further step is kept on the revision that the first keep placed. A keep that places nothing says why and can be pressed again.
    // (A turn: the rig's check takes at most one coarse step along the seam.)
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::RotateCw, WpdAgentV2StepSize::Fine), "a further step is taken");
    answer = rig.Settle();
    Check(answer.allowed.keep && !HasRow(answer, say::KeptText()), "another amount can be kept");
    rig.AnswerKeep(End::outside_range);
    Check(!rig.Adjust(Action::Keep), "the second keep is taken");
    answer = rig.Settle();
    keeps = rig.Keeps();
    Require(keeps.size() == 2U, "the host is asked for the second keep", "");
    Check(keeps[1].condition_sha256 == kept_sha && !SamePose(keeps[1].pose, keeps[0].pose), "the second keep goes on the revision of the first, with the new pose");
    Check(HasRow(answer, say::KeepFailedText(say::KeepFailure::outside_range)) && answer.allowed.keep && answer.available,
        "a pose outside the range is said and the adjustment goes on");
    rig.AnswerKeep(End::write_failed, {}, true);
    Check(!rig.Adjust(Action::Keep), "the third keep is taken");
    answer = rig.Settle();
    Check(HasRow(answer, say::KeepFailedText(say::KeepFailure::may_be_written)), "a write that stopped half way says that the calibration may have changed");
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::RotateCcw, WpdAgentV2StepSize::Fine), "a step back is taken");
    answer = rig.Settle();
    Check(!HasRow(answer, say::KeepFailedText(say::KeepFailure::may_be_written)) && HasRow(answer, say::KeptText()) && !answer.allowed.keep,
        "the next press takes the failure off; back on the amount that was kept there is nothing to keep");

    // The host finds another revision in force: the adjustment of this result is over, as after a remake that found it.
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::RotateCw, WpdAgentV2StepSize::Fine), "a step is taken");
    (void)rig.Settle();
    rig.AnswerKeep(End::condition_changed);
    Check(!rig.Adjust(Action::Keep), "the keep is taken");
    answer = rig.Settle();
    Check(!answer.available && answer.rows == std::vector{say::ConditionChangedText()} && answer.allowed == WpdAgentV3ResultAdjustAllowed{},
        "a keep that found another calibration in force ends the adjustment of this result");
}

// #471: a result whose position has a paper surface (an estimate fitted the paper's height). The host is given the surface with the pose:
// it is the host that turns the two into the pose of the record. The row about the paper's slope is said only when the host says that the
// kept position is away from the drawn one along the seam.
void ResultKeepGivesThePaperSurface() {
    using Action = WpdAgentV3ResultAdjustAction;
    using End = WpdAgentHandKeepEnd;
    namespace say = result_adjust_text;
    AdjustRig rig(true, true, false, true);
    m2::ConfirmedPosition given;
    given.mapping = rig.base;
    given.mapping.surface.h0_mm = 1.25;
    given.source = m2::ConfirmedPositionSource::auto_button;
    given.serial = 4;
    given.condition_sha256 = rig.condition.sha256;
    rig.next_given = given;
    // The root that the capture leaves is what the hand adjustment starts from: the position with its paper surface.
    rig.next_root = WpdAgentResultRoot{WpdAgentResultRootKind::confirmed, given.mapping, {}, m2::ConfirmedPositionSource::auto_button};
    (void)rig.Capture();
    Check(!rig.Adjust(Action::Step), "with a paper surface: a step is taken");
    (void)rig.Settle();
    rig.AnswerKeep(End::kept, std::string(64, 'c'));
    Check(!rig.Adjust(Action::Keep), "with a paper surface: a keep is taken");
    auto answer = rig.Settle();
    auto keeps = rig.Keeps();
    Require(keeps.size() == 1U, "with a paper surface: the host is asked once", "");
    Check(keeps[0].surface.h0_mm == 1.25 && keeps[0].surface.slope_x == 0.0 && keeps[0].surface.slope_y == 0.0,
        "the host is given the paper surface of the position that was drawn, with its pose");
    Check(HasRow(answer, say::KeptText()) && !HasRow(answer, say::KeepPositionOnlyText()),
        "a kept position that is the drawn one along the seam is said as kept, and nothing more");

    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::RotateCw, WpdAgentV2StepSize::Fine), "with a paper surface: a further step is taken");
    (void)rig.Settle();
    rig.AnswerKeep(End::kept, std::string(64, 'd'), false, say::kKeptDifferenceSaidPx + 0.25);
    Check(!rig.Adjust(Action::Keep), "with a paper surface: the second keep is taken");
    answer = rig.Settle();
    keeps = rig.Keeps();
    Require(keeps.size() == 2U, "with a paper surface: the host is asked for the second keep", "");
    Check(keeps[1].surface.h0_mm == 1.25, "the second keep is given the paper surface as well");
    Check(HasRow(answer, say::KeptText()) && HasRow(answer, say::KeepPositionOnlyText()),
        "a kept position that is away from the drawn one along the seam says that the paper's slope is not kept");
}

// #471: after a keep the adjustment follows the condition that the live session reads at its next start: the kept revision goes on, any
// other revision ends it. Without the keep nothing of the screen changes.
void ResultKeepFollowsTheConditionThatIsDrawn() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    using End = WpdAgentHandKeepEnd;
    namespace say = result_adjust_text;
    {
        AdjustRig plain;
        (void)plain.Capture();
        Check(!plain.Adjust(Action::Step), "a step is taken");
        const auto answer = plain.Settle();
        Check(answer.rows == std::vector{say::HeadingText(), say::OnlyThisSheetText()} && !answer.allowed.keep &&
            plain.Adjust(Action::Keep) == Code::CompositeNotReady, "an Agent without the keep offers none and refuses its press");
    }
    AdjustRig rig(true, true, false, true);
    (void)rig.Capture();
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.Settle();
    const std::string kept_sha(64, 'c');
    rig.AnswerKeep(End::kept, kept_sha);
    Check(!rig.Adjust(Action::Keep), "a keep is taken");
    (void)rig.Settle();

    auto kept = rig.condition;
    kept.sha256 = kept_sha;
    if (kept.source.loaded_v3) kept.source.loaded_v3->file_sha256 = kept_sha;
    rig.in_force = kept;
    Check(!rig.Adjust(Action::Remake), "with the kept revision drawn a remake is taken");
    Check(rig.Settle().revision == 2U, "version 2 is shown");
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::RotateCw, WpdAgentV2StepSize::Fine), "a further step is taken");
    Check(rig.Settle().allowed.keep, "another amount can be kept on the kept revision");

    auto other = rig.condition;
    other.sha256 = std::string(64, 'f');
    if (other.source.loaded_v3) other.source.loaded_v3->file_sha256 = std::string(64, 'f');
    rig.in_force = other;
    Check(rig.Adjust(Action::Keep) == Code::CompositeNotReady && rig.Keeps().size() == 1U && rig.Logged("stage=keep outcome=refused reason=condition_changed"),
        "with another revision drawn a keep is refused and the host is not asked");
    const auto answer = rig.Settle();
    Check(!answer.available && answer.rows == std::vector{say::ConditionChangedText()}, "the screen says the calibration changed");
}

// #471: the composite of a decided calibration is offered for the hand adjustment with the basis that came with it. The live session still
// draws with the condition of before the calibration; the condition that the calibration read when it composed says which one is in force.
void CalibrationResultIsOfferedForTheHandAdjustment() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    using End = WpdAgentHandKeepEnd;
    namespace say = result_adjust_text;
    const std::string written(64, 'b');
    const auto shown = [&](AdjustRig& rig, std::string_view run, WpdAgentCapturePurpose purpose, std::string in_force) {
        auto made = rig.Captured(records::RunId::Check(run).value());
        made.remake->condition_sha256 = written;   // the composite was made with the revision that the calibration wrote
        rig.session->ShowCalibrationResult(std::move(made.result), purpose, std::move(made.seam_view), std::move(made.remake), std::move(in_force));
    };
    {
        AdjustRig rig(true, true, false, true);
        shown(rig, "run-300-1", WpdAgentCapturePurpose::calibration_decided, written);
        auto answer = rig.Settle();
        Check(answer.available && answer.rows == std::vector{say::HeadingText(), say::OnlyThisSheetText(true)} && answer.allowed.step,
            "the composite of a decided calibration is offered");
        Check(!rig.Adjust(Action::Step), "a step is taken on it");
        answer = rig.Settle();
        Check(answer.allowed.remake && answer.allowed.keep, "its position can be made again and kept");
        Check(!rig.Adjust(Action::Remake), "a remake is taken while the live session still holds the condition of before");
        Check(rig.Settle().revision == 2U, "version 2 of the calibration's composite is shown");
        rig.AnswerKeep(End::kept, std::string(64, 'c'));
        Check(!rig.Adjust(Action::Keep), "a keep is taken");
        answer = rig.Settle();
        const auto keeps = rig.Keeps();
        Check(keeps.size() == 1U && keeps[0].condition_sha256 == written && HasRow(answer, say::KeptText()),
            "the keep goes on the revision that the calibration wrote");
    }
    {
        // A composite that was not made with the condition read as the one in force (the shot's own condition was kept): the live session
        // is asked as for a pair capture, and it draws with another condition.
        AdjustRig rig(true, true, false, true);
        shown(rig, "run-300-2", WpdAgentCapturePurpose::calibration_decided, std::string(64, 'd'));
        Check(rig.Settle().available && !rig.Adjust(Action::Step), "it is offered and a step is taken");
        (void)rig.Settle();
        Check(rig.Adjust(Action::Remake) == Code::CompositeNotReady && !rig.Settle().available, "a remake finds another condition drawn");
    }
    {
        // A drawing pair that only a deadline or a hold stopped is not a decided calibration: nothing is offered and nothing is said.
        AdjustRig rig(true, true, false, true);
        shown(rig, "run-300-3", WpdAgentCapturePurpose::calibration_drawing, written);
        const auto answer = rig.Settle();
        Check(!answer.available && answer.rows.empty() && rig.Adjust(Action::Step) == Code::CompositeNotReady,
            "the result of a calibration shot is not offered");
    }
}

void NextCaptureReplacesTheHandAdjustment() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    using Source = m2::ConfirmedPositionSource;
    namespace say = result_adjust_text;
    AdjustRig rig;
    const auto first = rig.Capture();
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.Settle();
    Check(!rig.Adjust(Action::Remake), "version 2 is made");
    Check(rig.Settle().revision == 2U, "version 2 is shown");

    // The next capture was given a position set by hand: its root is that position's base and count.
    m2::RegisteredMapping hand_base = rig.base;
    hand_base.pose.ty_mm += 0.25;
    rig.next_root = WpdAgentResultRoot{WpdAgentResultRootKind::hand, hand_base, m2::HandCounts{8, 0, 0}, Source::fixed_condition};
    m2::ConfirmedPosition given;
    given.mapping = SmallStepsOnly(hand_base, m2::HandCounts{8, 0, 0}).mapping;
    given.source = Source::manual;
    given.base_source = Source::fixed_condition;
    given.manual_entered = m2::HandCounts{8, 0, 0};
    given.serial = 6;
    given.condition_sha256 = rig.condition.sha256;
    rig.next_given = given;
    const auto second = rig.Capture();
    auto answer = rig.Settle();
    Check(second != first && answer.run_id == second && answer.revision == 1U && answer.entered == say::EnteredText({}) &&
        answer.rows == std::vector{say::HeadingText(), say::OnlyThisSheetText()} && answer.allowed == WpdAgentV3ResultAdjustAllowed{true, false, false},
        "the next capture starts from its own root with nothing entered");
    const auto shown = rig.ShownResult();
    Check(shown && shown->run_id == second && !shown->revision, "the next capture's own composite is version 1");
    Check(!fs::exists(rig.RunPath() / "review-r0002"), "the new run has no version of its own yet");

    const auto fine = LiveHandCountsOf(LiveHandButton::right, true);
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a step on the hand root is taken");
    (void)rig.Settle();
    Check(!rig.Adjust(Action::Remake), "version 2 of the second run is made");
    Check(rig.Settle().revision == 2U, "version 2 of the second run is shown");
    {
        const std::lock_guard lock(rig.mutex);
        const auto& position = rig.positions.back();
        Check(position.source == Source::manual && position.base_source == Source::fixed_condition &&
            position.manual_entered == m2::AddHandCounts(m2::HandCounts{8, 0, 0}, fine) && position.serial == 6U &&
            position.condition_sha256 == rig.condition.sha256, "the hand amount is counted from the capture's own count");
    }

    // A capture that leaves no root: the composite is not offered and a step is refused.
    rig.next_root.reset();
    rig.next_given.reset();
    (void)rig.Capture();
    answer = rig.Settle();
    Check(!answer.available && answer.revision == 1U && answer.rows == std::vector{say::NotOfferedText()},
        "a composite without a root is not offered and says so");
    Check(rig.Adjust(Action::Step) == Code::CompositeNotReady, "a step on a composite that is not offered is refused");
}

// resultAdjust is an optional part: answered when the session was given the check of a hand step, and an unknown operation otherwise.
void ResultAdjustIsAnOptionalPart() {
    for (const bool with_checker : {true, false}) {
        AdjustRig rig(with_checker);
        WpdCameraAgentV3Dispatcher<WpdCameraAgentV3Session<AdjustStage>> dispatcher(*rig.session, 1, [] { return true; });
        WpdAgentV3Request request;
        request.request_id = "test-result-adjust";
        request.operation = WpdAgentV3Operation::ResultAdjust;
        const auto response = dispatcher.Handle(BuildWpdAgentV3Request(request));
        if (with_checker) {
            Check(rig.session->SupportsResultAdjust() && response.find("\"ResultAdjust\"") != std::string::npos &&
                response.find("\"available\":false") != std::string::npos, "resultAdjust is answered with the check of a hand step");
        } else {
            Check(!rig.session->SupportsResultAdjust() && response.find("UnsupportedOperation") != std::string::npos &&
                response.find("\"available\"") == std::string::npos, "resultAdjust is an unknown operation without it");
        }
    }
}

// A DismissResult press as text with a run written as it is (to break its form).
std::string DismissPressText(const std::string& press_id, const std::string& run) {
    return "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"test-result-dismiss\","
           "\"operation\":\"press\",\"payload\":{\"press\":\"DismissResult\",\"pressId\":\"" + press_id + "\",\"runId\":\"" + run + "\"}}";
}

// The press DismissResult is an optional part: read and answered when the session holds Live View for the result, an unknown press
// otherwise. The answer repeats the press, the press id and the run; a press id is single-use; a refusal of the form is the one of the other
// presses; the press sends the one start once, through the dispatcher.
void ResultDismissIsAnOptionalPart() {
    const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
    const auto request_of = [](std::string_view id, std::string_view run) {
        WpdAgentV3Request request;
        request.request_id = "test-result-dismiss";
        request.operation = WpdAgentV3Operation::Press;
        request.press = WpdAgentV3Press::DismissResult;
        request.press_id = std::string(id);
        request.dismiss_run_id = std::string(run);
        return request;
    };
    const std::string first(32, 'a');
    {
        AdjustRig rig(true, true, true);
        WpdCameraAgentV3Dispatcher<WpdCameraAgentV3Session<AdjustStage>> dispatcher(*rig.session, 1, [] { return true; });
        const auto run = rig.CaptureShown();
        const auto request = request_of(first, run);
        const auto answer = dispatcher.Handle(BuildWpdAgentV3Request(request));
        const auto read = ParseWpdAgentV3Response(answer, WpdAgentV3ResponseExpectation::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
        Check(read.ok && read.response.success && read.response.result_code == "PressAccepted", "the press is accepted");
        Check(rig.counts.starts == 1U && rig.counts.restart_logs == 1U, "the press that came through the dispatcher sent one start");
        const auto again = dispatcher.Handle(BuildWpdAgentV3Request(request));
        Check(again.find("PressAlreadySeen") != std::string::npos && rig.counts.starts == 1U, "the same press id is refused and sends nothing");
        const auto other = request_of(std::string(32, 'b'), run);
        const auto accepted = dispatcher.Handle(BuildWpdAgentV3Request(other));
        Check(accepted.find("PressAccepted") != std::string::npos && rig.counts.starts == 1U, "a new press id is accepted and sends nothing more");
        const auto bad_run = dispatcher.Handle(DismissPressText(std::string(32, 'c'), "latest"));
        Check(bad_run.find("InvalidFieldType") != std::string::npos && rig.counts.starts == 1U, "a run that is not a run id is refused by its form");
    }
    {
        AdjustRig rig(true, true, false);
        WpdCameraAgentV3Dispatcher<WpdCameraAgentV3Session<AdjustStage>> dispatcher(*rig.session, 1, [] { return true; });
        const auto answer = dispatcher.Handle(BuildWpdAgentV3Request(request_of(first, "run-1-1")));
        Check(answer.find("UnknownPress") != std::string::npos && answer.find("PressAccepted") == std::string::npos,
            "the press is an unknown press without the boundary");
    }
}

// ---- The preview of a remake and the steps pressed faster than the check (#446, T-P6 and the session's part of T-P4) ----

// The shade the rig's preview draws for Δ on the rig's own root (a position not set by hand, count 0): the total is Δ.
std::uint8_t ShadeOfDelta(const m2::HandCounts& delta) {
    if (delta.IsZero()) return 1U;
    return static_cast<std::uint8_t>(2 + (delta.seam_dx & 0x3F));
}

// T-P6 1, 3 and 4: steps pressed faster than the check wait behind it and all enter, in the order pressed, each checked on the amount entered
// before it. A step or a reset is taken on any answer from the basis on (a reset moves the basis), a remake only on the newest answer. While
// ten steps wait the eleventh is refused with captureRunning, and reset and remake wait for the check and the steps.
void ResultStepsPressedQuicklyAllEnter() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Code = WpdAgentV3PressCode;
    using Direction = WpdAgentV2Direction;
    namespace say = result_adjust_text;
    AdjustRig rig;
    (void)rig.Capture();
    auto answer = rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    const auto right = LiveHandCountsOf(LiveHandButton::right, true);
    const auto left = LiveHandCountsOf(LiveHandButton::left, true);
    const std::array directions{Direction::Right, Direction::Right, Direction::Left, Direction::Right, Direction::Right};

    // Five steps on the answer before the first one: the first is checked, the four behind it wait.
    const auto seen = answer.adjust_serial;
    rig.HoldCheck(true);
    for (const auto direction : directions) Check(!rig.StepOn(seen, direction), "a step pressed on the answer before the first press is taken");
    answer = rig.session->ResultAdjust();
    Check(HasRow(answer, LiveHandBusyText(4)) && answer.allowed == WpdAgentV3ResultAdjustAllowed{true, false, false} && answer.adjust_serial > seen,
        "the first step is checked, four wait behind it, and only a step can be pressed");
    Check(rig.Adjust(Action::Reset) == Code::CaptureRunning && rig.Adjust(Action::Remake) == Code::CaptureRunning,
        "reset and remake wait for the check and the steps");
    rig.HoldCheck(false);
    answer = rig.Settle();
    std::vector<m2::HandCounts> expected;
    m2::HandCounts sum;
    for (const auto direction : directions) {
        sum = m2::AddHandCounts(sum, direction == Direction::Right ? right : left);
        expected.push_back(sum);
    }
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.checked == expected, "each step is checked once, in the order pressed, on the amount entered before it");
    }
    Check(answer.entered == say::EnteredText(sum) && answer.rows == std::vector{say::HeadingText(), say::OnlyThisSheetText()} &&
        answer.allowed == WpdAgentV3ResultAdjustAllowed{true, true, true}, "all five steps are entered");

    // The basis: a reset moves it; a step on an answer from before it is refused, a step on any answer from it on is taken.
    const auto before_reset = answer.adjust_serial;
    Check(!rig.Adjust(Action::Reset), "reset is taken");
    const auto after_reset = rig.Settle().adjust_serial;
    Check(rig.StepOn(before_reset) == Code::SeenSerialChanged, "a step on an answer from before the reset is refused");
    Check(!rig.StepOn(after_reset), "a step on the answer after the reset is taken");
    (void)rig.Settle();
    Check(!rig.StepOn(after_reset), "a step on an older answer from after the reset is taken");
    answer = rig.Settle();
    const auto two = m2::AddHandCounts(right, right);
    Check(answer.entered == say::EnteredText(two), "both steps are entered");
    Check(rig.StepOn(answer.adjust_serial + 1U) == Code::SeenSerialChanged, "a step on an answer not given yet is refused");

    // A remake makes the Δ the screen showed: only on the newest answer.
    Check(rig.StepOn(answer.adjust_serial - 1U, Direction::Right, WpdAgentV2StepSize::Fine, Action::Remake) == Code::SeenSerialChanged &&
        rig.StepOn(answer.adjust_serial + 1U, Direction::Right, WpdAgentV2StepSize::Fine, Action::Remake) == Code::SeenSerialChanged,
        "a remake on another answer than the newest is refused");
    Check(!rig.StepOn(answer.adjust_serial, Direction::Right, WpdAgentV2StepSize::Fine, Action::Remake), "a remake on the newest answer is taken");
    answer = rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        Check(answer.revision == 2U && rig.positions.size() == 1U && rig.positions.back().manual_entered == two,
            "version 2 is made with the amount the screen showed");
    }

    // Ten steps wait at most.
    const auto now = answer.adjust_serial;
    rig.HoldCheck(true);
    Check(!rig.StepOn(now), "the first step is checked");
    for (int i = 0; i < 10; ++i) Check(!rig.StepOn(now), "a step waits behind the check");
    answer = rig.session->ResultAdjust();
    Check(!answer.allowed.step && HasRow(answer, LiveHandBusyText(10)), "with ten steps waiting no step is offered");
    Check(rig.StepOn(now) == Code::CaptureRunning, "the eleventh step while ten wait is refused with captureRunning");
    rig.HoldCheck(false);
    answer = rig.Settle();
    m2::HandCounts eleven = two;
    for (int i = 0; i < 11; ++i) eleven = m2::AddHandCounts(eleven, right);
    Check(answer.entered == say::EnteredText(eleven), "the eleven steps that were taken are entered, the refused one is not");
}

// The three sizes of a step on the result screen: each enters its own amount (12 px, 4 px and 1 px to the right), and a turn of the smallest size is the
// fine one's. Four smallest steps are one fine step, the way back is nothing entered, and a remake is made with the pixels that were entered and
// writes them in its intent record.
void ResultStepSizesEnterTheirOwnAmounts() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Direction = WpdAgentV2Direction;
    using Size = WpdAgentV2StepSize;
    namespace say = result_adjust_text;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    const auto step = [&](Direction direction, Size size) {
        Check(!rig.Adjust(Action::Step, direction, size), "a step is taken");
        return rig.Settle().entered;
    };
    const auto reset = [&] {
        Check(!rig.Adjust(Action::Reset), "reset is taken");
        Check(rig.Settle().entered == say::EnteredText({}), "nothing is entered after the reset");
    };
    const std::array sizes{std::pair{Size::Coarse, LiveHandStepSize::coarse}, std::pair{Size::Fine, LiveHandStepSize::fine},
        std::pair{Size::Pixel, LiveHandStepSize::pixel}};
    for (const auto& [size, counted] : sizes) {
        Check(step(Direction::Right, size) == say::EnteredText(LiveHandCountsOf(LiveHandButton::right, counted)), "a step to the right enters its size");
        reset();
        Check(step(Direction::RotateCw, size) == say::EnteredText(LiveHandCountsOf(LiveHandButton::turn_clockwise, counted)), "a turn enters its size");
        reset();
    }
    Check(step(Direction::Right, Size::Pixel) == "手直し: 左右 右へ 1 px・上下 0 px・回り 0°", "the smallest step is 1 px");
    for (int i = 0; i < 2; ++i) (void)step(Direction::Right, Size::Pixel);
    const auto four = step(Direction::Right, Size::Pixel);
    Check(four == say::EnteredText(LiveHandCountsOf(LiveHandButton::right, LiveHandStepSize::fine)), "four smallest steps are one fine step");
    for (int i = 0; i < 3; ++i) (void)step(Direction::Left, Size::Pixel);
    Check(step(Direction::Left, Size::Pixel) == say::EnteredText({}), "the way back is nothing entered");

    // 4 px and 1 px to the right: the remake is given 5 px, and its intent record says it in counts of 1 px.
    (void)step(Direction::Right, Size::Fine);
    (void)step(Direction::Right, Size::Pixel);
    Check(!rig.Adjust(Action::Remake), "the remake starts");
    Check(rig.Settle().revision == 2U, "version 2 is shown");
    const auto five = m2::AddHandCounts(LiveHandCountsOf(LiveHandButton::right, LiveHandStepSize::fine),
        LiveHandCountsOf(LiveHandButton::right, LiveHandStepSize::pixel));
    Check(five == m2::HandCounts{-5, 0, 0}, "5 px to the right are five counts");
    const auto intent = synthetic::ReadText(rig.RunPath() / "state" / "revision-0002.json");
    Check(intent.starts_with("{\"schema\":\"a0.wpd-result-revision.v2\",") &&
        intent.find("\"delta\":{\"seamDx\":-5,\"seamDy\":0,\"rotation\":0}") != std::string::npos, "the intent record has the amount in pixels");
    const std::lock_guard lock(rig.mutex);
    Check(rig.positions.size() == 1U && rig.positions.back().manual_entered == five, "version 2 is made with 5 px");
}

// T-P6 2: a step that the check refuses, or whose sum leaves the range of the counts, drops every step that waits behind it, says how many,
// and moves nothing to the end of the range.
void ResultStepRefusedDropsTheStepsBehindIt() {
    using Action = WpdAgentV3ResultAdjustAction;
    namespace say = result_adjust_text;
    AdjustRig rig;
    (void)rig.Capture();
    auto answer = rig.Settle();
    const auto fine = LiveHandCountsOf(LiveHandButton::right, true);
    const auto two = m2::AddHandCounts(fine, fine);
    const auto three = m2::AddHandCounts(two, fine);
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = two.seam_dx < 0 ? -two.seam_dx : two.seam_dx;
    }
    // The sentence a refusal gets for the steps dropped behind it, taken from the shared sentences (the one place that words it).
    const LiveHandResult any;
    const auto dropped_two = say::StepsDroppedText(any, 2).substr(say::StepRefusedText(any).size());
    Check(!dropped_two.empty() && say::StepsDroppedText(any, 0) == say::StepRefusedText(any), "the sentence of dropped steps is added to the refusal");

    // The check refuses the third of five: the fourth and the fifth are never checked.
    const auto seen = answer.adjust_serial;
    rig.HoldCheck(true);
    for (int i = 0; i < 5; ++i) Check(!rig.StepOn(seen), "a step is taken");
    rig.HoldCheck(false);
    answer = rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.checked == std::vector<m2::HandCounts>{fine, two, three}, "the steps behind the refused one are not checked");
    }
    Check(answer.entered == say::EnteredText(two) && std::ranges::any_of(answer.rows, [&](const std::string& row) {
        return row.starts_with("範囲の端です") && row.ends_with(dropped_two);
    }), "the amount stays at the last step taken, and the refusal says two steps behind it were not entered");
    Check(!rig.Adjust(Action::Step), "a step after the refusal is taken");
    answer = rig.Settle();
    Check(answer.entered == say::EnteredText(two) && std::ranges::any_of(answer.rows, [&](const std::string& row) {
        return row.starts_with("範囲の端です") && !row.ends_with(dropped_two);
    }), "the next refusal with nothing behind it says no dropped step; nothing is moved to the end of the range");

    // A capture given a position set by hand at the end of the range: back one step (checked), then forward to the end (no check, the amount is
    // 0) and past it: the step past the end is refused before any check and the two behind it are dropped.
    m2::HandCounts edge;
    edge.seam_dx = fine.seam_dx > 0 ? std::numeric_limits<std::int32_t>::max() : std::numeric_limits<std::int32_t>::min();
    rig.next_root = WpdAgentResultRoot{WpdAgentResultRootKind::hand, rig.base, edge, m2::ConfirmedPositionSource::fixed_condition};
    m2::ConfirmedPosition given;
    given.mapping = rig.base;
    given.source = m2::ConfirmedPositionSource::manual;
    given.base_source = m2::ConfirmedPositionSource::fixed_condition;
    given.manual_entered = edge;
    given.serial = 4;
    given.condition_sha256 = rig.condition.sha256;
    rig.next_given = given;
    (void)rig.Capture();
    answer = rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = std::numeric_limits<std::int32_t>::max();
        rig.checked.clear();
    }
    rig.HoldCheck(true);
    const auto edge_seen = answer.adjust_serial;
    Check(!rig.StepOn(edge_seen, WpdAgentV2Direction::Left), "a step back from the end is taken to the check");
    for (int i = 0; i < 4; ++i) Check(!rig.StepOn(edge_seen, WpdAgentV2Direction::Right), "a step waits");
    rig.HoldCheck(false);
    answer = rig.Settle();
    LiveHandResult range;
    range.outcome = LiveHandOutcome::refused_range;
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.checked.size() == 1U, "only the step back was checked");
    }
    Check(answer.entered == say::EnteredText({}) && HasRow(answer, say::StepsDroppedText(range, 2)),
        "the step past the end is refused before the check, the two behind it are dropped, and the amount is the last one taken");
}

// Q11 (#456, owner's answer of 2026-12-15): the number in the sentence of a refused step is the number of presses that were not entered.
// The Agent decides it from what it holds: the steps that waited behind the refused one, and every step that arrives later against an
// answer older than the one that carries the refusal (the person pressed it before the refusal could be seen, and the screen sends it
// once, in its own order, later). Each press is counted once; a press on the answer that carries the refusal, or on a later one, is a new
// press. The sentence has the same words as before and no field is added: an Agent without this rule enters those late steps as it did.
void ResultStepsPressedBeforeTheRefusalWasSeenAreCounted() {
    using Action = WpdAgentV3ResultAdjustAction;
    namespace say = result_adjust_text;
    AdjustRig rig;
    (void)rig.Capture();
    auto answer = rig.Settle();
    const auto fine = LiveHandCountsOf(LiveHandButton::right, true);
    const auto two = m2::AddHandCounts(fine, fine);
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = two.seam_dx < 0 ? -two.seam_dx : two.seam_dx;
    }
    const LiveHandResult any;
    const auto dropped = [&any](std::uint32_t count) { return say::StepsDroppedText(any, count).substr(say::StepRefusedText(any).size()); };
    // Whether the answer's rows hold the sentence of the refusal that says `count` presses were not entered (none when `count` is 0).
    const auto sentence_of = [&](const WpdAgentV3ResultAdjust& read, std::uint32_t count) {
        return std::ranges::any_of(read.rows, [&](const std::string& row) {
            return row.starts_with("範囲の端です") &&
                (count == 0U ? row.find("続けて押した残りの") == std::string::npos : row.ends_with(dropped(count)));
        });
    };

    // Five steps on the answer before the first: the first and the second are entered, the third is refused, the two behind it are dropped.
    const auto seen = answer.adjust_serial;
    rig.HoldCheck(true);
    for (int i = 0; i < 5; ++i) Check(!rig.StepOn(seen), "a step is taken");
    rig.HoldCheck(false);
    answer = rig.Settle();
    Check(answer.entered == say::EnteredText(two) && sentence_of(answer, 2), "the refusal says the two steps that waited behind it were not entered");
    const auto refused_at = answer.adjust_serial;
    std::size_t checked = 0;
    {
        const std::lock_guard lock(rig.mutex);
        checked = rig.checked.size();
    }

    // Three more steps pressed on the answer from before the refusal arrive: they are taken, not entered, not checked, and counted once each.
    for (int i = 0; i < 3; ++i) {
        const auto before = rig.session->ResultAdjust().adjust_serial;
        Check(!rig.StepOn(seen), "a step pressed before the refusal could be seen is taken");
        const auto read = rig.session->ResultAdjust();
        Check(read.adjust_serial > before && read.entered == say::EnteredText(two) && sentence_of(read, 2U + static_cast<std::uint32_t>(i) + 1U),
            "it is counted with the others in the sentence of the refusal and enters nothing");
    }
    answer = rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.checked.size() == checked, "the late steps are never checked");
    }
    Check(answer.entered == say::EnteredText(two) && sentence_of(answer, 5) && !sentence_of(answer, 2),
        "five presses after the refused one were not entered: the two that waited and the three that came later");

    // A press on the answer that carries the refusal is a new press: it is checked, and its own refusal has no step behind it.
    Check(!rig.StepOn(refused_at), "a step on the answer that carries the refusal is a new press");
    answer = rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.checked.size() == checked + 1U, "the new press is checked");
    }
    Check(answer.entered == say::EnteredText(two) && sentence_of(answer, 0), "its refusal says no step behind it was dropped");

    // A reset ends it: the sentence is gone, and a step on the answer after the reset enters.
    Check(!rig.Adjust(Action::Reset), "reset is taken");
    answer = rig.Settle();
    Check(!std::ranges::any_of(answer.rows, [](const std::string& row) { return row.starts_with("範囲の端です"); }),
        "no sentence of a refusal is left after a reset");
    Check(!rig.StepOn(answer.adjust_serial) && rig.Settle().entered == say::EnteredText(fine), "a step after the reset is entered");
}

// T-P6 5: the preview is drawn for the newest Δ: one job at a time, a Δ entered while a drawing runs makes that drawing old (dropped when it
// ends) and the newest is drawn once more; a crop is given only for the number it was drawn for and never one of another Δ. Reading answers
// reads nothing, and a preview that is shown does not move adjustSerial.
void ResultPreviewDrawsTheNewestDelta() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Status = WpdAgentV3ResultPreviewStatus;
    using Slot = WpdAgentV3SeamCropSlot;
    namespace show = result_preview_text;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    for (std::uint32_t i = 0; i < 5U; ++i) {
        rig.session->Tick();
        (void)rig.session->State();
        (void)rig.session->ResultAdjust();
        (void)rig.Preview(Slot::Top, i);
    }
    auto preview = rig.Preview();
    Check(preview.status == Status::None && preview.rows == std::vector{show::SavedText(1)} && !preview.crop && rig.loads.load() == 0U,
        "before a press the saved version's crops are shown and nothing is read");

    const auto fine = LiveHandCountsOf(LiveHandButton::right, true);
    m2::HandCounts entered = fine;
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a step is taken");
    const auto adjusted = rig.Settle();
    preview = rig.SettlePreview([&] { return ShadeOfDelta(entered); });
    Check(preview.status == Status::Shown && preview.rows == std::vector{show::ShownText(1)} && rig.loads.load() == 1U && rig.draws.load() == 1U,
        "the first step reads the photos once and draws the crops");
    Check(rig.session->ResultAdjust().adjust_serial == adjusted.adjust_serial, "a preview that is shown does not move adjustSerial");
    const auto first = preview.preview_serial;
    const auto seam = rig.session->SeamView();
    for (const auto slot : {Slot::Top, Slot::Middle, Slot::Bottom}) {
        const auto crop = rig.Preview(slot, first).crop;
        const auto place = std::ranges::find(seam.seam.crops, slot, &WpdAgentV3SeamViewCrop::slot);
        Check(crop && place != seam.seam.crops.end() && crop->place.slot == slot && crop->place.top == place->top &&
            crop->place.left == place->left && crop->place.width == place->width && crop->place.height == place->height &&
            ShadeOf(crop) == ShadeOfDelta(entered), "each crop is the seam view's crop of the shown version, drawn for the Δ entered");
    }
    Check(!rig.Preview(Slot::Top, first - 1U).crop && !rig.Preview(Slot::Top, first + 1U).crop && !rig.Preview(std::nullopt, first).crop,
        "no crop for another number, or when no slot is asked for");

    // A step while the drawing of the one before runs.
    rig.HoldPreview(true);
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a second step is taken");
    entered = m2::AddHandCounts(entered, fine);
    rig.TickUntil([&rig] { return rig.drawing; }, "the drawing of the second step did not start");
    preview = rig.Preview();
    Check(preview.status == Status::Drawing && preview.rows == std::vector{show::DrawingText(true)} && preview.preview_serial == first + 1U,
        "the second step's preview is drawn while the first one stays on the screen");
    Check(!rig.Preview(Slot::Top, first).crop && !rig.Preview(Slot::Top, first + 1U).crop, "no crop is given while the newest is drawn");
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a third step is taken while the second one is drawn");
    entered = m2::AddHandCounts(entered, fine);
    (void)rig.Settle();
    preview = rig.Preview();
    Check(preview.status == Status::Drawing && preview.preview_serial == first + 2U && !rig.Preview(Slot::Top, first + 2U).crop,
        "the third step asks for its own preview while the second one's drawing still runs");
    rig.HoldPreview(false);
    preview = rig.SettlePreview([&] { return ShadeOfDelta(entered); });
    Check(preview.status == Status::Shown && preview.preview_serial == first + 2U &&
        ShadeOf(rig.Preview(Slot::Bottom, first + 2U).crop) == ShadeOfDelta(entered), "the newest Δ is shown");
    Check(!rig.Preview(Slot::Top, first + 1U).crop, "the number of the dropped drawing never gives a crop");
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.drawn.size() == 3U && rig.drawn.back().manual_entered == entered,
            "the second step's drawing was dropped and the newest Δ was drawn once more");
    }
    Check(rig.loads.load() == 1U, "the photos are read once for every drawing");

    // Back to the shown version's amount: nothing to preview, the saved crops.
    Check(!rig.Adjust(Action::Reset), "reset is taken");
    preview = rig.SettlePreview();
    Check(preview.status == Status::None && preview.rows == std::vector{show::SavedText(1)} &&
        !rig.Preview(Slot::Top, preview.preview_serial).crop, "with the shown version's amount the saved crops are shown");
}

// T-P6 6: the decoded photos are let go when a capture starts (without waiting for a drawing that runs), when a remake starts, when the
// condition in force is not the capture's (the hand adjustment is then not offered), and when the session stops.
void ResultPreviewLetsThePhotosGo() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Status = WpdAgentV3ResultPreviewStatus;
    namespace show = result_preview_text;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.SettlePreview();
    Check(rig.SourceHeld(), "the photos are held while the preview is shown");
    (void)rig.Capture();
    Check(!rig.SourceHeld() && rig.Preview().status == Status::None, "a capture lets the photos go");

    // A capture while a drawing runs does not wait for it; the drawing is dropped when it ends and the photos go with it.
    rig.HoldPreview(true);
    Check(!rig.Adjust(Action::Step), "a step on the new result is taken");
    rig.TickUntil([&rig] { return rig.drawing; }, "the drawing did not start");
    const auto before = rig.captures.load();
    const auto run = rig.Capture();
    Check(rig.captures.load() == before + 1U && rig.Preview().run_id == run, "the capture ends while the drawing still waits");
    rig.HoldPreview(false);
    rig.TickUntil([&rig] { return rig.source.expired(); }, "the photos of the dropped drawing were not let go");
    Check(rig.Preview().status == Status::None && rig.loads.load() == 2U, "nothing of the dropped drawing is shown on the new result");

    // A remake reads the photos itself: the preview's go when it starts.
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.SettlePreview();
    Check(rig.SourceHeld(), "the photos are held again after a press");
    Check(!rig.Adjust(Action::Remake) && !rig.SourceHeld(), "a remake that starts lets the photos go");
    auto answer = rig.Settle();
    auto preview = rig.SettlePreview();
    Check(answer.revision == 2U && preview.status == Status::None && preview.rows == std::vector{show::SavedText(2)},
        "the version made is shown with its own crops");

    // The condition in force changed: found before the next drawing; the photos go and nothing more is offered.
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.SettlePreview();
    Check(rig.SourceHeld(), "the photos are held");
    const auto loads = rig.loads.load();
    auto other = rig.condition;
    other.sha256 = std::string(64, 'f');
    // The condition that is drawn is the loaded one; `sha256` is the file on disk.
    if (other.source.loaded_v3) other.source.loaded_v3->file_sha256 = std::string(64, 'f');
    rig.in_force = other;
    Check(!rig.Adjust(Action::Step), "a step is taken while another condition is drawn");
    (void)rig.Settle();
    rig.TickUntil([&rig] { return rig.source.expired(); }, "the photos were not let go when the condition changed");
    preview = rig.Preview();
    Check(preview.status == Status::None && preview.rows == std::vector{result_adjust_text::ConditionChangedText()} &&
        !rig.session->ResultAdjust().available && rig.loads.load() == loads && rig.Logged("reason=condition_changed"),
        "the preview says the calibration changed, offers nothing and reads nothing");
    rig.in_force = rig.condition;

    // The session stops: the photos go.
    AdjustRig stopping;
    (void)stopping.Capture();
    (void)stopping.Settle();
    Check(!stopping.Adjust(Action::Step), "a step is taken");
    (void)stopping.SettlePreview();
    Check(stopping.SourceHeld(), "the photos are held");
    stopping.session->RequestStop();
    Check(!stopping.SourceHeld(), "RequestStop lets the photos go");
    stopping.session->StopAndClose();
}

// T-P6 7: StopAndClose returns only after the drawing of the preview that runs has ended (after the cameras are closed).
void StopAndCloseWaitsForThePreview() {
    using Action = WpdAgentV3ResultAdjustAction;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    rig.HoldPreview(true);
    Check(!rig.Adjust(Action::Step), "a step is taken");
    rig.TickUntil([&rig] { return rig.drawing; }, "the drawing did not start");
    const auto draws = rig.draws.load();
    std::thread release([&rig] {
        std::this_thread::sleep_for(std::chrono::milliseconds{200});
        rig.HoldPreview(false);
    });
    rig.session->RequestStop();
    rig.session->StopAndClose();
    const bool ended = rig.draws.load() == draws + 1U;
    release.join();
    Check(ended, "StopAndClose returns only after the drawing of the preview ended");
    rig.session.reset();
    Check(!rig.SourceHeld(), "nothing holds the photos once the session is gone");
}

// What a failed preview says: the reason of the load or the drawing in the three words of the screen (never the exception's own), a drawing
// out of memory included; the Agent goes on, and the next press tries again.
void ResultPreviewSaysWhyItFailed() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Status = WpdAgentV3ResultPreviewStatus;
    namespace show = result_preview_text;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
        rig.load_failure = m2::RemakePreviewFailure::photos_changed;
    }
    Check(!rig.Adjust(Action::Step), "a step is taken");
    auto preview = rig.SettlePreview();
    Check(preview.status == Status::Failed && preview.rows == std::vector{show::FailedText(show::Failure::photos_changed)} &&
        !rig.SourceHeld() && rig.Logged("reason=photos_changed"), "photos that are not the capture's say so");
    Check(!rig.Adjust(Action::Step), "the next step is taken");
    preview = rig.SettlePreview();
    Check(preview.status == Status::Shown && rig.loads.load() == 2U, "the next press reads the photos again");
    {
        const std::lock_guard lock(rig.mutex);
        rig.draw_out_of_memory = true;
    }
    Check(!rig.Adjust(Action::Step), "a step is taken");
    preview = rig.SettlePreview();
    Check(preview.status == Status::Failed && preview.rows == std::vector{show::FailedText(show::Failure::memory)} && !preview.crop,
        "a drawing out of memory says so");
    Check(rig.ShownResult().has_value() && !rig.Adjust(Action::Step), "the session goes on");
    preview = rig.SettlePreview();
    Check(preview.status == Status::Shown, "the next press draws again");
}

// T-P4 (the session's part): the preview's load and drawings make or change no file or folder (the runs and the condition compared before and
// after), use no camera (Live is neither stopped nor started, nothing is captured) and log one line of numbers for each drawing.
void ResultPreviewWritesNothingAndUsesNoCamera() {
    using Action = WpdAgentV3ResultAdjustAction;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    const auto runs = rig.RunPath().parent_path();
    const auto records_before = TreeOf(runs);
    const auto settings_before = TreeOf(rig.settings_folder);
    const auto starts = rig.counts.starts;
    const auto stops = rig.counts.stops;
    const auto captures = rig.captures.load();
    std::size_t lines = 0;
    {
        const std::lock_guard lock(rig.mutex);
        lines = rig.log.size();
    }
    for (int i = 0; i < 3; ++i) {
        Check(!rig.Adjust(Action::Step), "a step is taken");
        (void)rig.SettlePreview();
    }
    Check(rig.loads.load() == 1U && rig.draws.load() == 3U, "the photos were read once and three previews drawn");
    Check(TreeOf(runs) == records_before && TreeOf(rig.settings_folder) == settings_before, "no file or folder is made or changed");
    Check(rig.counts.starts == starts && rig.counts.stops == stops && rig.captures.load() == captures, "no camera is used");
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.log.size() == lines + 3U, "one log line for each drawing");
        for (std::size_t i = lines; i < rig.log.size(); ++i) {
            const auto& line = rig.log[i];
            Check(line.starts_with("result_preview_ms load_ms=") && line.find(" encode_ms=") != std::string::npos &&
                line.find(" threads=") != std::string::npos && line.find(" held_mb=3") != std::string::npos &&
                line.find("run-") == std::string::npos && line.find('/') == std::string::npos && line.find('\\') == std::string::npos,
                "the log line of a drawing has numbers only");
        }
    }
}

// resultPreview is an optional part: answered when the session was given the encoder of the crops (and has resultAdjust), an unknown
// operation otherwise.
void ResultPreviewIsAnOptionalPart() {
    for (const bool with_preview : {true, false}) {
        AdjustRig rig(true, with_preview);
        WpdCameraAgentV3Dispatcher<WpdCameraAgentV3Session<AdjustStage>> dispatcher(*rig.session, 1, [] { return true; });
        WpdAgentV3Request request;
        request.request_id = "test-result-preview";
        request.operation = WpdAgentV3Operation::ResultPreview;
        const auto response = dispatcher.Handle(BuildWpdAgentV3Request(request));
        if (with_preview) {
            Check(rig.session->SupportsResultPreview() && response.find("\"ResultPreview\"") != std::string::npos &&
                response.find("\"status\":\"none\"") != std::string::npos, "resultPreview is answered with the encoder");
        } else {
            Check(!rig.session->SupportsResultPreview() && rig.session->SupportsResultAdjust() &&
                response.find("UnsupportedOperation") != std::string::npos && response.find("\"previewSerial\"") == std::string::npos,
                "resultPreview is an unknown operation without it");
        }
    }
}

// ---------------------------------------------------------------------------
// The result screen keeps Live View stopped (#449)
// ---------------------------------------------------------------------------

std::size_t LiveHeldRows(const std::optional<WpdAgentV3Result>& result) {
    if (!result) return 0U;
    return static_cast<std::size_t>(std::ranges::count_if(result->rows, [](const WpdAgentV3Row& row) {
        return row.kind == capture_stage_text::kLiveHeldRowKind;
    }));
}

bool AllCamerasStopped(const WpdAgentV3StatePayload& state) {
    return !state.cameras.empty() && std::ranges::all_of(state.cameras, [](const WpdAgentCameraStatus& camera) {
        return camera.state == WpdAgentCameraState::Stopped;
    });
}

// A pair capture that ends with a result that offers a retake leaves Live View stopped, and sends nothing to the cameras. The one start is
// sent when the result of that run is put away; another run, and a second press, send nothing. The hand adjustment and the preview of the
// result run while the start is kept, and the log names the way the start was used without any run id.
void ResultHoldKeepsLiveStoppedUntilTheResultIsPutAway() {
    AdjustRig rig(true, true, true);
    Check(rig.session->SupportsResultDismiss(), "a session with the boundary and a capture offers the press");
    const auto run = rig.CaptureShown();
    Check(rig.counts.starts == 0U && rig.counts.restart_logs == 0U && rig.counts.stops == 1U,
        "no start is sent and the host is not told when the result is shown");
    {
        const auto state = rig.StatePayload();
        Check(AllCamerasStopped(state), "the cameras are stopped while the result is shown");
        const auto& result = state.capture.result;
        Check(result && LiveHeldRows(result) == 1U && result->rows.back().kind == capture_stage_text::kLiveHeldRowKind &&
            result->rows.back().text == capture_stage_text::kLiveHeldRowText, "the last row of the result says that the camera is stopped");
        Check(result->rows.back().text == "確認の間はカメラを止めています。［撮り直す］で映像に戻ります。", "the sentence of the row is as the owner agreed");
        Check(std::ranges::any_of(state.presses, [](const WpdAgentV3PressStatus& press) {
            return press.press == WpdAgentV3Press::StartLive && press.allowed; }), "a person can still start Live View");
    }
    // The hand adjustment and the preview of the result work without the cameras, and the start stays kept.
    Check(!rig.Adjust(WpdAgentV3ResultAdjustAction::Step), "a step is taken while the start is kept");
    (void)rig.Settle();
    (void)rig.SettlePreview();
    Check(!rig.Adjust(WpdAgentV3ResultAdjustAction::Remake), "a remake is taken while the start is kept");
    const auto remade = rig.Settle();
    Check(remade.revision == 2U && rig.counts.starts == 0U && rig.counts.stops == 1U,
        "the remake ends without a message to the cameras");
    Check(LiveHeldRows(rig.ShownResult()) == 1U, "the remade result still says that the camera is stopped");

    // Another result: nothing is sent and the start is kept.
    Check(!rig.Dismiss("run-1-1") && rig.counts.starts == 0U && rig.counts.restart_logs == 0U, "the press of another run sends nothing");
    Check(LiveHeldRows(rig.ShownResult()) == 1U, "the press of another run keeps the start");
    // This result: one start, after the holds were read again and the host was told.
    Check(!rig.Dismiss(run), "the press of the shown result is taken");
    Check(rig.counts.starts == 1U && rig.counts.restart_logs == 1U && rig.counts.camera == WpdAgentCameraState::Live,
        "the press sends one start and tells the host once");
    Check(LiveHeldRows(rig.ShownResult()) == 0U, "the row goes when the start is sent");
    Check(!rig.Dismiss(run) && rig.counts.starts == 1U && rig.counts.restart_logs == 1U, "a second press sends nothing");

    // The log: the words of the way the start was kept and used, and no run id.
    const auto lines = rig.LiveRestartLog();
    Check(lines.size() == 4U && lines[0] == "capture_pair live_restart=held" && lines[1] == "capture_pair live_restart=none reason=other_result" &&
        lines[2] == "capture_pair live_restart=dismissed" && lines[3] == "capture_pair live_restart=none reason=nothing_kept",
        "the log names how the start was kept and used");
    Check(std::ranges::none_of(lines, [&](const std::string& line) { return line.find(run) != std::string::npos || line.find("run-") != std::string::npos; }),
        "the log has no run id");
}

// The part is off or the result cannot be left: Live View starts when the capture ends, as it did before.
void ResultHoldIsOffWithoutItsBoundaryOrItsRetake() {
    {
        AdjustRig rig(true, true, false);
        Check(!rig.session->SupportsResultDismiss(), "a session without the boundary does not offer the press");
        const auto run = rig.Capture();
        Check(rig.counts.starts == 1U && rig.counts.restart_logs == 1U && LiveHeldRows(rig.ShownResult()) == 0U && rig.LiveRestartLog().empty(),
            "without the boundary Live View starts when the capture ends, as before");
        bool refused = false;
        try { (void)rig.Dismiss(run); } catch (const std::runtime_error&) { refused = true; }
        Check(refused, "the press is not taken by a session that does not offer it");
    }
    {
        AdjustRig rig(true, true, true);
        rig.offer_retake = false;
        const auto run = rig.Capture();
        // The state of such a result is not read here: the rules of the client refuse a result without the retake choice, so no screen
        // shows it. What is fixed is that the camera is not left stopped behind it.
        Check(rig.counts.starts == 1U && rig.LiveRestartLog().empty(), "a result without a retake never leaves Live View stopped");
        Check(!rig.Dismiss(run) && rig.counts.starts == 1U, "the press of such a result sends nothing");
    }
    {
        AdjustRig rig(true, true, true);
        rig.may_restart = false;
        const auto run = rig.CaptureShown();
        Check(rig.counts.starts == 0U && LiveHeldRows(rig.ShownResult()) == 0U && rig.LiveRestartLog().empty(),
            "a capture that may not restart Live keeps no start");
        Check(!rig.Dismiss(run) && rig.counts.starts == 0U && rig.counts.restart_logs == 0U, "the press sends nothing when nothing was kept");
        const auto lines = rig.LiveRestartLog();
        Check(lines.size() == 1U && lines[0] == "capture_pair live_restart=none reason=nothing_kept", "the log says that nothing was kept");
    }
}

// The kept start goes when a person starts Live View, when the Agent stops, and when another capture begins; it is sent only if nothing in the
// way of a start has come up since (a hold). A start that cannot be sent is not kept for later.
void ResultHoldDropsTheKeptStart() {
    {
        // A person starts Live View: one start, and the press that follows sends nothing.
        AdjustRig rig(true, true, true);
        const auto run = rig.CaptureShown();
        Check(!rig.PressOnly(WpdAgentV3Press::StartLive) && rig.counts.starts == 1U, "a person starts Live View");
        Check(LiveHeldRows(rig.ShownResult()) == 0U, "the row goes when Live View starts");
        Check(!rig.Dismiss(run) && rig.counts.starts == 1U, "the press after a person's start sends nothing");
        const auto lines = rig.LiveRestartLog();
        Check(lines.size() == 3U && lines[1] == "capture_pair live_restart=dropped reason=live_started" &&
            lines[2] == "capture_pair live_restart=none reason=nothing_kept", "the log says why the start went");
        // The next capture keeps its own start; the press of the first run sends nothing, the press of the second sends one.
        const auto second = rig.CaptureShown();
        Check(second != run && rig.counts.starts == 1U && LiveHeldRows(rig.ShownResult()) == 1U, "the next capture keeps its own start");
        Check(!rig.Dismiss(run) && rig.counts.starts == 1U, "the press of the first run sends nothing");
        Check(!rig.Dismiss(second) && rig.counts.starts == 2U, "the press of the second run sends one start");
    }
    {
        // The Agent stops: nothing is sent.
        AdjustRig rig(true, true, true);
        const auto run = rig.CaptureShown();
        rig.session->RequestStop();
        Check(!rig.Dismiss(run) && rig.counts.starts == 0U, "a stopping Agent sends no start");
        const auto lines = rig.LiveRestartLog();
        Check(lines.size() >= 2U && lines[1] == "capture_pair live_restart=dropped reason=stopping", "the log says that the Agent stopped");
    }
    {
        // A hold of a camera that came up after the capture ended: no start is sent and none is kept.
        AdjustRig rig(true, true, true);
        const auto run = rig.CaptureShown();
        namespace hold = camera_hold_detail;
        const auto location = records::HoldsLocation::From(rig.root);
        records::CreateHoldExclusive(location, records::HoldFileKind::power_cycle, hold::Name("CAM-B"),
            hold::HoldBytes("CAM-B", CameraHoldKind::power_cycle, 31));
        Check(!rig.Dismiss(run) && rig.counts.starts == 0U && rig.counts.restart_logs == 0U, "a hold that came up stops the start");
        rig.session->Tick();
        Check(!rig.Dismiss(run) && rig.counts.starts == 0U, "the start is not kept for later");
        const auto lines = rig.LiveRestartLog();
        Check(lines.size() == 3U && lines[1] == "capture_pair live_restart=dropped reason=not_started" &&
            lines[2] == "capture_pair live_restart=none reason=nothing_kept", "the log says that the start was not sent and is gone");
    }
    {
        // The result goes without the press (the session clears it, as a calibration shot that is accepted does): the kept start goes with
        // it, nothing is sent then, and the press that comes later for that run sends nothing either.
        AdjustRig rig(true, true, true);
        const auto run = rig.CaptureShown();
        Check(LiveHeldRows(rig.ShownResult()) == 1U && rig.counts.starts == 0U, "the start is kept for the result that is shown");
        rig.session->ClearCaptureResult();
        Check(!rig.ShownResult() && rig.counts.starts == 0U && rig.counts.restart_logs == 0U, "a result that is cleared sends no start");
        Check(!rig.Dismiss(run) && rig.counts.starts == 0U && rig.counts.restart_logs == 0U, "the press for the cleared result sends nothing");
        const auto lines = rig.LiveRestartLog();
        Check(lines.size() == 3U && lines[0] == "capture_pair live_restart=held" &&
            lines[1] == "capture_pair live_restart=dropped reason=result_cleared" &&
            lines[2] == "capture_pair live_restart=none reason=nothing_kept", "the log says that the start went with the result");
    }
}

// Ticks until the session shows a result, and gives its run. For a capture that ends without the basis of a remake (AdjustRig::CaptureShown
// waits for that basis).
std::string RunOfTheResultShown(AdjustRig& rig) {
    for (const auto end = WpdAgentStillClock::now() + std::chrono::seconds{10}; WpdAgentStillClock::now() < end;) {
        rig.session->Tick();
        if (const auto shown = rig.ShownResult()) return shown->run_id;
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    throw std::runtime_error("the capture did not show a result");
}

// What a capture that did not end as a complete one leaves, with the part on: a result that offers the retake, no kept start, no row that
// says the camera is stopped for the confirmation, and nothing in the log about a start. The press for that result sends nothing. The one
// row that the state adds is the other one, which says that a retake does not bring the picture back (the cameras are stopped and StartLive
// can be pressed: ResultStoppedLiveRowOnAResultWithoutTheKeptStart).
void CheckNoStartIsKept(AdjustRig& rig, const std::string& run) {
    rig.session->Tick();
    const auto state = rig.StatePayload();
    const auto& shown = state.capture.result;
    Check(AllCamerasStopped(state), "the cameras are stopped after the capture");
    Check(shown && shown->run_id == run &&
        std::ranges::find(shown->choices, WpdAgentV3Choice::Retake) != shown->choices.end(), "the result of the capture offers the retake");
    auto expected = RowsOfReason(capture_stage_text::ResultReason::StoppedBeforeCapture);
    expected.emplace_back(std::string(capture_stage_text::kLiveStoppedRowKind), std::string(capture_stage_text::kLiveStoppedRowText));
    Check(RowsOfResult(*shown) == expected,
        "the rows are those of a capture that was stopped before its shutter, then the row of a result that keeps no start");
    Check(LiveHeldRows(shown) == 0U, "the result does not say that the camera is stopped for the confirmation");
    Check(rig.counts.starts == 0U && rig.counts.restart_logs == 0U && rig.counts.stops == 1U, "no start is sent when the capture ends");
    Check(rig.LiveRestartLog().empty(), "no start is kept: the log says nothing about one");
    Check(!rig.Dismiss(run) && rig.counts.starts == 0U && rig.counts.restart_logs == 0U, "the press for that result sends nothing");
    const auto lines = rig.LiveRestartLog();
    Check(lines.size() == 1U && lines[0] == "capture_pair live_restart=none reason=nothing_kept", "the log says that nothing was kept");
    Check(!rig.Dismiss(run) && rig.counts.starts == 0U, "and a second press sends nothing");
}

// A capture that failed or was stopped keeps no start, although its result offers the retake and the part is on: Live View may not start
// after such a capture (docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md, the table of #449), so the press that puts the result away starts
// nothing. The capture whose deadline passed is not made here: the session reads its deadline from the real clock (180 s).
void ResultHoldKeepsNoStartAfterACaptureThatFailedOrWasStopped() {
    {
        // The worker of the capture throws: the session ends the capture as one that was stopped before its shutter.
        AdjustRig rig(true, true, true);
        rig.capture_fails = true;
        WpdAgentV3Request capture;
        capture.press = WpdAgentV3Press::CapturePair;
        capture.seen_serial = 0;
        Check(!rig.session->Press(capture), "the pair capture is taken");
        const auto run = RunOfTheResultShown(rig);
        Check(rig.captures.load() == 0U && rig.Logged("capture_pair stage=worker outcome=failed"), "the worker of the capture failed");
        CheckNoStartIsKept(rig, run);
    }
    {
        // A person stops the capture before its shutter: the worker is never started.
        AdjustRig rig(true, true, true);
        WpdAgentV3Request capture;
        capture.press = WpdAgentV3Press::CapturePair;
        capture.seen_serial = 0;
        Check(!rig.session->Press(capture), "the pair capture is taken");
        Check(!rig.PressOnly(WpdAgentV3Press::StopLive), "the stop of a capture that has not reached its shutter is taken");
        const auto run = RunOfTheResultShown(rig);
        Check(rig.captures.load() == 0U && rig.Logged("capture_pair stage=worker outcome=skipped reason=stop_or_deadline"),
            "the worker of the capture was not started");
        CheckNoStartIsKept(rig, run);
    }
}

// #456: a capture that stopped at its checks before any shutter, with no hold and no stop, keeps the one start like a completed capture. The
// result offers the retake and says that the camera is stopped and that the retake brings the picture back; no row tells the operator to
// close the app. The press that puts the result away sends the one start, once.
void ResultHoldKeepsLiveStoppedForACaptureThatStoppedAtItsChecks() {
    AdjustRig rig(true, true, true);
    rig.stopped_at_checks = true;
    const auto run = rig.CaptureShown();
    Check(rig.counts.starts == 0U && rig.counts.restart_logs == 0U && rig.counts.stops == 1U,
        "no start is sent and the host is not told when the result of the stop is shown");
    {
        const auto state = rig.StatePayload();
        Check(AllCamerasStopped(state), "the cameras are stopped while the result of the stop is shown");
        const auto& result = state.capture.result;
        Check(result && result->camera_side == WpdAgentV3CameraSide::NotSent && result->kind == WpdAgentV3ResultKind::None &&
            result->choices == std::vector{WpdAgentV3Choice::Retake}, "the result of the stop offers the retake alone");
        Check(result && LiveHeldRows(result) == 1U && result->rows.back().kind == capture_stage_text::kLiveHeldRowKind &&
            result->rows.back().text == capture_stage_text::kLiveHeldRowText, "the last row says that the retake brings the picture back");
        Check(result && std::ranges::none_of(result->rows, [](const WpdAgentV3Row& row) {
            return row.text.find("アプリを閉じ") != std::string::npos || row.text.find("開き直") != std::string::npos ||
                row.text.find("起動し直") != std::string::npos;
        }), "no row tells the operator to close the app or to start it again");
        Check(result && std::ranges::none_of(result->rows, [](const WpdAgentV3Row& row) { return row.kind == capture_stage_text::kLiveStoppedRowKind; }),
            "the row that says the retake does not bring the picture back is not made");
    }
    Check(!rig.Dismiss(run), "the press of the shown result is taken");
    Check(rig.counts.starts == 1U && rig.counts.restart_logs == 1U && rig.counts.camera == WpdAgentCameraState::Live,
        "the press sends one start and tells the host once");
    Check(!rig.Dismiss(run) && rig.counts.starts == 1U, "a second press sends nothing");
    {
        // A stop that does not keep the start (a hold, a stop request or a session that was not closed) says that the retake does not bring the
        // picture back, as before.
        AdjustRig other(true, true, true);
        other.stopped_at_checks = true;
        other.may_restart = false;
        const auto other_run = other.CaptureShown();
        CheckNoStartIsKept(other, other_run);
    }
}

// When the rows of the result are at the limit, the row that says Live View is stopped is not added and no other row is dropped; the start
// is kept and the press still sends it once.
void ResultHoldAddsNoRowToAFullResult() {
    AdjustRig rig(true, true, true);
    rig.pad_rows = kWpdAgentV3MaxRows;
    const auto run = rig.CaptureShown();
    const auto shown = rig.ShownResult();
    Check(shown && shown->rows.size() == kWpdAgentV3MaxRows && LiveHeldRows(shown) == 0U, "a full result gets no liveHeld row");
    Check(RowsOfResult(*shown) == rig.made_rows, "no row of the capture was dropped for it");
    Check(rig.counts.starts == 0U, "the start is kept for the full result");
    Check(!rig.Dismiss(run) && rig.counts.starts == 1U && rig.counts.restart_logs == 1U, "the press still sends the start once");
    Check(!rig.Dismiss(run) && rig.counts.starts == 1U, "and only once");
}

// The rows that a remake of version `revision` gets: its own rows (`remade`), the mark of the calibration right after the row of the version,
// then the notices of the capture at the end, in their order.
RowList RemadeWithCaptureRows(RowList remade, const RowList& capture_rows) {
    for (const auto& row : capture_rows) {
        if (row.first != "calibrationMark") continue;
        const auto version = std::ranges::find_if(remade, [](const auto& other) { return other.first == "revision"; });
        Check(version != remade.end(), "a remade version has the row of its number");
        remade.insert(std::next(version), row);
    }
    for (const auto& row : capture_rows) {
        if (row.first != "calibrationMark") remade.push_back(row);
    }
    return remade;
}

// M-7: the rows that a capture adds after its composite (the mark of the calibration, the notice of the hold, the notice of the hand and the
// warning of the settings) are not in the result of a remake, which is made from the copy taken before them. The version remade carries them
// from the version shown: the mark right after the row of the version, the others at the end, in their order, and never twice, however many
// times it is remade.
void ResultRemakeKeepsTheCaptureRows() {
    using Action = WpdAgentV3ResultAdjustAction;
    AdjustRig rig;
    rig.extra_rows = {{"calibrationMark", "テスト用の校正の印"}, {"holdNotice", "テスト用の止めの知らせ"},
        {"handNotice", "テスト用の手の知らせ"}, {"settingsWarning", "テスト用の設定の警告"}};
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    const auto first = rig.ShownResult();
    Check(first && RowsOfResult(*first) == rig.made_rows && HasAllRows(RowsOfResult(*first), rig.extra_rows),
        "version 1 has the rows that its capture added");
    for (std::uint32_t revision = 2; revision <= 3; ++revision) {
        Check(!rig.Adjust(Action::Step), "a step is taken");
        (void)rig.Settle();
        Check(!rig.Adjust(Action::Remake), "a remake starts");
        const auto answer = rig.Settle();
        const auto shown = rig.ShownResult();
        Check(answer.revision == revision && shown && shown->revision == revision, "the version made is the one shown");
        const auto expected = RemadeWithCaptureRows(rig.RemadeRows(revision), rig.extra_rows);
        Check(expected.size() < kWpdAgentV3MaxRows, "the rows of the test fit the limit");
        const auto rows = RowsOfResult(*shown);
        Check(rows == expected, "the version remade has its own rows, the mark after the row of the version and the notices at the end");
        for (const auto& row : rig.extra_rows)
            Check(std::ranges::count(rows, row) == 1, "a row that the capture added is on the version once");
    }
}

// M-7 with the rows at the limit: the mark of the calibration still comes, and takes the place of the last row that the limit may drop; the
// row of the result, the unconfirmed row and the row of the version stay; the notice of the hold still comes too (#304: it is never the notice
// that is left out, so it takes the place of the next last row that may be dropped) and the notices of the hand and of the settings, which do
// not fit, are left out. A version remade has at most 14 rows by itself (agent_stage4_session_tests.cpp, TestCarryKeepsTheHoldNotice), so a
// full list here is the rig's padding, not a version that a remake makes.
void ResultRemakeKeepsTheCaptureRowsWhenFull() {
    using Action = WpdAgentV3ResultAdjustAction;
    AdjustRig rig;
    rig.extra_rows = {{"calibrationMark", "テスト用の校正の印"}, {"holdNotice", "テスト用の止めの知らせ"},
        {"handNotice", "テスト用の手の知らせ"}, {"settingsWarning", "テスト用の設定の警告"}};
    rig.pad_remake_rows = kWpdAgentV3MaxRows;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.Settle();
    Check(!rig.Adjust(Action::Remake), "a remake starts");
    (void)rig.Settle();
    const auto shown = rig.ShownResult();
    Check(shown && shown->revision == 2U, "version 2 is shown");
    auto expected = rig.RemadeRows(2);
    Check(expected.size() == kWpdAgentV3MaxRows && expected.back().first == "warningNote", "the remake made a full list that ends in a row that may be dropped");
    expected.pop_back();
    const auto version = std::ranges::find_if(expected, [](const auto& row) { return row.first == "revision"; });
    Check(version != expected.end(), "the remade version has the row of its number");
    expected.insert(std::next(version), rig.extra_rows.front());
    // The notice of the hold takes the place of the next last row that may be dropped and stands last.
    Check(expected.size() == kWpdAgentV3MaxRows && expected.back().first == "warningNote", "the premise: the list is full and still ends in a row that may be dropped");
    expected.pop_back();
    expected.push_back(rig.extra_rows[1]);
    const auto rows = RowsOfResult(*shown);
    Check(rows == expected && rows.size() == kWpdAgentV3MaxRows,
        "the mark of the calibration and the notice of the hold took the places of the last rows that may be dropped");
    for (const char* kept : {"result", "unconfirmed", "revision", "calibrationMark", "holdNotice"})
        Check(std::ranges::any_of(rows, [kept](const auto& row) { return row.first == kept; }), "a row that is never dropped is still there");
    for (const char* left_out : {"handNotice", "settingsWarning"})
        Check(std::ranges::none_of(rows, [left_out](const auto& row) { return row.first == left_out; }), "a notice that does not fit is left out");
}

// L-9: "what is on the screen is the preview before this one" is said only while the screen holds the three crops of a preview. When no
// preview is asked for any more (the amount is the shown version's) or a preview failed, the screen lets its crops go, so the Agent forgets the
// amount of those crops too, and the sentence of the next drawing is the one of a first drawing.
void ResultPreviewDrawingSaysPreviousOnlyWhenShown() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Status = WpdAgentV3ResultPreviewStatus;
    namespace show = result_preview_text;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    Check(!rig.Adjust(Action::Step), "a step is taken");
    Check(rig.SettlePreview().status == Status::Shown, "the first step is shown");

    // A preview is shown and the amount moves: the crops of the one before are on the screen while the next is drawn.
    rig.HoldPreview(true);
    Check(!rig.Adjust(Action::Step), "a second step is taken");
    rig.TickUntil([&rig] { return rig.drawing; }, "the drawing of the second step did not start");
    auto preview = rig.Preview();
    Check(preview.status == Status::Drawing && preview.rows == std::vector{show::DrawingText(true)},
        "while the crops of a preview are on the screen the drawing says that they are of the one before");
    rig.HoldPreview(false);
    Check(rig.SettlePreview().status == Status::Shown, "the second step is shown");

    // The amount comes back to the shown version's: no preview is asked for, the crops go, and the next drawing is a first one.
    Check(!rig.Adjust(Action::Reset), "reset is taken");
    preview = rig.SettlePreview();
    Check(preview.status == Status::None && preview.rows == std::vector{show::SavedText(1)}, "with the shown version's amount nothing is previewed");
    rig.HoldPreview(true);
    Check(!rig.Adjust(Action::Step), "a step after reset is taken");
    rig.TickUntil([&rig] { return rig.drawing; }, "the drawing after reset did not start");
    preview = rig.Preview();
    Check(preview.status == Status::Drawing && preview.rows == std::vector{show::DrawingText(false)},
        "the next drawing does not name a preview that is no longer on the screen");
    rig.HoldPreview(false);
    Check(rig.SettlePreview().status == Status::Shown, "the step after reset is shown");

    // A preview that failed: the crops go too.
    {
        const std::lock_guard lock(rig.mutex);
        rig.draw_out_of_memory = true;
    }
    Check(!rig.Adjust(Action::Step), "a step is taken");
    Check(rig.SettlePreview().status == Status::Failed, "a drawing out of memory fails");
    rig.HoldPreview(true);
    Check(!rig.Adjust(Action::Step), "a step after the failure is taken");
    rig.TickUntil([&rig] { return rig.drawing; }, "the drawing after the failure did not start");
    preview = rig.Preview();
    Check(preview.status == Status::Drawing && preview.rows == std::vector{show::DrawingText(false)},
        "the drawing after a failure does not name a preview that is no longer on the screen");
    rig.HoldPreview(false);
    Check(rig.SettlePreview().status == Status::Shown, "the step after the failure is shown");
}

std::size_t LiveStoppedRows(const std::optional<WpdAgentV3Result>& result) {
    if (!result) return 0U;
    return static_cast<std::size_t>(std::ranges::count_if(result->rows, [](const WpdAgentV3Row& row) {
        return row.kind == capture_stage_text::kLiveStoppedRowKind;
    }));
}

// L-5: a result that keeps no start of Live View (the capture did not let it restart) says, while Live View is stopped and StartLive can be
// pressed, that a retake does not bring the picture back. The row is a copy in the state only, the last one, never with the row of the kept
// start, never dropping another row, and it goes when Live View runs or StartLive cannot be pressed. Nothing is sent to a camera for it.
void ResultStoppedLiveRowOnAResultWithoutTheKeptStart() {
    using Press = WpdAgentV3Press;
    const auto start_allowed = [](const WpdAgentV3StatePayload& state) {
        return std::ranges::any_of(state.presses, [](const WpdAgentV3PressStatus& item) {
            return item.press == Press::StartLive && item.allowed;
        });
    };
    const auto exclusive = [](const std::optional<WpdAgentV3Result>& result) {
        return LiveHeldRows(result) + LiveStoppedRows(result) <= 1U;
    };
    {
        AdjustRig rig(true, true, true);
        rig.may_restart = false;
        const auto run = rig.CaptureShown();
        rig.session->Tick();
        auto state = rig.StatePayload();
        Check(AllCamerasStopped(state) && start_allowed(state), "the cameras are stopped and StartLive can be pressed");
        const auto& result = state.capture.result;
        Check(result && LiveStoppedRows(result) == 1U && LiveHeldRows(result) == 0U &&
            result->rows.back().kind == capture_stage_text::kLiveStoppedRowKind &&
            result->rows.back().text == capture_stage_text::kLiveStoppedRowText,
            "the last row of a result that keeps no start says that a retake does not bring the picture back");
        Check(result->rows.back().kind == "liveStopped", "the kind of the row is liveStopped");
        {
            auto without_last = *result;
            without_last.rows.pop_back();
            Check(RowsOfResult(without_last) == rig.made_rows, "the rows of the capture are all there and the row is the only one added");
        }
        Check(RowsOfResult(*rig.ShownResult()) == RowsOfResult(*result), "a second read of the state gives the same rows (the row is not accumulated)");
        Check(rig.counts.starts == 0U && rig.counts.restart_logs == 0U && rig.counts.stops == 1U, "nothing was sent to a camera for the row");

        // Putting the result away with no start kept sends nothing, and the row stays.
        Check(!rig.Dismiss(run) && rig.counts.starts == 0U && rig.counts.restart_logs == 0U, "the press that puts the result away sends nothing");
        Check(LiveStoppedRows(rig.ShownResult()) == 1U, "the row stays while Live View is stopped");

        // The hand adjustment and a remake run while it is stopped; the version that is made keeps the row and sends nothing.
        Check(!rig.Adjust(WpdAgentV3ResultAdjustAction::Step), "a step is taken");
        (void)rig.Settle();
        (void)rig.SettlePreview();
        Check(!rig.Adjust(WpdAgentV3ResultAdjustAction::Remake), "a remake is taken");
        const auto remade = rig.Settle();
        const auto shown = rig.ShownResult();
        Check(remade.revision == 2U && shown && shown->revision == 2U && LiveStoppedRows(shown) == 1U &&
            shown->rows.back().kind == capture_stage_text::kLiveStoppedRowKind && exclusive(shown) && rig.counts.starts == 0U,
            "the remade version says it too, as its last row, and nothing is sent");

        // A person starts Live View: the row goes. Stopped again: it comes back.
        Check(!rig.PressOnly(Press::StartLive) && rig.counts.starts == 1U, "a person starts Live View");
        state = rig.StatePayload();
        Check(LiveStoppedRows(state.capture.result) == 0U && !start_allowed(state), "no row while Live View runs");
        Check(!rig.PressOnly(Press::StopLive), "a person stops Live View");
        rig.session->Tick();
        state = rig.StatePayload();
        Check(AllCamerasStopped(state) && start_allowed(state) && LiveStoppedRows(state.capture.result) == 1U && exclusive(state.capture.result),
            "the row comes back when Live View is stopped and StartLive can be pressed again");

        // StartLive cannot be pressed: the sentence "press the button" would be false, so there is no row.
        rig.counts.start_allowed = false;
        state = rig.StatePayload();
        Check(!start_allowed(state) && LiveStoppedRows(state.capture.result) == 0U, "no row while StartLive cannot be pressed");
        rig.counts.start_allowed = true;
        state = rig.StatePayload();
        Check(start_allowed(state) && LiveStoppedRows(state.capture.result) == 1U, "the row is there again when it can");
    }
    {
        // A result that keeps the start says the other sentence only (the two rows never stand together), and none after the press.
        AdjustRig rig(true, true, true);
        const auto run = rig.CaptureShown();
        rig.session->Tick();
        auto shown = rig.ShownResult();
        Check(LiveHeldRows(shown) == 1U && LiveStoppedRows(shown) == 0U && exclusive(shown), "a result that keeps the start has the liveHeld row only");
        Check(!rig.Dismiss(run) && rig.counts.starts == 1U, "the press sends the kept start");
        shown = rig.ShownResult();
        Check(LiveHeldRows(shown) == 0U && LiveStoppedRows(shown) == 0U, "no row of either kind when Live View runs");
    }
    {
        // A full result gets no row and loses no row; one row short of full gets it as its last row.
        AdjustRig full(true, true, true);
        full.may_restart = false;
        full.pad_rows = kWpdAgentV3MaxRows;
        (void)full.CaptureShown();
        full.session->Tick();
        const auto shown = full.ShownResult();
        Check(shown && shown->rows.size() == kWpdAgentV3MaxRows && LiveStoppedRows(shown) == 0U && RowsOfResult(*shown) == full.made_rows,
            "a full result gets no liveStopped row and no row of it is dropped");
        AdjustRig room(true, true, true);
        room.may_restart = false;
        room.pad_rows = kWpdAgentV3MaxRows - 1U;
        (void)room.CaptureShown();
        room.session->Tick();
        const auto last = room.ShownResult();
        Check(last && last->rows.size() == kWpdAgentV3MaxRows && LiveStoppedRows(last) == 1U &&
            last->rows.back().kind == capture_stage_text::kLiveStoppedRowKind, "a result with room for one row gets it as its last row");
    }
    {
        // A session without the part (no boundary for the put-away) never says it: its capture restarts Live View by itself in the usual case,
        // and a capture that may not restart leaves Live View stopped with no row about it.
        AdjustRig rig(true, true, false);
        rig.may_restart = false;
        (void)rig.CaptureShown();
        rig.session->Tick();
        const auto state = rig.StatePayload();
        Check(!rig.session->SupportsResultDismiss() && AllCamerasStopped(state) && start_allowed(state) &&
            LiveStoppedRows(state.capture.result) == 0U && LiveHeldRows(state.capture.result) == 0U,
            "a session without the part adds no row");
    }
}

// The rows of capture.rows of one kind, in order.
std::vector<WpdAgentV3Row> CaptureRowsOfKind(const WpdAgentV3StatePayload& state, std::string_view kind) {
    std::vector<WpdAgentV3Row> rows;
    for (const auto& row : state.capture.rows) {
        if (row.kind == kind) rows.push_back(row);
    }
    return rows;
}

// M-18 (#453): the rows liveStarting and liveIdle of capture.rows. liveStarting stands while a camera is starting and counts the seconds
// from the start that the Agent sent, with the Agent's own clock; liveIdle stands while both cameras are stopped, no capture runs or is
// shown, and StartLive can be pressed. They are copies in the state only: nothing is sent to a camera for them.
void LiveRowsFollowTheStateOfLive() {
    namespace text = capture_stage_text;
    using Press = WpdAgentV3Press;
    using Camera = WpdAgentCameraState;
    const auto seconds = [](double count) {
        return std::chrono::duration_cast<WpdAgentStillClock::duration>(std::chrono::duration<double>(count));
    };
    const std::string idle_text = "ライブは止まっています。［ライブを始める］で始まります";
    AdjustRig rig(false, false, false);
    const auto kinds = [&rig] {
        std::vector<std::string> kinds;
        for (const auto& row : rig.StatePayload().capture.rows) kinds.push_back(row.kind);
        return kinds;
    };
    const auto starting = [&rig] { return CaptureRowsOfKind(rig.StatePayload(), text::kLiveStartingRowKind); };

    // The kinds and the sentences are the ones of the pipe.
    Check(text::kLiveStartingRowKind == "liveStarting" && text::kLiveIdleRowKind == "liveIdle", "the kinds of the two rows");
    Check(text::kLiveIdleRowText == idle_text, "the sentence of the row liveIdle");
    Check(text::LiveStartingRowText("12 秒") == "ライブを始めています（12 秒）", "the sentence of the row liveStarting");

    // Live runs: no row.
    Check(kinds().empty(), "no row while Live View runs");

    // Stopping is not stopped: no row. Both stopped with StartLive allowed: the row liveIdle, alone.
    Check(!rig.PressOnly(Press::StopLive), "StopLive is taken");
    Check(kinds().empty(), "no row while the cameras are stopping");
    rig.session->Tick();
    auto state = rig.StatePayload();
    Check(AllCamerasStopped(state) && state.capture.status == WpdAgentV3CaptureStatus::None && state.capture.rows.size() == 1U &&
        state.capture.rows[0].kind == "liveIdle" && state.capture.rows[0].text == idle_text,
        "both cameras stopped, no capture and StartLive allowed: the row liveIdle says that Live View is stopped");
    Check(rig.counts.starts == 0U && rig.counts.stops == 1U, "the row sends nothing to a camera");

    // StartLive cannot be pressed: the reason of the press is what is said, and there is no row.
    rig.counts.start_allowed = false;
    Check(kinds().empty(), "no row while StartLive cannot be pressed");
    rig.counts.start_allowed = true;
    Check(kinds() == std::vector<std::string>{"liveIdle"}, "the row is there again when it can");

    // The Agent sends the start: the row liveStarting counts the seconds from that moment, with the clock of the Agent.
    rig.clock_now += seconds(100);
    const auto sent = rig.clock_now;
    Check(!rig.PressOnly(Press::StartLive) && rig.counts.starts == 1U, "the start is sent");
    rig.counts.camera = Camera::Starting;
    auto rows = starting();
    Check(rows.size() == 1U && rows[0].text == "ライブを始めています（0 秒）" && kinds() == std::vector<std::string>{"liveStarting"},
        "a camera is starting: the row liveStarting alone, at 0 seconds");
    rig.clock_now = sent + seconds(7);
    Check(starting().at(0).text == "ライブを始めています（7 秒）", "7 seconds after the start");
    rig.clock_now = sent + seconds(7.9);
    Check(starting().at(0).text == "ライブを始めています（7 秒）", "seconds are counted down, never rounded up");
    rig.clock_now = sent + seconds(59);
    Check(starting().at(0).text == "ライブを始めています（59 秒）", "59 seconds after the start");
    rig.clock_now = sent + seconds(65);
    Check(starting().at(0).text == "ライブを始めています（1 分 5 秒）" &&
        starting().at(0).text == text::LiveStartingRowText(text::LiveElapsedText(65)),
        "past 60 seconds the time is said as the recalibration says it");
    rig.clock_now = sent + seconds(125);
    Check(starting().at(0).text == "ライブを始めています（2 分 5 秒）", "125 seconds after the start");
    Check(rig.counts.starts == 1U && rig.counts.stops == 1U, "the rows send nothing to a camera");

    // Live runs: the row goes, and the seconds do not go on. A new start counts from its own moment.
    rig.counts.camera = Camera::Live;
    Check(kinds().empty(), "no row while Live View runs");
    Check(!rig.PressOnly(Press::StopLive), "StopLive is taken again");
    rig.session->Tick();
    Check(kinds() == std::vector<std::string>{"liveIdle"}, "stopped again: the row liveIdle");
    rig.clock_now += seconds(500);
    const auto sent_again = rig.clock_now;
    Check(!rig.PressOnly(Press::StartLive) && rig.counts.starts == 2U, "the start is sent again");
    rig.counts.camera = Camera::Starting;
    Check(starting().at(0).text == "ライブを始めています（0 秒）", "the second start counts from its own moment");
    rig.clock_now = sent_again + seconds(3);
    Check(starting().at(0).text == "ライブを始めています（3 秒）", "and goes on from there");

    // A start that the Agent did not send itself is counted from the first state that shows it.
    rig.counts.camera = Camera::Live;
    Check(kinds().empty(), "Live runs after the second start");
    Check(!rig.PressOnly(Press::StopLive), "StopLive is taken a third time");
    rig.session->Tick();
    rig.clock_now += seconds(40);
    rig.counts.camera = Camera::Starting;
    Check(starting().at(0).text == "ライブを始めています（0 秒）", "a start that was not sent by the Agent is counted from the first state that shows it");
    rig.clock_now += seconds(4);
    Check(starting().at(0).text == "ライブを始めています（4 秒）", "and goes on from there");
    Check(rig.counts.starts == 2U, "no start was sent for the row");

    // A start that the Agent sent and that no state showed as starting (the cameras were live at the next state): its moment goes when
    // every camera is live, so a later start that the Agent did not send is counted from the first state that shows it, not from that
    // older moment.
    rig.counts.camera = Camera::Live;
    Check(kinds().empty(), "Live runs after the start that was not sent by the Agent");
    Check(!rig.PressOnly(Press::StopLive), "StopLive is taken a fourth time");
    rig.session->Tick();
    rig.clock_now += seconds(10);
    Check(!rig.PressOnly(Press::StartLive) && rig.counts.starts == 3U && rig.counts.camera == Camera::Live,
        "the third start is sent and the cameras are live at once");
    Check(kinds().empty(), "no state showed a camera starting, and Live runs");
    rig.clock_now += seconds(300);
    Check(!rig.PressOnly(Press::StopLive), "StopLive is taken a fifth time");
    rig.session->Tick();
    Check(kinds() == std::vector<std::string>{"liveIdle"}, "stopped after the start that was never seen");
    rig.clock_now += seconds(40);
    rig.counts.camera = Camera::Starting;
    Check(starting().at(0).text == "ライブを始めています（0 秒）",
        "a start that was not sent is counted from the first state that shows it, not from the start that was never seen");
    rig.clock_now += seconds(4);
    Check(starting().at(0).text == "ライブを始めています（4 秒）", "and goes on from there");
    Check(rig.counts.starts == 3U, "no start was sent for the row");

    // A start that was sent and is not shown yet (the cameras are still stopped) keeps its moment: the seconds are counted from the send.
    rig.counts.camera = Camera::Live;
    Check(kinds().empty(), "Live runs again");
    Check(!rig.PressOnly(Press::StopLive), "StopLive is taken a sixth time");
    rig.session->Tick();
    rig.clock_now += seconds(20);
    const auto sent_fourth = rig.clock_now;
    Check(!rig.PressOnly(Press::StartLive) && rig.counts.starts == 4U, "the fourth start is sent");
    rig.counts.camera = Camera::Stopped;
    rig.clock_now = sent_fourth + seconds(2);
    Check(kinds().empty(), "the cameras are still stopped after the send and StartLive cannot be pressed: no row");
    rig.counts.camera = Camera::Starting;
    Check(starting().at(0).text == "ライブを始めています（2 秒）", "a start that was sent is counted from the send, also when the cameras were still stopped");
}

// M-18: no liveIdle while a result is shown: the result has its own last row (liveStopped), which still stands where it did. Once a person
// has put that result away, the row liveIdle is said as it is before the first capture, although the Agent still holds the result and the
// status stays ended. A put-away that names another run changes nothing.
void LiveIdleRowWaitsUntilTheResultIsPutAway() {
    namespace text = capture_stage_text;
    AdjustRig rig(true, true, true);
    rig.may_restart = false;
    const auto run = rig.CaptureShown();
    rig.session->Tick();
    auto state = rig.StatePayload();
    Check(AllCamerasStopped(state) && state.capture.status == WpdAgentV3CaptureStatus::Ended && state.capture.rows.empty() &&
        LiveStoppedRows(state.capture.result) == 1U, "a result is shown and the cameras are stopped: no liveIdle, and the result has its own row");
    Check(!rig.Dismiss(run + "x"), "a put-away that names another run is taken");
    state = rig.StatePayload();
    Check(state.capture.status == WpdAgentV3CaptureStatus::Ended && CaptureRowsOfKind(state, text::kLiveIdleRowKind).empty(),
        "the result that is shown was not put away: still no liveIdle");
    Check(!rig.Dismiss(run), "the result is put away");
    state = rig.StatePayload();
    Check(state.capture.status == WpdAgentV3CaptureStatus::Ended && AllCamerasStopped(state) &&
        CaptureRowsOfKind(state, text::kLiveIdleRowKind).size() == 1U,
        "the Agent still holds the result (the status is ended), but a person put it away: the liveIdle row is said as before a capture");
}

// M-6 A-2 (#453): the row drawingSwap of capture.rows stands after the result of a pair capture was put away, while the position machine
// says that nothing has happened to the position since (an estimate asked for, a hand step, a capture, a changed condition take the mark
// off, which the machine's own tests cover) and the position is not set by hand. The press only marks: no estimate is asked for, nothing
// moves, and nothing more is sent to a camera than the one kept start that the press already sent.
void DrawingSwapRowFollowsAClosedResult() {
    namespace text = capture_stage_text;
    const std::string swap_text = "図面を入れ替えた時は、手を離してから［自動調整］を押し、それから撮影してください";
    Check(text::kDrawingSwapRowKind == "drawingSwap" && text::kDrawingSwapRowText == swap_text, "the kind and the sentence of the row drawingSwap");
    AdjustRig rig(true, true, true);
    rig.counts.view = LivePlacementView{};
    rig.counts.estimate_available = true;
    const auto swap = [&rig] { return CaptureRowsOfKind(rig.StatePayload(), text::kDrawingSwapRowKind); };

    const auto run = rig.CaptureShown();
    rig.session->Tick();
    Check(swap().empty() && rig.counts.marks == 0U && rig.counts.mark_clears == 1U,
        "a pair capture takes the mark off and a result that is shown has no row");
    const auto stops = rig.counts.stops;

    // A press for another result marks nothing.
    Check(!rig.Dismiss("another-run") && rig.counts.marks == 0U && swap().empty(), "a press for a result that is not the one shown marks nothing");

    // The result is put away: the mark is made, the kept start is sent once, nothing else.
    Check(!rig.Dismiss(run) && rig.counts.marks == 1U && rig.counts.starts == 1U && rig.counts.stops == stops,
        "putting the result away marks the position and sends only the kept start");
    auto state = rig.StatePayload();
    auto rows = CaptureRowsOfKind(state, text::kDrawingSwapRowKind);
    Check(rows.size() == 1U && rows[0].text == swap_text && state.capture.rows.size() == 1U, "the row drawingSwap stands alone in capture.rows");
    Check(state.capture.status == WpdAgentV3CaptureStatus::Ended && state.capture.result.has_value(), "the Agent still holds the result");

    // Every position but one set by hand gets the row.
    using Source = LivePlacementSource;
    for (const auto source : {Source::fixed_condition, Source::auto_start, Source::auto_button, Source::after_capture}) {
        rig.counts.view->source = source;
        Check(swap().size() == 1U, "a position that is not set by hand gets the row");
    }
    rig.counts.view->source = Source::manual;
    Check(swap().empty(), "a position set by hand gets no row: the button would replace it");
    rig.counts.view->source = Source::auto_button;
    rig.counts.view->hand_wanted = m2::HandCounts{4, 0, 0};
    Check(swap().empty(), "a hand position that waits to be drawn gets no row");
    rig.counts.view->hand_wanted.reset();
    Check(swap().size() == 1U, "the row is back when nothing waits");

    // The machine took the mark off (an estimate was asked for, a hand step or a capture came, the condition changed): no row.
    rig.counts.view->result_closed = false;
    Check(swap().empty(), "no row once the machine says that something happened to the position");
    rig.counts.view->result_closed = true;
    Check(swap().size() == 1U, "the row follows the machine");

    // The row advises the press of 自動調整 (Q3): with no estimate to ask for the press is refused, and the row is not said.
    const auto auto_adjust_allowed = [&rig] {
        const auto variant = rig.session->State();
        const auto* payload = std::get_if<WpdAgentV3StatePayload>(&variant);
        return payload != nullptr && std::ranges::any_of(payload->presses, [](const auto& item) {
            return item.press == WpdAgentV3Press::AutoAdjust && item.allowed;
        });
    };
    Check(auto_adjust_allowed() && swap().size() == 1U, "the press of 自動調整 is allowed and the row is said");
    rig.counts.estimate_available = false;
    Check(!auto_adjust_allowed() && swap().empty(), "the press of 自動調整 is refused (no estimate can be asked for): no row");
    rig.counts.estimate_available = true;
    Check(auto_adjust_allowed() && swap().size() == 1U, "the press is allowed again and the row is back");

    // A stage 2 with no position machine never says it.
    rig.counts.view.reset();
    Check(swap().empty(), "no view of a position machine: no row");

    // The next capture takes the mark off.
    rig.counts.view = LivePlacementView{};
    rig.counts.view->result_closed = true;
    (void)rig.CaptureShown();
    Check(rig.counts.mark_clears == 2U && !rig.counts.view->result_closed && swap().empty(), "the next capture takes the mark off");

    // A person who started Live View by hand before putting the result away still gets the row: the result was put away all the same.
    AdjustRig by_hand(true, true, true);
    by_hand.counts.view = LivePlacementView{};
    by_hand.counts.estimate_available = true;
    const auto second = by_hand.CaptureShown();
    by_hand.session->Tick();
    Check(!by_hand.PressOnly(WpdAgentV3Press::StartLive) && by_hand.counts.starts == 1U, "a person starts Live View");
    Check(!by_hand.Dismiss(second) && by_hand.counts.marks == 1U && by_hand.counts.starts == 1U && CaptureRowsOfKind(by_hand.StatePayload(), text::kDrawingSwapRowKind).size() == 1U,
        "the result put away afterwards marks the position and sends nothing");

    // A session without the part of the put-away never marks.
    AdjustRig without(true, true, false);
    without.counts.view = LivePlacementView{};
    (void)without.CaptureShown();
    Check(without.counts.marks == 0U && CaptureRowsOfKind(without.StatePayload(), text::kDrawingSwapRowKind).empty(), "no put-away part, no mark and no row");
}

// L-8: a remake that fails lets the saved photos go (it began), but the amount entered is still not the shown version's, so the preview of
// that amount comes back by itself: it reads the photos again and draws it, with no press, and sends nothing to a camera and writes nothing.
// A remake that is saved makes the amount the shown version's, so nothing is read again.
void ResultFailedRemakeDrawsThePreviewAgain() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Status = WpdAgentV3ResultPreviewStatus;
    using Slot = WpdAgentV3SeamCropSlot;
    namespace show = result_preview_text;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    const auto fine = LiveHandCountsOf(LiveHandButton::right, true);
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a step is taken");
    (void)rig.Settle();
    auto preview = rig.SettlePreview([&] { return ShadeOfDelta(fine); });
    Check(preview.status == Status::Shown && rig.loads.load() == 1U && rig.draws.load() == 1U, "the step's preview is shown, the photos are read once");

    // The remake fails.
    {
        const std::lock_guard lock(rig.mutex);
        rig.fail = true;
    }
    const auto starts = rig.counts.starts;
    const auto stops = rig.counts.stops;
    Check(!rig.Adjust(Action::Remake), "a remake is taken");
    const auto answer = rig.Settle();
    Check(answer.status == WpdAgentV3ResultAdjustStatus::Failed && answer.revision == 1U &&
        HasRow(answer, result_adjust_text::RemakeFailedText(result_adjust_text::RemakeFailure::composite_unavailable)),
        "the remake fails and the screen says why, with the shown version kept");
    // With no press, the next ticks ask for the preview of the amount entered again.
    preview = rig.Preview();
    Check(preview.status == Status::Loading || preview.status == Status::Drawing, "the preview of the amount entered is asked for again with no press");
    preview = rig.SettlePreview([&] { return ShadeOfDelta(fine); });
    Check(preview.status == Status::Shown && preview.rows == std::vector{show::ShownText(1)}, "the preview of the amount entered is shown again");
    Check(rig.loads.load() == 2U && rig.draws.load() == 2U, "the photos were read again and the amount was drawn once more");
    Check(ShadeOf(rig.Preview(Slot::Top, preview.preview_serial).crop) == ShadeOfDelta(fine), "the crops are the amount's that was entered");
    {
        const std::lock_guard lock(rig.mutex);
        Check(rig.drawn.size() == 2U && rig.drawn.back().manual_entered == fine, "the drawing was given the amount that was entered");
    }
    Check(rig.counts.starts == starts && rig.counts.stops == stops, "nothing was sent to a camera for the preview");
    Check(NamesIn(rig.RunPath()) == std::vector<std::string>{"capture", "review", "review-r0002", "state"},
        "the preview wrote nothing: the failed version's folder and its intent record only");

    // The remake that is saved makes the amount the shown version's: no preview is asked for and no photo is read again.
    Check(!rig.Adjust(Action::Remake), "a remake is taken again");
    const auto saved = rig.Settle();
    // The version that failed keeps its number (its folder review-r0002 stays): a number is never used again, so the saved one is 3.
    Check(saved.revision == 3U && saved.status == WpdAgentV3ResultAdjustStatus::Idle, "the remake is saved as version 3, after the one that failed");
    preview = rig.SettlePreview();
    Check(saved.revision.has_value() && preview.status == Status::None && preview.rows == std::vector{show::SavedText(*saved.revision)},
        "after a saved remake nothing is previewed");
    for (int i = 0; i < 5; ++i) rig.session->Tick();
    Check(rig.loads.load() == 2U && rig.draws.load() == 2U, "a saved remake does not read the photos again");
}

// L-10: the sentence that says "the first time only" is the first read of the saved photos of a result. A read of the same result after the
// photos were let go (a remake that was saved) says that they are read again. A result of another run is a first read again.
void ResultPreviewReloadSaysAgain() {
    using Action = WpdAgentV3ResultAdjustAction;
    using Status = WpdAgentV3ResultPreviewStatus;
    namespace show = result_preview_text;
    AdjustRig rig;
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    Check(show::LoadingText() != show::ReloadingText(), "the two sentences are different");

    // The first read of this result.
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a step is taken");
    (void)rig.Settle();
    auto preview = rig.Preview();
    Check(preview.status == Status::Loading && preview.rows == std::vector{show::LoadingText()}, "the first read of a result says that it is the first");
    Check(rig.SettlePreview().status == Status::Shown && rig.loads.load() == 1U, "the preview is shown after one read");

    // A remake that is saved lets the photos go; the next press reads them again, and says so.
    Check(!rig.Adjust(Action::Remake), "a remake is taken");
    (void)rig.Settle();
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a step on the remade version is taken");
    (void)rig.Settle();
    preview = rig.Preview();
    Check(preview.status == Status::Loading && preview.rows == std::vector{show::ReloadingText()},
        "a read after the photos were let go says that they are read again");
    Check(rig.SettlePreview().status == Status::Shown && rig.loads.load() == 2U, "the preview is shown after the second read");

    // Another result of the same session: a first read again.
    (void)rig.Capture();
    (void)rig.Settle();
    Check(!rig.Adjust(Action::Step, WpdAgentV2Direction::Right, WpdAgentV2StepSize::Fine), "a step on the next result is taken");
    (void)rig.Settle();
    preview = rig.Preview();
    Check(preview.status == Status::Loading && preview.rows == std::vector{show::LoadingText()}, "a result of another run is a first read again");
    Check(rig.SettlePreview().status == Status::Shown && rig.loads.load() == 3U, "its preview is shown");
}

// #451: a remake is work that sends nothing to a camera but that readSendsEnded waits for: while it runs, the Agent has not said that it sends
// nothing more, even when the stage 1 session's Live block is on; once it has ended the answer is true.
void ResultRemakeHoldsReadSendsEnded() {
    using Action = WpdAgentV3ResultAdjustAction;
    AdjustRig rig;
    Check(rig.session->SupportsSendsEnded(), "the session offers readSendsEnded");
    (void)rig.Capture();
    (void)rig.Settle();
    {
        const std::lock_guard lock(rig.mutex);
        rig.step_limit = 1000;
    }
    Check(!rig.Adjust(Action::Step), "a step is taken");
    (void)rig.Settle();
    Check(!rig.session->CameraSendsEnded(), "without the block the answer is false");
    rig.Hold(true);
    Check(!rig.Adjust(Action::Remake), "a remake starts");
    rig.TickUntil([&rig] { return rig.remaking; }, "the remake did not start");
    rig.counts.stage1_blocked = true;
    rig.session->Tick();
    Check(!rig.session->CameraSendsEnded(), "a remake that runs is not an end, whatever the block");
    rig.Hold(false);
    (void)rig.Settle();
    Check(rig.session->CameraSendsEnded(), "the block with no remake under way is an end");
}

// ---- #463: where the cameras stand never changes what is sent to a body, in which order, or what is saved from it ----
//
// The placement (which camera is at the left, and how each camera is turned) moves pictures and words. The shutter order (A then B), the
// commands each body gets, the capture holds, the approval record, the absent body and the originals are decided by the alias alone. Each
// scene below runs with no placement (what the program did before the placement existed), with each of the 32 placements, with a record that
// could not be read and with a provisional condition; what the bodies were sent, what the run left behind and what it saved must be the same
// as with none, and the absolute facts of each scene (the order, the counts, the bytes) are checked on every run.

struct PlacementCase {
    m2::RigPlacement placement;
    std::string name;
};

// The 32 placements: the body at the left, and the quarter turns of the left and of the right camera.
std::vector<PlacementCase> AllPlacementCases() {
    std::vector<PlacementCase> all;
    for (const bool a_left : {true, false}) {
        for (std::uint8_t left_turns = 0; left_turns < 4; ++left_turns) {
            for (std::uint8_t right_turns = 0; right_turns < 4; ++right_turns) {
                m2::RigPlacement placement;
                placement.left = {a_left ? m2::RigBody::cam_a : m2::RigBody::cam_b, m2::QuarterTurns::Check(left_turns)};
                placement.right = {a_left ? m2::RigBody::cam_b : m2::RigBody::cam_a, m2::QuarterTurns::Check(right_turns)};
                all.push_back({placement, std::string(a_left ? "A left, turns " : "B left, turns ") + std::to_string(left_turns) + "/" +
                    std::to_string(right_turns)});
            }
        }
    }
    Check(all.size() == 32, "there are 32 placements");
    return all;
}

// Placements as a capture's setup carries them: each of the 32, and the three states of a condition that are not a plain placement.
std::vector<std::pair<std::string, std::optional<m2::CompositePlacement>>> CompositeCasesOf(bool all_placements) {
    std::vector<std::pair<std::string, std::optional<m2::CompositePlacement>>> cases;
    cases.emplace_back("no placement in the setup", std::nullopt);
    const auto placements = AllPlacementCases();
    for (std::size_t i = 0; i < placements.size(); ++i) {
        if (!all_placements && i % 7 != 0) continue;
        m2::CompositePlacement composite;
        composite.placement = placements[i].placement;
        cases.emplace_back(placements[i].name, composite);
    }
    {   // The record of the placement could not be read: the condition's own placement, said so.
        m2::CompositePlacement composite;
        composite.layout_record_unreadable = true;
        cases.emplace_back("an unreadable layout record", composite);
    }
    {   // The condition drawn is the one made in memory for the placement.
        m2::CompositePlacement composite;
        composite.placement.left = {m2::RigBody::cam_b, m2::QuarterTurns::Check(0)};
        composite.placement.right = {m2::RigBody::cam_a, m2::QuarterTurns::Check(0)};
        composite.provisional = true;
        composite.parent_condition_sha256 = std::string(64, 'c');
        cases.emplace_back("a provisional condition", composite);
    }
    return cases;
}

struct PlacementScene {
    const char* what;
    bool approved;
    int target;                                       // -1: a pair, 0 / 1: the one camera of that registered index
    std::optional<std::array<bool, 2>> present;       // the bodies found when Live View started (a one-camera capture only, #460)
    std::function<void(OneCameraRig&, std::vector<WpdStillEvent>&)> arrange;
    std::array<unsigned, 2> shutters;                 // the shutters that each body must be sent
    bool holds_left;                                  // the run leaves a capture hold
    bool all_placements;
};

// What a run left, as one value: what each body was sent, the holds, the result, the approval record and the opens and closes.
struct PlacementFingerprint {
    std::vector<std::string> trace;
    std::vector<std::string> holds;
    std::vector<std::string> images;
    int camera_side{};
    bool may_restart{};
    bool shot_without_approval{};
    std::optional<BodySettings> settings;
    std::optional<std::vector<unsigned char>> approval;
    std::array<unsigned, 2> shutters{};
    std::array<std::array<unsigned, 2>, 2> opens{};
    std::array<unsigned, 2> closed{};
    friend bool operator==(const PlacementFingerprint&, const PlacementFingerprint&) = default;
};

PlacementFingerprint RunPlacementScene(const PlacementScene& scene, const std::string& name,
    const std::optional<m2::CompositePlacement>& composite) {
    const auto& defaults = DefaultBodySettings();
    const std::string said = std::string(scene.what) + ", " + name + ": ";
    const auto expect = [&](bool value, const char* what) { Check(value, (said + what).c_str()); };
    OneCameraRig rig;
    rig.setup.composite_placement = composite;
    if (scene.approved) rig.Approve(defaults);
    std::vector<WpdStillEvent> queue;
    if (scene.arrange) scene.arrange(rig, queue);
    const auto approval_before = records::ReadApprovedSettings(rig.root);
    rig.ResetCounts();
    const auto done = scene.present ? rig.RunOnePresent(scene.target, *scene.present) :
        scene.target < 0 ? rig.RunPair() : rig.RunOne(scene.target);

    // The absolute facts, whatever the placement.
    expect(static_cast<unsigned>(rig.body[0].shutters) == scene.shutters[0] && static_cast<unsigned>(rig.body[1].shutters) == scene.shutters[1] &&
        TraceCount(rig.trace, "A:90c0") == scene.shutters[0] && TraceCount(rig.trace, "B:90c0") == scene.shutters[1],
        "each body is sent the shutter the scene asks for, once or never");
    expect(!rig.opened[0] && !rig.opened[1], "every session is closed");
    if (scene.shutters[0] == 1 && scene.shutters[1] == 1) {
        const auto a = TraceIndex(rig.trace, "A:90c0"), b = TraceIndex(rig.trace, "B:90c0");
        expect(a != std::string::npos && b != std::string::npos && a < b, "the shutter goes to A and then to B");
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& alias = rig.aliases[i];
        const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + alias + "/original.jpg");
        if (scene.shutters[i] == 1) {
            expect(fs::exists(original) && synthetic::ReadBytes(original) == rig.body[i].jpeg,
                "the original saved under an alias is the body of that alias, byte for byte");
            const auto image = std::ranges::find_if(done.result.images, [&](const auto& item) { return item.camera_alias == alias; });
            expect(image != done.result.images.end() && image->role == WpdAgentV3ImageRole::Original &&
                image->sha256 == synthetic::Sha(original) && image->bytes == fs::file_size(original),
                "the result names the original of an alias with the digest and the size of its file");
        } else {
            expect(!fs::exists(rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + alias)),
                "nothing is saved for a body that was not shot");
        }
    }
    const auto approval_after = records::ReadApprovedSettings(rig.root);
    expect(approval_before == approval_after, "the capture neither writes nor moves the approval record");
    expect(rig.HoldsEmpty() == !scene.holds_left, "the holds the run leaves are the ones the scene says");
    if (scene.shutters[0] + scene.shutters[1] != 0 && scene.target < 0 && scene.approved) {
        expect(!done.shot_without_approval, "an approved pair says nothing of the approval");
    }

    PlacementFingerprint fingerprint;
    fingerprint.trace = rig.trace;
    const auto holds = ReadCameraHolds(rig.holds, rig.Location(), rig.aliases, rig.digest);
    expect(holds.holds_readable, "the holds can be read after the run");
    for (const auto& hold : holds.holds) {
        fingerprint.holds.push_back(hold.alias.value_or("-") + ":" + std::to_string(static_cast<int>(hold.kind)) + ":" +
            (hold.cause ? std::to_string(static_cast<int>(*hold.cause)) : std::string("-")));   // not the serial: each session draws it at random
    }
    for (const auto& image : done.result.images) {
        fingerprint.images.push_back(std::to_string(static_cast<int>(image.role)) + "|" + image.camera_alias.value_or("-") + "|" + image.sha256 + "|" +
            std::to_string(image.bytes));
    }
    fingerprint.camera_side = static_cast<int>(done.result.camera_side);
    fingerprint.may_restart = done.may_restart;
    fingerprint.shot_without_approval = done.shot_without_approval;
    if (done.settings) fingerprint.settings = done.settings->bodies;
    fingerprint.approval = approval_after;
    fingerprint.shutters = {static_cast<unsigned>(rig.body[0].shutters), static_cast<unsigned>(rig.body[1].shutters)};
    fingerprint.opens = rig.opens;
    fingerprint.closed = rig.closed;
    return fingerprint;
}

// Items 1 to 4 and 11 of the placement's safety list: the same shots, in the same order, from the same bodies, whatever the placement.
void PlacementNeverChangesWhatTheBodiesAreSent() {
    const auto none = std::optional<std::array<bool, 2>>{};
    const std::vector<PlacementScene> scenes{
        {"a pair that is approved", true, -1, none, {}, {1, 1}, false, true},
        {"a pair that is not approved", false, -1, none, {}, {1, 1}, false, true},
        {"one camera, CAM-A", true, 0, none, {}, {1, 0}, false, true},
        {"one camera, CAM-B", true, 1, none, {}, {0, 1}, false, true},
        {"one camera, CAM-A, with CAM-B absent", true, 0, std::array<bool, 2>{true, false}, {}, {1, 0}, false, false},
        {"one camera, CAM-B, with CAM-A absent", true, 1, std::array<bool, 2>{false, true}, {}, {0, 1}, false, false},
        {"a pair that CAM-B refuses", true, -1, none,
            [](OneCameraRig& rig, std::vector<WpdStillEvent>&) { rig.body[1].live_on = true; }, {0, 0}, false, false},
        {"a pair with a notice of an image from CAM-A", true, -1, none,
            [](OneCameraRig& rig, std::vector<WpdStillEvent>& queue) {
                queue.push_back({0xc101, 123});
                rig.body[0].live_on = true;
                rig.body[0].camera_queue = &queue;
            }, {0, 0}, true, false},
        {"a pair stopped by a settings write hold", true, -1, none,
            [](OneCameraRig& rig, std::vector<WpdStillEvent>&) {
                rig.on_open = [&rig](std::size_t, ProductCaptureSession) { rig.settings_hold = true; };
            }, {0, 0}, false, false},
    };
    for (const auto& scene : scenes) {
        const auto cases = CompositeCasesOf(scene.all_placements);
        const auto baseline = RunPlacementScene(scene, cases.front().first, cases.front().second);
        // A pair that is not approved is shot, and says so.
        if (!scene.approved && scene.target < 0) {
            Check(baseline.shot_without_approval && !baseline.approval, "a pair with no approval record is shot with the warning");
        }
        for (std::size_t i = 1; i < cases.size(); ++i) {
            const auto& [name, composite] = cases[i];
            const auto run = RunPlacementScene(scene, name, composite);
            Check(run == baseline, (std::string(scene.what) + ", " + name + ": the commands, the holds, the result and the records are the "
                "same as with no placement").c_str());
        }
    }
}

// Item 10 and the frozen copy: the setup that the program makes from the view that was on the screen. A swap that comes after the freeze
// changes nothing of the capture, the placement of an unreadable record is the condition's own, and a capture goes ahead with each of them.
// A view whose record could not be read has the condition's own placement whatever placement was asked for, so that view is one input: it is
// run once (running it for each of the 32 placements ran the same capture 32 times).
void FrozenSetupKeepsThePlacementAndTheCaptureGoesAhead() {
    struct FrozenCase {
        std::string name;
        m2::RigPlacement placement;
        bool unreadable;
    };
    std::vector<FrozenCase> cases;
    for (const auto& item : AllPlacementCases()) cases.push_back({item.name, item.placement, false});
    cases.push_back({"any placement asked for", m2::RigPlacement{}, true});
    for (const auto& item : cases) {
        const bool unreadable = item.unreadable;
        AgentCondition condition;   // not a condition that can draw: the setup still carries the placement of the view
        condition.rig.placement = item.placement;
        condition.rig.record_state = unreadable ? m2::RigLayoutRecordState::unreadable : m2::RigLayoutRecordState::read;
        const auto setup = wpd_agent_product_still_detail::CaptureSetupFromFrozenView(condition, nullptr, std::nullopt);
        const std::string said = item.name + (unreadable ? ", unreadable record: " : ", record read: ");
        Check(setup.composite_placement && setup.composite_placement->placement == condition.rig.placement &&
            !setup.composite_placement->provisional && !setup.composite_placement->parent_condition_sha256 &&
            setup.composite_placement->layout_record_unreadable == unreadable,
            (said + "the setup carries the placement and the state of the record of the view").c_str());
        Check(setup.geometry.orientation == m2::UniformMountOrientation(condition.rig.placement).value_or(m2::MountOrientation::normal),
            (said + "the orientation of the pictures is the one of the placement").c_str());
        Check(!setup.selection.loaded && !setup.position, (said + "a view that cannot draw gives no condition and no position").c_str());

        // A swap pressed after the freeze is a change of the view's copy only: the setup keeps what it was given.
        auto changed = condition;
        changed.rig.placement = m2::SwapSides(condition.rig.placement);
        changed.rig.record_state = m2::RigLayoutRecordState::read;
        Check(setup.composite_placement->placement == condition.rig.placement && changed.rig.placement != condition.rig.placement,
            (said + "a later swap does not reach the setup of a capture that was frozen").c_str());

        // The capture with this setup is the capture of today: both bodies are shot, A then B, and A and B are saved under their own names.
        OneCameraRig rig;
        rig.Approve(DefaultBodySettings());
        rig.setup = setup;
        rig.ResetCounts();
        const auto done = rig.RunPair();
        Check(done.result.camera_side == WpdAgentV3CameraSide::Complete && rig.body[0].shutters == 1 && rig.body[1].shutters == 1 &&
            TraceIndex(rig.trace, "A:90c0") < TraceIndex(rig.trace, "B:90c0") && rig.HoldsEmpty() && done.may_restart &&
            done.result.images.size() == 2 && done.result.images[0].camera_alias == "CAM-A" && done.result.images[1].camera_alias == "CAM-B",
            (said + "the pair is captured and saved as it is with today's placement").c_str());
        for (std::size_t i = 0; i < 2; ++i) {
            const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + rig.aliases[i] + "/original.jpg");
            Check(synthetic::ReadBytes(original) == rig.body[i].jpeg, (said + "an original is the bytes of its own body").c_str());
        }
    }
}

// Item 8 (M8): the remake draws with the placement and the condition of the capture. When the report says another placement (or another
// state of the condition's record, or another condition) nothing is remade, nothing is written, and the originals stay.
void RemakeBasisIsRefusedWhenThePlacementDiffers() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    OneCameraRig rig;
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto profile = synthetic::ReadText(fixture);
    Check(!profile.empty(), "the synthetic rig profile fixture is available");
    const auto settings = synthetic::MakeSettings(rig.sandbox.Path() / "settings", synthetic::ProfileText(profile, false),
        m2::MountOrientation::normal, synthetic::TallRaster());
    const auto id = records::RunId::Check("run-200-901").value();
    const auto run = records::RecordRun::CreateExclusive(rig.root, id);
    const m2::StillReviewRequest parameters{};
    const WpdAgentV3Result before{};
    std::vector<std::string> lines;
    const std::function<void(std::string_view)> log = [&lines](std::string_view line) { lines.emplace_back(line); };

    const auto b_left = [](std::uint8_t left_turns, std::uint8_t right_turns) {
        m2::CompositePlacement composite;
        composite.placement.left = {m2::RigBody::cam_b, m2::QuarterTurns::Check(left_turns)};
        composite.placement.right = {m2::RigBody::cam_a, m2::QuarterTurns::Check(right_turns)};
        return composite;
    };
    const auto basis_of = [&](const std::optional<m2::CompositePlacement>& of_capture, const std::optional<m2::CompositePlacement>& of_report,
        const std::string& condition_sha) {
        WpdAgentStillCaptureRequest request{id, {"CAM-A", "CAM-B"}, rig.digest, WpdAgentStillClock::now() + std::chrono::seconds{30}, {}};
        request.setup.selection.loaded = settings.loaded;
        request.setup.composite_placement = of_capture;
        auto saved = SavedReview(GateCase::under_tolerance, {});
        saved.report_sha256 = std::string(64, 'e');
        saved.fixed_composite_registration->condition_sha256 = condition_sha;
        saved.placement = of_report;
        lines.clear();
        return capture_detail::RemakeBasisOf(request, run, parameters, before, saved, log);
    };
    const auto settings_before = TreeOf(settings.folder);
    const auto records_before = TreeOf(rig.root.Path());
    const auto& sha = settings.loaded.file_sha256;
    const auto refused_said = [&] { return LineCount(lines, "remake_basis refused reason=placement_differs") == 1; };

    // The reports that agree with their capture: today's placement says nothing; another placement or a state of the record says itself.
    {
        const auto basis = basis_of(std::nullopt, std::nullopt, sha);
        Check(basis && basis->run_id == "run-200-901" && basis->prior_report_sha256 == std::string(64, 'e') && lines.empty(),
            "no placement in the setup and none in the report: the remake basis is made");
    }
    {
        const auto basis = basis_of(m2::CompositePlacement{}, std::nullopt, sha);
        Check(basis && lines.empty(), "today's placement is not said by the report, and the basis is made");
    }
    {
        const auto basis = basis_of(b_left(0, 0), b_left(0, 0), sha);
        Check(basis && lines.empty(), "B at the left in the capture and in the report: the basis is made");
    }
    {
        m2::CompositePlacement unreadable;
        unreadable.layout_record_unreadable = true;
        Check(basis_of(unreadable, unreadable, sha) && lines.empty(), "an unreadable record said by both: the basis is made");
        Check(!basis_of(unreadable, std::nullopt, sha) && refused_said(), "an unreadable record that the report does not say: no basis");
    }
    // The reports that differ: no basis, one line, nothing written.
    {
        Check(!basis_of(b_left(0, 0), std::nullopt, sha) && refused_said(), "B at the left in the capture, nothing in the report: no basis");
        Check(!basis_of(b_left(0, 0), b_left(2, 2), sha) && refused_said(), "another turn of the cameras in the report: no basis");
        Check(!basis_of(b_left(0, 0), m2::CompositePlacement{}, sha) && refused_said(), "the other side in the report: no basis");
        Check(!basis_of(std::nullopt, b_left(0, 0), sha) && refused_said(), "today's placement in the capture, B at the left in the report: no basis");
        auto provisional = b_left(0, 0);
        provisional.provisional = true;
        provisional.parent_condition_sha256 = std::string(64, 'c');
        Check(!basis_of(b_left(0, 0), provisional, sha) && refused_said(), "a provisional condition in the report only: no basis");
        Check(!basis_of(provisional, b_left(0, 0), sha) && refused_said(), "a provisional condition in the capture only: no basis");
        auto unreadable = b_left(0, 0);
        unreadable.layout_record_unreadable = true;
        Check(!basis_of(b_left(0, 0), unreadable, sha) && refused_said(), "an unreadable record in the report only: no basis");
        Check(!basis_of(b_left(0, 0), b_left(0, 0), std::string(64, 'f')) && refused_said(),
            "the same placement but another condition than the report's: no basis");
    }
    Check(TreeOf(settings.folder) == settings_before && TreeOf(rig.root.Path()) == records_before,
        "refusing a remake basis writes nothing, neither into the settings folder nor into the records");
}

// ---- #463 stage 2: a capture with the cameras turned by quarter turns (T-C5) ----
//
// The rig of tests/rig_layout_review_tests.cpp section 4: two cameras that look at the raster near their principal points (CAM-A's at
// X = 620 mm, CAM-B's at X = 680 mm, both at Y = 240 mm; 10 pixels per mm; the fixture's lens, no distortion), so that a camera turned a quarter
// about its optical axis still sees the whole raster. Each body's matrix is the matrix of its side in today's placement, turned about the
// principal point by the body's count (TurnCameraAboutPrincipalPoint). Every value is a value of this test.
const std::array<a0::m2::render::Matrix3, 2> kQuarterTurnRigBySide{a0::m2::render::Matrix3{10, 0, -2520.5, 0, 10, 55.5, 0, 0, 1},
    a0::m2::render::Matrix3{10, 0, -3120.5, 0, 10, 55.5, 0, 0, 1}};

a0::m2::render::Matrix3 QuarterTurnRigMatrixOf(const m2::RigPlacement& placement, m2::RigBody body) {
    namespace render = a0::m2::render;
    const m2::RigSide side = m2::SideOf(placement, body);
    const render::CameraProjection today(render::CameraIntrinsics{10000, 10000, 3679.5, 2455.5}, render::LensDistortion{0, 0, 0, 0, 0},
        kQuarterTurnRigBySide[m2::SlotOf(side)]);
    return m2::TurnCameraAboutPrincipalPoint(today, m2::TurnsAt(placement, side)).document_to_image;
}

// `text` with the one occurrence of `from` replaced; a token that is absent or there twice fails the test, so that no edit edits nothing.
std::string ReplacedOnce(std::string text, const std::string& from, const std::string& to) {
    const auto at = text.find(from);
    Check(at != std::string::npos && text.find(from, at + 1) == std::string::npos, "a token of the synthetic profile is there once");
    text.replace(at, from.size(), to);
    return text;
}

// The rig profile of the fixture with the matrices of the quarter-turn rig in `placement` (profile 2.1.0 with B on the left when B is left).
std::string QuarterTurnRigProfile(const std::string& base, const m2::RigPlacement& placement) {
    std::string text = base;
    for (const auto body : {m2::RigBody::cam_a, m2::RigBody::cam_b}) {
        const auto m = QuarterTurnRigMatrixOf(placement, body);
        text = synthetic::detail::WithMatrix(text, static_cast<int>(m2::RegisteredIndexOf(body)), {m[0], m[1], m[2], m[3], m[4], m[5]});
    }
    if (m2::BodyAt(placement, m2::RigSide::left) == m2::RigBody::cam_b) {
        text = ReplacedOnce(text, "\"schemaVersion\": \"2.0.0\"", "\"schemaVersion\": \"2.1.0\"");
        text = ReplacedOnce(text, "\"cameraOrder\": \"CAM-A-left-CAM-B-right\"", "\"cameraOrder\": \"CAM-B-left-CAM-A-right\"");
    }
    return text;
}

// A condition calibrated in `placement` (v4 when the placement is not one of today's two), written into `folder` and read back as the reader
// gives it. It stands in for the condition that the calibration's library makes in memory for the placement (MakeProvisionalCondition, not linked
// into this test): the same rig, carried to the placement by turning each camera about its principal point.
m2::LoadedFixedCompositeConditionV3 PlacedCondition(const fs::path& folder, const std::string& profile, const m2::RigPlacement& placement) {
    auto condition = synthetic::SampleCondition(folder, profile, m2::UniformMountOrientation(placement).value_or(m2::MountOrientation::normal),
        synthetic::TallRaster());
    if (!m2::IsMountOrientationPlacement(placement)) condition.placement = placement;
    m2::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = folder / std::string(m2::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2::WriteFixedCompositeConditionV3(revisions, condition);
    auto loaded = m2::LoadActiveFixedCompositeRevisionV3(revisions, synthetic::Hash());
    Check(loaded.has_value(), "the condition of the placement is read back");
    return std::move(*loaded);
}

// The maker of the provisional condition that the reader of the condition is given: it answers with `placed` for the placement `placed` was made
// for, N's SHA-256 as the parent, and refuses as invalid any other placement.
AgentProvisionalConditionMaker ProvisionalMakerOf(std::shared_ptr<const m2::LoadedFixedCompositeConditionV3> placed, std::string profile) {
    return [placed, profile](const m2::LoadedFixedCompositeConditionV3& in_force, std::string_view, const m2::RigPlacement& placement) {
        m2::ProvisionalOutcome outcome;
        if (!(placement == m2::PlacementOfCondition(placed->condition))) {
            outcome.refusal = m2::ProvisionalRefusal::invalid;
            outcome.detail = "another placement";
            return outcome;
        }
        outcome.condition = m2::ProvisionalCondition{placed, profile, in_force.file_sha256, placed->file_sha256};
        return outcome;
    };
}

// The setup of a pair capture as the product makes it from what the screen shows: the plan of the condition drawn with the counts of the
// placement by side, the live runtime of that condition (read from the condition drawn, as the hand lane does), the frozen view and
// CaptureSetupFromFrozenView.
WpdAgentStillCaptureSetup FrozenSetupOf(const AgentCondition& condition) {
    Check(condition.Read(), "a frozen setup is made from a condition that draws");
    const auto& loaded = *condition.source.loaded_v3;
    const auto drawn = PlanFixedPreviewV3(loaded, condition.turns, 400, 267);
    Check(!drawn.skip && drawn.live, "the product draws the preview of the condition with the counts of the placement");
    LiveRegistrationRuntime::Config config;
    config.base_pose = loaded.condition.base_pose;
    config.condition_sha256 = loaded.file_sha256;
    config.mount = condition.mount;
    config.turns = condition.turns;
    LiveRegistrationRuntime runtime(std::move(config), loaded.profile.parameters);
    runtime.PublishBase(drawn);
    const auto plan = runtime.BasePlan();
    const auto frozen = runtime.BeginCapture(plan);
    Check(frozen.grant.has_value(), "the preview supplied a frozen placement");
    return wpd_agent_product_still_detail::CaptureSetupFromFrozenView(condition, plan.get(), frozen.grant);
}

// The index of the first row of `kind` in the result, or the number of rows when there is none.
std::size_t RowIndexOf(const WpdAgentV3Result& result, std::string_view kind) {
    const auto row = std::ranges::find_if(result.rows, [&](const auto& item) { return item.kind == kind; });
    return static_cast<std::size_t>(std::distance(result.rows.begin(), row));
}

// Placements [2] (A and B each turned a quarter) and [10] (B on the left turned a quarter, A turned three), with the condition made in memory for
// the placement from the calibrated one (N, today's placement). The capture is today's: A then B, each once, both originals saved under their
// aliases, no hold left. The report is v14 and says the placement, that the condition is provisional, and N's SHA-256; the result has the
// composite and says once, after the unconfirmed row, the approved sentence 3; the remake of the result is offered with the condition drawn.
// The serials of the holds are drawn at random by each session and are not compared.
void QuarterTurnCaptureSaysItIsNotCalibrated() {
    const auto& defaults = DefaultBodySettings();
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto base = synthetic::ReadText(fixture);
    Check(!base.empty(), "the synthetic rig profile fixture is available");
    const std::string sentence_3 = "校正していない並び・向きで撮りました。ずれているかもしれません";
    Check(rig_layout_text::kResultNotCalibratedRow == sentence_3, "the result row is the approved sentence 3");
    for (const std::size_t index : {std::size_t{2}, std::size_t{10}}) {
        const auto& placement = kTwelvePlacements[index];
        const std::string said = "placement [" + std::to_string(index) + "]: ";
        const auto expect = [&said](bool value, const char* what) { Check(value, (said + what).c_str()); };
        OneCameraRig rig;
        rig.Approve(defaults);
        const auto calibrated = synthetic::MakeSettings(rig.sandbox.Path() / "settings", QuarterTurnRigProfile(base, m2::RigPlacement{}),
            m2::MountOrientation::normal, synthetic::TallRaster());
        const auto& parent = calibrated.loaded.file_sha256;
        const auto placed_profile = QuarterTurnRigProfile(base, placement);
        const auto placed = std::make_shared<const m2::LoadedFixedCompositeConditionV3>(
            PlacedCondition(rig.sandbox.Path() / "placed", placed_profile, placement));
        expect(placed->file_sha256 != parent, "the condition of the placement is not N");

        const auto condition = ReadAgentCondition(calibrated.folder, synthetic::Hash(), {}, placement, ProvisionalMakerOf(placed, placed_profile));
        expect(condition.Read() && condition.rig.provisional && condition.rig.placement == placement,
            "the condition drawn is the provisional condition of the placement");
        expect(condition.sha256 == parent && condition.rig.drawing_sha256 == placed->file_sha256 &&
            condition.source.loaded_v3->file_sha256 == placed->file_sha256, "N's SHA-256 stays the condition's, and the provisional one is drawn");
        expect(condition.turns == m2::SideTurnsOf(placement), "the pictures are turned by the counts of the placement, side by side");

        const auto setup = FrozenSetupOf(condition);
        expect(setup.composite_placement && setup.composite_placement->placement == placement && setup.composite_placement->provisional &&
            setup.composite_placement->parent_condition_sha256 == parent && !setup.composite_placement->layout_record_unreadable,
            "the setup carries the placement, the provisional mark and N's SHA-256 as the parent");
        expect(setup.geometry.orientation == m2::MountOrientation::normal, "odd counts are said by side, never by one orientation");

        rig.setup = setup;
        rig.ResetCounts();
        const auto done = rig.RunPair();
        // The capture of today, whatever the placement.
        expect(rig.body[0].shutters == 1 && rig.body[1].shutters == 1 && TraceCount(rig.trace, "A:90c0") == 1 &&
            TraceCount(rig.trace, "B:90c0") == 1 && TraceIndex(rig.trace, "A:90c0") < TraceIndex(rig.trace, "B:90c0"),
            "one shutter to each body, A then B");
        expect(done.result.camera_side == WpdAgentV3CameraSide::Complete && done.may_restart && rig.HoldsEmpty() && !rig.opened[0] && !rig.opened[1],
            "the capture is complete, every session is closed and no hold is left");
        for (std::size_t i = 0; i < 2; ++i) {
            const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + rig.aliases[i] + "/original.jpg");
            expect(fs::exists(original) && synthetic::ReadBytes(original) == rig.body[i].jpeg,
                "the original saved under an alias is the bytes of the body of that alias");
        }
        // The composite and its report v14.
        expect(done.result.kind == WpdAgentV3ResultKind::Composite && done.result.images.size() == 3 && rig.verified_reviews == 1 &&
            done.result.choices == std::vector{WpdAgentV3Choice::Retake, WpdAgentV3Choice::Output},
            "the capture made a verified composite and offers it for output");
        expect(done.result.images[0].camera_alias == "CAM-A" && done.result.images[1].camera_alias == "CAM-B" &&
            done.result.images[2].role == WpdAgentV3ImageRole::Composite, "the originals stay in alias order before the composite");
        const auto report = rig.root.Path() / "pairs" / rig.last_run / "review" / "uncalibrated-review.json";
        const auto text = synthetic::ReadText(report);
        expect(text.find("\"a0.uncalibrated-still-review.v14\"") != std::string::npos &&
            text.find("\"a0.uncalibrated-still-review.v13\"") == std::string::npos, "the report is v14");
        expect(text.find("\"rigLayout\":" + m2::RigPlacementJson(placement)) != std::string::npos, "the report says the placement");
        expect(text.find("\"provisionalCondition\":true,\"parentConditionSha256\":\"" + parent + "\",\"rigLayoutRecordUnreadable\":false") !=
            std::string::npos, "the report says that the condition is provisional, with N's SHA-256 as its parent");
        expect(text.find("\"mountOrientation\"") == std::string::npos, "the report v14 says the placement in the place of the orientation");
        const auto saved = m2::LoadSavedStillReview(report);
        expect(saved.placement == m2::CompositePlacement{placement, true, parent, false}, "the reader gives back the placement the capture had");
        expect(saved.fixed_composite_registration && saved.fixed_composite_registration->condition_sha256 == placed->file_sha256,
            "the report names the provisional condition it was drawn with");
        expect(saved.camera_a_sha256 == synthetic::Sha(rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/CAM-A/original.jpg")) &&
            saved.camera_b_sha256 == synthetic::Sha(rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/CAM-B/original.jpg")),
            "the report keeps the originals in alias order");
        // The result says once, after the unconfirmed row, that the placement was not calibrated; nothing refuses the remake.
        expect(RowTexts(done.result, "uncalibratedLayout") == std::vector<std::string>{sentence_3}, "the result says sentence 3 once");
        expect(RowIndexOf(done.result, "unconfirmed") < RowIndexOf(done.result, "uncalibratedLayout"), "sentence 3 comes after the unconfirmed row");
        // #464 M-15: the row of the originals is for a result that offers the originals only; this one has a composite.
        expect(std::ranges::none_of(done.result.rows, [](const auto& row) { return row.text == rig_layout_text::kResultOriginalsAsShotDraft; }),
            "a result with a composite does not say that the originals stand as shot");
        expect(RowTexts(done.result, "remakeRefused").empty() && LineCount(rig.lines, "remake_basis refused") == 0,
            "the report agrees with the capture, so the remake is not refused");
        expect(done.remake.has_value() && done.remake->condition_sha256 == placed->file_sha256 && done.remake->run_id == rig.last_run,
            "the remake of the result is offered, with the provisional condition drawn");
    }
}

// Today's two placements: A on the left with no turn, and A on the left with both turned a half (each the placement of its condition N). The
// setup the product makes now carries the placement; with it the capture writes the report v13 that it writes with no placement in the setup
// (the capture before the placement existed), byte for byte apart from the run's own id, the same composite and the same rows; nothing says that
// the condition is not calibrated.
void TodaysPlacementsKeepTheReportV13() {
    const auto& defaults = DefaultBodySettings();
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto base = synthetic::ReadText(fixture);
    Check(!base.empty(), "the synthetic rig profile fixture is available");
    for (const bool turned : {false, true}) {
        const auto orientation = turned ? m2::MountOrientation::rotated_180 : m2::MountOrientation::normal;
        const auto placement = m2::PlacementOfMountOrientation(orientation);
        const std::string said = turned ? "both turned a half: " : "no turn: ";
        const auto expect = [&said](bool value, const char* what) { Check(value, (said + what).c_str()); };
        OneCameraRig rig;
        rig.Approve(defaults);
        const auto settings = synthetic::MakeSettings(rig.sandbox.Path() / "settings", synthetic::ProfileText(base, turned), orientation,
            synthetic::TallRaster());
        const auto condition = ReadAgentCondition(settings.folder);
        expect(condition.Read() && !condition.rig.provisional && condition.rig.placement == placement && condition.mount == orientation &&
            condition.turns == m2::SideTurnsOfMount(orientation), "the condition N is drawn in its own placement, with the counts of its orientation");
        const auto with_placement = FrozenSetupOf(condition);
        expect(with_placement.composite_placement && with_placement.composite_placement->placement == placement &&
            !with_placement.composite_placement->provisional && !with_placement.composite_placement->parent_condition_sha256 &&
            !with_placement.composite_placement->layout_record_unreadable && !m2::NeedsPlacementInReport(with_placement.composite_placement),
            "the setup carries today's placement, which the report does not need to say");
        expect(with_placement.geometry.orientation == orientation, "the orientation of the pictures is the condition's");
        auto without_placement = with_placement;
        without_placement.composite_placement.reset();

        struct Made {
            std::string run;
            std::string report;
            std::string jpeg_sha256;
            std::vector<std::string> rows;
            std::vector<std::string> images;
        };
        const auto capture_with = [&](const WpdAgentStillCaptureSetup& setup) {
            rig.setup = setup;
            rig.ResetCounts();
            // The synthetic body announces its object once and tells the checks before a shutter from the reads after it by its own count of
            // shutters: both are put back, so that the second capture of this rig meets the same body as the first.
            for (auto& camera : rig.body) {
                camera.shutters = 0;
                camera.event_sent = false;
            }
            const auto done = rig.RunPair();
            expect(rig.body[0].shutters == 1 && rig.body[1].shutters == 1 && TraceCount(rig.trace, "A:90c0") == 1 &&
                TraceCount(rig.trace, "B:90c0") == 1, "one shutter to each body in this capture");
            expect(TraceIndex(rig.trace, "A:90c0") < TraceIndex(rig.trace, "B:90c0"), "A's shutter comes before B's");
            expect(rig.HoldsEmpty(), "no hold is left");
            expect(done.result.kind == WpdAgentV3ResultKind::Composite && done.result.images.size() == 3, "the capture made a composite");
            Made made;
            made.run = rig.last_run;
            const auto report = rig.root.Path() / "pairs" / rig.last_run / "review" / "uncalibrated-review.json";
            made.report = synthetic::ReadText(report);
            made.jpeg_sha256 = m2::LoadSavedStillReview(report).jpeg_sha256;
            for (const auto& row : done.result.rows) made.rows.push_back(row.kind + "|" + row.text);
            for (const auto& image : done.result.images)
                made.images.push_back(std::to_string(static_cast<int>(image.role)) + "|" + image.camera_alias.value_or("-") + "|" + image.sha256);
            expect(RowTexts(done.result, "uncalibratedLayout").empty() && RowTexts(done.result, "remakeRefused").empty(),
                "nothing says that the condition is not calibrated, and the remake is not refused");
            return made;
        };
        const auto before = capture_with(without_placement);
        const auto now = capture_with(with_placement);
        expect(before.run != now.run, "the two captures are two runs");
        expect(now.report.find("\"a0.uncalibrated-still-review.v13\"") != std::string::npos && now.report.find("\"rigLayout\"") == std::string::npos &&
            now.report.find("\"provisionalCondition\"") == std::string::npos, "the report is v13 and says no placement");
        if (turned) expect(now.report.find("\"mountOrientation\":\"rotated-180\"") != std::string::npos, "the report v13 says the half turn");
        expect(synthetic::detail::ReplaceAll(now.report, now.run, before.run) == before.report,
            "the report with the placement in the setup is the report without it, byte for byte apart from the run id");
        expect(now.jpeg_sha256 == before.jpeg_sha256 && now.images == before.images, "the composite and the originals are the same bytes");
        expect(now.rows == before.rows, "the rows of the result are the same");
    }
}

// A placement for which no condition can be made: the cameras go on and the capture goes ahead. The originals are saved under their aliases and
// come back with the result, the shutters are sent A then B, no hold is left; no composite is made, and a retake is offered.
void UndrawablePlacementStillSavesTheOriginals() {
    const auto& defaults = DefaultBodySettings();
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto base = synthetic::ReadText(fixture);
    Check(!base.empty(), "the synthetic rig profile fixture is available");
    const auto& placement = kTwelvePlacements[8];
    OneCameraRig rig;
    rig.Approve(defaults);
    const auto calibrated = synthetic::MakeSettings(rig.sandbox.Path() / "settings", synthetic::ProfileText(base, false),
        m2::MountOrientation::normal, synthetic::TallRaster());
    const AgentProvisionalConditionMaker uncovered = [](const m2::LoadedFixedCompositeConditionV3&, std::string_view, const m2::RigPlacement&) {
        m2::ProvisionalOutcome outcome;
        outcome.refusal = m2::ProvisionalRefusal::uncovered;
        outcome.detail = "no overlap band";
        return outcome;
    };
    const auto condition = ReadAgentCondition(calibrated.folder, synthetic::Hash(), {}, placement, uncovered);
    Check(!condition.Read() && condition.code == AgentConditionCode::layout_uncovered && condition.rig.refusal == "uncovered" &&
        condition.rig.placement == placement && condition.turns == m2::SideTurnsOf(placement),
        "a placement that cannot be drawn is said, with its counts, and nothing is drawn");
    const auto setup = wpd_agent_product_still_detail::CaptureSetupFromFrozenView(condition, nullptr, std::nullopt);
    Check(setup.composite_placement && setup.composite_placement->placement == placement && !setup.selection.loaded && !setup.position &&
            setup.placement_uncovered,
        "the setup carries the placement, no condition, and that none can be made for the placement");
    rig.setup = setup;
    rig.ResetCounts();
    const auto done = rig.RunPair();
    Check(rig.body[0].shutters == 1 && rig.body[1].shutters == 1 && TraceIndex(rig.trace, "A:90c0") < TraceIndex(rig.trace, "B:90c0"),
        "a placement that cannot be drawn: one shutter to each body, A then B");
    Check(done.result.camera_side == WpdAgentV3CameraSide::Complete && done.may_restart && rig.HoldsEmpty() && !rig.opened[0] && !rig.opened[1],
        "a placement that cannot be drawn: the capture is complete, every session is closed and no hold is left");
    Check(done.result.kind == WpdAgentV3ResultKind::OriginalsOnly && done.result.images.size() == 2,
        "a placement that cannot be drawn: the result has the two originals and no composite");
    for (std::size_t i = 0; i < 2; ++i) {
        const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + rig.aliases[i] + "/original.jpg");
        const auto& image = done.result.images[i];
        Check(fs::exists(original) && synthetic::ReadBytes(original) == rig.body[i].jpeg && image.role == WpdAgentV3ImageRole::Original &&
            image.camera_alias == rig.aliases[i] && image.sha256 == synthetic::Sha(original) && image.bytes == fs::file_size(original),
            "a placement that cannot be drawn: each original is saved under its alias and named by the result with its digest and size");
    }
    Check(!fs::exists(rig.root.Path() / fs::path("pairs/" + rig.last_run + "/review/uncalibrated-review.jpg")) && !done.remake,
        "a placement that cannot be drawn: no composite is written and no remake is offered");
    Check(std::ranges::find(done.result.choices, WpdAgentV3Choice::Retake) != done.result.choices.end(),
        "a placement that cannot be drawn: a retake is offered");
    Check(LineCount(rig.lines, "stage=merge outcome=skipped reason=layout_uncovered") == 1 &&
            LineCount(rig.lines, "stage=merge outcome=skipped reason=no_condition") == 0,
        "a placement that cannot be drawn: the log says once that the placement has no condition, and not that the condition was not read");
    // #464 M-9: the rows name the placement and the calibration of the capture screen; they do not send the person to the development screen.
    const auto row_of = [&](std::string_view kind) {
        const auto found = std::ranges::find_if(done.result.rows, [&](const auto& row) { return row.kind == kind; });
        return found == done.result.rows.end() ? std::string() : found->text;
    };
    Check(row_of("result") == rig_layout_text::kResultPlacementUncoveredDraft &&
            row_of("calibrate") == rig_layout_text::kResultPlacementUncoveredNextDraft,
        "a placement that cannot be drawn: the result says that the originals are saved and what to do about the placement");
    for (const auto& row : capture_stage_text::DescribeResult(capture_stage_text::ResultReason::NoCondition))
        Check(std::ranges::none_of(done.result.rows, [&](const auto& shown) { return shown.text == row.text; }),
            "a placement that cannot be drawn: no row of the condition that could not be read is shown");
    Check(std::ranges::find(done.result.choices, WpdAgentV3Choice::Calibrate) != done.result.choices.end(),
        "a placement that cannot be drawn: the calibration is offered");
}

// The condition is read and the joined picture C is decided not to be drawn at the size of the frames (the development window's case "no picture
// by condition"): the view that the session freezes then has no drawn plan and no grant, only the size and overlap the window gives the capture.
// The setup made from it carries the condition and that geometry and no position, and the capture goes ahead as any pair capture does: one shutter
// to each body, A then B, both originals saved, no hold left, and the composite made at the geometry level that needs no confirmed position.
// A view of a read condition with neither a drawn plan nor this geometry is still refused (the safety of a frozen view is not loosened).
void CaptureGoesAheadWhenTheConditionDrawsNoPicture() {
    const auto& defaults = DefaultBodySettings();
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto base = synthetic::ReadText(fixture);
    Check(!base.empty(), "the synthetic rig profile fixture is available");
    const auto mount = m2::MountOrientation::normal;
    OneCameraRig rig;
    rig.Approve(defaults);
    const auto settings = synthetic::MakeSettings(rig.sandbox.Path() / "settings", synthetic::ProfileText(base, false), mount,
        synthetic::TallRaster());
    const auto condition = ReadAgentCondition(settings.folder);
    Check(condition.Read(), "the condition is read");

    // A read condition with no drawn plan, no grant and no geometry is refused, as before.
    bool refused = false;
    try {
        (void)wpd_agent_product_still_detail::CaptureSetupFromFrozenView(condition, nullptr, std::nullopt);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    Check(refused, "a read condition with no frozen view and no geometry of an undrawn picture has no setup");

    // The geometry that the window gives the same capture: the stored size of the reduced frames and the overlap it gives with none held.
    const AgentUndrawableGeometry geometry{400, 267, 400 * 30 / 100};
    const auto setup = wpd_agent_product_still_detail::CaptureSetupFromFrozenView(condition, nullptr, std::nullopt, geometry);
    Check(setup.selection.loaded.has_value() && !setup.position && !setup.hand_base && !setup.placement_uncovered,
        "the setup carries the condition and no position");
    Check(setup.geometry.width == 400 && setup.geometry.height == 267 && setup.geometry.overlap == 120 && setup.geometry.vertical == 0 &&
            setup.geometry.revision == 0 && setup.geometry.orientation == mount,
        "the setup takes the size and overlap of the undrawn picture, with no shift and no revision");
    Check(setup.composite_placement && setup.composite_placement->placement == condition.rig.placement,
        "the setup carries the placement of the condition as every setup does");

    rig.setup = setup;
    rig.ResetCounts();
    const auto done = rig.RunPair();
    Check(rig.body[0].shutters == 1 && rig.body[1].shutters == 1 && TraceCount(rig.trace, "A:90c0") == 1 && TraceCount(rig.trace, "B:90c0") == 1 &&
            TraceIndex(rig.trace, "A:90c0") < TraceIndex(rig.trace, "B:90c0"),
        "no picture by condition: one shutter to each body, A then B");
    Check(done.result.camera_side == WpdAgentV3CameraSide::Complete && done.may_restart && rig.HoldsEmpty() && !rig.opened[0] && !rig.opened[1],
        "no picture by condition: the capture is complete, every session is closed and no hold is left");
    for (std::size_t i = 0; i < 2; ++i) {
        const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + rig.aliases[i] + "/original.jpg");
        Check(fs::exists(original) && synthetic::ReadBytes(original) == rig.body[i].jpeg,
            "no picture by condition: each original is saved under its alias");
    }
    Check(done.result.kind == WpdAgentV3ResultKind::Composite && done.result.images.size() == 3 &&
            std::ranges::find(done.result.choices, WpdAgentV3Choice::Output) != done.result.choices.end(),
        "no picture by condition: the capture made a composite and offers it for output");
}

// #464 M-15: a result that offers its originals (no composite) and was taken with a body turned at a placement that is not today's says once
// that the originals are saved as the bodies took them. Today's placements (A on the left with no turn or both turned a half), B on the left
// with no turn and a setup without a placement say nothing more: their rows are the rows of a capture with no placement, byte for byte. The row
// changes nothing of the capture: the same shutters, A then B, and both originals.
void TurnedOriginalsSayTheyStandAsShot() {
    const auto& defaults = DefaultBodySettings();
    const std::string draft(rig_layout_text::kResultOriginalsAsShotDraft);
    const auto rows_of = [&](const std::optional<m2::CompositePlacement>& composite, const std::string& said) {
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.setup.composite_placement = composite;
        rig.ResetCounts();
        const auto done = rig.RunPair();
        Check(rig.body[0].shutters == 1 && rig.body[1].shutters == 1 && TraceIndex(rig.trace, "A:90c0") < TraceIndex(rig.trace, "B:90c0") &&
                rig.HoldsEmpty(), (said + "one shutter to each body, A then B, and no hold").c_str());
        Check(done.result.kind == WpdAgentV3ResultKind::OriginalsOnly && done.result.images.size() == 2,
            (said + "the result offers the two originals and no composite").c_str());
        std::vector<std::string> rows;
        for (const auto& row : done.result.rows) rows.push_back(row.kind + "|" + row.text);
        return rows;
    };
    const auto count_of = [&draft](const std::vector<std::string>& rows) {
        return std::ranges::count(rows, "result|" + draft);
    };
    const auto baseline = rows_of(std::nullopt, "no placement: ");
    Check(count_of(baseline) == 0, "no placement: the originals are not said to stand as shot");
    for (std::size_t index = 0; index < kTwelvePlacements.size(); ++index) {
        const auto& placement = kTwelvePlacements[index];
        const std::string said = "placement [" + std::to_string(index) + "]: ";
        m2::CompositePlacement composite;
        composite.placement = placement;
        const auto rows = rows_of(composite, said);
        const bool turned = rig_layout_text::OriginalsStandAsShot(placement);
        Check(turned == (index != 0 && index != 1 && index != 4), (said + "the placements that are turned and not today's").c_str());
        Check(count_of(rows) == (turned ? 1 : 0), (said + (turned ? "the row is said once" : "the row is not said")).c_str());
        if (index == 0 || index == 4) Check(rows == baseline, (said + "today's placement: the rows of a capture with no placement").c_str());
    }
}

// Item 8 with quarter turns: the remake draws with the placement and the provisional mark of the capture. A report of another placement of the
// twelve, the same placement without the provisional mark (or with it where the capture had none), or another parent, gives no basis, one line,
// and nothing written.
void RemakeBasisIsRefusedForAnotherQuarterTurn() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    OneCameraRig rig;
    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto profile = synthetic::ReadText(fixture);
    Check(!profile.empty(), "the synthetic rig profile fixture is available");
    const auto settings = synthetic::MakeSettings(rig.sandbox.Path() / "settings", synthetic::ProfileText(profile, false),
        m2::MountOrientation::normal, synthetic::TallRaster());
    const auto id = records::RunId::Check("run-200-902").value();
    const auto run = records::RecordRun::CreateExclusive(rig.root, id);
    const m2::StillReviewRequest parameters{};
    const WpdAgentV3Result before{};
    std::vector<std::string> lines;
    const std::function<void(std::string_view)> log = [&lines](std::string_view line) { lines.emplace_back(line); };
    const auto basis_of = [&](const std::optional<m2::CompositePlacement>& of_capture, const std::optional<m2::CompositePlacement>& of_report) {
        WpdAgentStillCaptureRequest request{id, {"CAM-A", "CAM-B"}, rig.digest, WpdAgentStillClock::now() + std::chrono::seconds{30}, {}};
        request.setup.selection.loaded = settings.loaded;
        request.setup.composite_placement = of_capture;
        auto saved = SavedReview(GateCase::under_tolerance, {});
        saved.report_sha256 = std::string(64, 'e');
        saved.fixed_composite_registration->condition_sha256 = settings.loaded.file_sha256;
        saved.placement = of_report;
        lines.clear();
        return capture_detail::RemakeBasisOf(request, run, parameters, before, saved, log);
    };
    const auto plain = [](const m2::RigPlacement& placement) {
        m2::CompositePlacement composite;
        composite.placement = placement;
        return composite;
    };
    const auto provisional = [](const m2::RigPlacement& placement, char parent) {
        m2::CompositePlacement composite;
        composite.placement = placement;
        composite.provisional = true;
        composite.parent_condition_sha256 = std::string(64, parent);
        return composite;
    };
    const auto refused_said = [&lines] { return LineCount(lines, "remake_basis refused reason=placement_differs") == 1; };
    const auto settings_before = TreeOf(settings.folder);
    const auto records_before = TreeOf(rig.root.Path());
    const std::array<std::size_t, 3> turned{2, 8, 10};
    for (const auto index : turned) {
        const auto& placement = kTwelvePlacements[index];
        const std::string said = "placement [" + std::to_string(index) + "]: ";
        Check(basis_of(provisional(placement, 'c'), provisional(placement, 'c')) && lines.empty(),
            (said + "the same placement, provisional with the same parent, in the capture and in the report: the basis is made").c_str());
        Check(basis_of(plain(placement), plain(placement)) && lines.empty(),
            (said + "the same placement calibrated in the capture and in the report: the basis is made").c_str());
        Check(!basis_of(provisional(placement, 'c'), plain(placement)) && refused_said(),
            (said + "a report that says calibrated where the capture was provisional: no basis").c_str());
        Check(!basis_of(plain(placement), provisional(placement, 'c')) && refused_said(),
            (said + "a report that says provisional where the capture was calibrated: no basis").c_str());
        Check(!basis_of(provisional(placement, 'c'), provisional(placement, 'd')) && refused_said(),
            (said + "a report of another parent condition: no basis").c_str());
        Check(!basis_of(provisional(placement, 'c'), std::nullopt) && refused_said(),
            (said + "a report that says no placement: no basis").c_str());
        for (const auto other : turned) {
            if (other == index) continue;
            Check(!basis_of(provisional(placement, 'c'), provisional(kTwelvePlacements[other], 'c')) && refused_said(),
                (said + "a report of another of the twelve placements: no basis").c_str());
        }
    }
    Check(TreeOf(settings.folder) == settings_before && TreeOf(rig.root.Path()) == records_before,
        "refusing a remake basis of a quarter turn writes nothing, neither into the settings folder nor into the records");
}

// ---- #466 H1 / H2: the preflight's unknown notices and the memory of a silent failure ----

// H2: a code that the ledger does not know and that is not on the closed list keeps the hold, and its number is in the diagnostic line
// (`notice_code`, "0x" and four hexadecimal digits). A completion left from an earlier capture, when this Agent remembers no silent failure of
// that body, is let go as before (no hold, the start of Live View is kept).
void UnclassifiedPreflightNoticeKeepsTheHoldAndALeftoverCompletionDoesNot() {
    const auto& defaults = DefaultBodySettings();
    const auto run = [](OneCameraRig& rig, int target) { return target < 0 ? rig.RunPair() : rig.RunOne(target); };
    for (const int target : {-1, 0, 1}) {
        for (const int refused : {0, 1}) {
            {
                OneCameraRig rig;
                rig.Approve(defaults);
                rig.body[refused].preflight_event = 0x4009;
                rig.body[refused].repeat_preflight_event = true;
                const auto done = run(rig, target);
                Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !rig.HoldsEmpty() && !done.may_restart,
                    "an unclassified code at the preflight keeps the hold");
                Check(LineCount(rig.lines, "stage=hold outcome=kept reason=notification_unread notice_code=0x4009") == 1U,
                    "the unclassified code is in the diagnostic line");
                Check(HasAllRows(RowsOfResult(done.result), RowsOfReason(capture_stage_text::ResultReason::HoldNotice)),
                    "the hold notice is in the result");
            }
            {
                OneCameraRig rig;
                rig.Approve(defaults);
                rig.body[refused].preflight_event = 0xc102;
                rig.body[refused].repeat_preflight_event = true;
                const auto done = run(rig, target);
                Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && rig.HoldsEmpty() && done.may_restart,
                    "a leftover completion of a body with no silent failure behind it is let go");
                Check(LineCount(rig.lines, "notice_code") == 0U, "a code of the closed list is not written as an unclassified code");
            }
        }
    }
}

// H1 (B1): after the Agent let go of a silent failure of a body, a completion notice read by the next preflight of that body keeps its mark.
// The result says, for that body, what happened and the steps of the hold, and it does not add the general notice of a hold.
void LateCompletionNoticeAfterASilentFailureKeepsTheHoldAndSaysWhat() {
    const auto& defaults = DefaultBodySettings();
    const auto run = [](OneCameraRig& rig, int target) { return target < 0 ? rig.RunPair() : rig.RunOne(target); };
    // What the Agent remembers: a capture of this process that ended with a silent failure of `silent_body` and let its mark go.
    const auto let_go_a_silent_failure = [](OneCameraRig& rig, std::size_t silent_body) {
        const auto result = RunHeldPairCapture(rig.holds, rig.Location(), rig.aliases, rig.digest, [&] {
            std::vector<CaptureHoldSignals> facts;
            for (std::size_t i = 0; i < rig.aliases.size(); ++i) {
                CaptureHoldSignals body;
                body.alias = rig.aliases[i];
                body.notification_read_complete = true;
                if (i == silent_body) body.no_photograph = CaptureNoPhotograph::no_photograph_notice;
                else body.original_published_and_verified = true;
                facts.push_back(body);
            }
            return facts;
        });
        Check(result == HeldPairCaptureResult::completed && rig.HoldsEmpty(), "the first silent failure of a body is let go");
    };
    for (const int target : {-1, 0, 1}) {
        for (const std::size_t late : {std::size_t{0}, std::size_t{1}}) {
            if (target >= 0 && target != static_cast<int>(late)) continue;
            {
                OneCameraRig rig;
                rig.Approve(defaults);
                let_go_a_silent_failure(rig, late);
                rig.body[late].preflight_event = 0xc102;
                rig.body[late].repeat_preflight_event = true;
                const auto done = run(rig, target);
                Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !rig.HoldsEmpty() && !done.may_restart,
                    "a completion notice of a watched body keeps its hold");
                const RowList expected{{"result", std::string(capture_stage_text::kQuietHoldNotSentDraft)},
                    {std::string(still_preflight_text::kRowKinds[late]),
                        capture_stage_text::DescribeQuietHoldBodyDraft(capture_stage_text::QuietHoldReason::LateNotice,
                            still_preflight_text::kBodyWords[late])}};
                Check(RowsOfResult(done.result) == expected, "the result says what happened to that body and what to do, and no general notice");
                CheckRefusalRowRules(done.result, "the rows of a kept mark");
                Check(LineCount(rig.lines, "stage=hold outcome=kept reason=late_notice_after_silent_failure") == 1U,
                    "the reason is in the diagnostic line");
            }
            {
                // The same notice of the other body (not watched) is let go.
                OneCameraRig rig;
                rig.Approve(defaults);
                let_go_a_silent_failure(rig, 1 - late);
                rig.body[late].preflight_event = 0xc102;
                rig.body[late].repeat_preflight_event = true;
                const auto done = run(rig, target);
                Check(rig.HoldsEmpty() && done.may_restart && LineCount(rig.lines, "late_notice") == 0U,
                    "a completion notice of a body that is not watched is let go");
            }
        }
    }
}

// The pieces of the above with no camera: the rows of a kept mark, the test of which holds remain, and the words of the diagnostic line.
void QuietHoldRowsAndDiagnosticWordsAreFixed() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    namespace text = capture_stage_text;
    const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
    {
        WpdAgentV3Result result;
        Check(!capture_detail::AddQuietHoldRows(result, {}, aliases, true) && result.rows.empty(), "nothing is said when no mark was kept");
        const QuietHoldOutcomes quiet{{"CAM-B", QuietHoldKept::repeated_silent_failure}};
        Check(capture_detail::AddQuietHoldRows(result, quiet, aliases, true), "a kept mark is said");
        const RowList expected{{"result", std::string(text::kQuietHoldSentDraft)},
            {std::string(still_preflight_text::kRowKinds[1]),
                text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::RepeatedSilentFailure, still_preflight_text::kBodyWords[1])}};
        Check(RowsOfResult(result) == expected, "the rows of a repeated silent failure of the right body");
        WpdAgentV3Result both;
        const QuietHoldOutcomes two{{"CAM-A", QuietHoldKept::late_notice}, {"CAM-B", QuietHoldKept::repeated_silent_failure}};
        Check(capture_detail::AddQuietHoldRows(both, two, aliases, false) && both.rows.size() == 3U &&
            both.rows[0].text == text::kQuietHoldNotSentDraft && both.rows[1].kind == still_preflight_text::kRowKinds[0] &&
            both.rows[2].kind == still_preflight_text::kRowKinds[1] && both.rows[1].text != both.rows[2].text,
            "each body has a row of its own: a headline, then one row for each kept body");
        Check(!capture_detail::AddQuietHoldRows(both, two, {"CAM-A"}, true), "a list of aliases that is not the two registered bodies says nothing");
    }
    {
        CameraHold held;
        held.alias = "CAM-B";
        held.kind = CameraHoldKind::power_cycle;
        const QuietHoldOutcomes quiet{{"CAM-B", QuietHoldKept::late_notice}};
        Check(capture_detail::OnlyQuietHoldsRemain({true, {held}}, quiet), "the only hold is the kept mark");
        CameraHold other = held;
        other.alias = "CAM-A";
        Check(!capture_detail::OnlyQuietHoldsRemain({true, {held, other}}, quiet), "a hold of another body keeps the general notice");
        CameraHold card = held;
        card.kind = CameraHoldKind::card_check;
        Check(!capture_detail::OnlyQuietHoldsRemain({true, {held, card}}, quiet), "a card check keeps the general notice");
        Check(!capture_detail::OnlyQuietHoldsRemain({false, {held}}, quiet) && !capture_detail::OnlyQuietHoldsRemain({true, {}}, quiet) &&
            !capture_detail::OnlyQuietHoldsRemain({true, {held}}, {}), "unreadable, none and no kept mark are not 'only the kept marks'");
    }
    {
        std::vector<std::string> lines;
        WpdAgentStillCaptureBoundaries io;
        io.log = [&](std::string_view line) { lines.emplace_back(line); };
        VerifiedStillPair pair;
        capture_detail::LogHoldDecision(io, pair, true, {}, true);
        Check(lines.size() == 1U && lines[0] == "capture_pair stage=hold outcome=kept reason=core_exception",
            "a capture whose core threw says so and not that notices were unread");
        lines.clear();
        pair.holds[1].unclassified_notice_code = 0x4009;
        capture_detail::LogHoldDecision(io, pair, true);
        Check(lines.size() == 1U && lines[0] == "capture_pair stage=hold outcome=kept reason=notification_unread notice_code=0x4009",
            "an unclassified code is written with its number");
        lines.clear();
        for (auto& body : pair.holds) body.notification_read_complete = true;
        capture_detail::LogHoldDecision(io, pair, true, {{"CAM-A", QuietHoldKept::late_notice}});
        capture_detail::LogHoldDecision(io, pair, true, {{"CAM-A", QuietHoldKept::repeated_silent_failure}});
        Check(lines.size() == 2U && lines[0] == "capture_pair stage=hold outcome=kept reason=late_notice_after_silent_failure" &&
            lines[1] == "capture_pair stage=hold outcome=kept reason=repeated_silent_failure", "a mark kept for what the Agent remembers says why");
    }
}

// What the Agent remembers: a capture of this process that ended with a silent failure of `silent_body` and let its mark go.
void LetGoASilentFailureOf(OneCameraRig& rig, std::size_t silent_body) {
    const auto result = RunHeldPairCapture(rig.holds, rig.Location(), rig.aliases, rig.digest, [&] {
        std::vector<CaptureHoldSignals> facts;
        for (std::size_t i = 0; i < rig.aliases.size(); ++i) {
            CaptureHoldSignals body;
            body.alias = rig.aliases[i];
            body.notification_read_complete = true;
            if (i == silent_body) body.no_photograph = CaptureNoPhotograph::no_photograph_notice;
            else body.original_published_and_verified = true;
            facts.push_back(body);
        }
        return facts;
    });
    Check(result == HeldPairCaptureResult::completed && rig.HoldsEmpty(), "the first silent failure of a body is let go");
}

// #466: a body whose shutter was acknowledged and whose photograph did not arrive, with no fact that names why a mark remains (the notices
// were read to their end: a completion notice after an out-of-focus answer, or a refusal of the readiness query that is not out of focus
// and then silence). The hold reason in the log is `no_original_unexplained` (it was `records`), the result says what reached the Agent
// for that body and the steps of the hold, and neither the sentence of an unknown cause nor the notice about unread notices is added.
// The two lines of detail say where Collect stopped and what the camera said, in the shape that the diagnostic file keeps.
void NoOriginalWithNoNamedFactSaysWhatReachedTheAgent() {
    namespace text = capture_stage_text;
    const auto& defaults = DefaultBodySettings();
    const auto word = still_preflight_text::kBodyWords[1];
    const auto expected_rows = [&](bool focus_answered) {
        return RowList{{"result", text::DescribeNoOriginalBodyDraft(focus_answered, word)},
            {"reason", text::DescribeNoOriginalStepsDraft(word, text::kBothAfButtonDraft)}};
    };
    const auto lines_have_the_shape = [](const std::vector<std::string>& lines) {
        std::size_t detail = 0;
        for (const auto& line : lines) {
            if (line.find("stage=original_detail") == std::string::npos && line.find("stage=original_notices") == std::string::npos) continue;
            ++detail;
            Check(records::IsKeptDiagnosticLine(line), "a line of detail has the shape that the diagnostic file keeps");
        }
        return detail;
    };
    const auto no_generic_sentence = [](const WpdAgentV3Result& result) {
        return !HasAllRows(RowsOfResult(result), RowsOfReason(capture_stage_text::ResultReason::HoldNotice)) &&
            !HasAllRows(RowsOfResult(result), RowsOfReason(capture_stage_text::ResultReason::NoPhotograph)) &&
            std::ranges::none_of(result.rows, [](const WpdAgentV3Row& row) { return row.kind == "holdNotice"; });
    };
    {
        // B answers "out of focus" right after the shutter and a completion notice follows: the mark stays and nothing names why.
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.body[1].out_of_focus_after_shutter = true;
        rig.body[1].use_script = true;
        rig.body[1].post_script = {{{0xc102, 0}}};
        const auto done = rig.RunPair();
        Check(rig.body[0].shutters == 1 && rig.body[1].shutters == 1 && done.result.camera_side == WpdAgentV3CameraSide::Failed &&
            !rig.HoldsEmpty() && !done.may_restart && done.result.images.size() == 1U, "the first body was saved, the second left a hold");
        Check(RowsOfResult(done.result) == expected_rows(true), "the result says that the second body answered out of focus and gives the steps");
        Check(no_generic_sentence(done.result), "neither the sentence of an unknown cause nor the notice about unread notices is said");
        Check(LineCount(rig.lines, "stage=hold outcome=kept reason=no_original_unexplained") == 1U && LineCount(rig.lines, "reason=records") == 0U,
            "the reason of the hold is in the log with its new word");
        Check(LineCount(rig.lines, "capture_pair stage=original_detail camera=CAM-B step=ready_after_shutter ready=rejected mtp=0xa002 "
                "observation=seen completion_wait=not_reached") == 1U &&
            LineCount(rig.lines, "capture_pair stage=original_notices camera=CAM-B after_c102=1") == 1U &&
            LineCount(rig.lines, "camera=CAM-A step=") == 0U && lines_have_the_shape(rig.lines) == 2U,
            "the detail of the body that saved nothing is in the log, and only that body's");
    }
    {
        // B refuses the readiness query with a response that is not out of focus, then nothing comes within the observation: the same hold, and the
        // sentence does not say that the body answered out of focus. (The observation after the failure takes its whole bound.)
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.body[1].ready_response_after_shutter = 0xa003;
        rig.body[1].use_script = true;
        const auto done = rig.RunPair();
        Check(done.result.camera_side == WpdAgentV3CameraSide::Failed && !rig.HoldsEmpty() && !done.may_restart, "a refused query leaves the hold");
        Check(RowsOfResult(done.result) == expected_rows(false), "the result says that the photograph did not arrive and gives the steps");
        Check(no_generic_sentence(done.result), "neither the sentence of an unknown cause nor the notice about unread notices is said");
        Check(LineCount(rig.lines, "stage=hold outcome=kept reason=no_original_unexplained") == 1U &&
            LineCount(rig.lines, "capture_pair stage=original_detail camera=CAM-B step=ready_after_shutter ready=rejected mtp=0xa003 "
                "observation=timeout completion_wait=not_reached") == 1U &&
            LineCount(rig.lines, "capture_pair stage=original_notices camera=CAM-B") == 1U && lines_have_the_shape(rig.lines) == 2U,
            "the response of the refused query is in the log");
    }
    for (const int target : {0, 1}) {
        // A capture of one body says it to the session: the sentence is made there, and the capture's own notice stays in its rows.
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.body[target].out_of_focus_after_shutter = true;
        rig.body[target].use_script = true;
        rig.body[target].post_script = {{{0xc102, 0}}};
        const auto done = rig.RunOne(target);
        Check(rig.body[target].shutters == 1 && rig.body[1 - target].shutters == 0 && !rig.HoldsEmpty() && !done.may_restart &&
            done.one_camera && done.one_camera->target == target && done.one_camera->end == WpdAgentOneCameraEnd::not_captured &&
            done.one_camera->no_original == WpdAgentNoOriginal::focus_answered && done.one_camera->quiet_hold == QuietHoldKept::none &&
            done.one_camera->no_photograph == CaptureNoPhotograph::none, "a one-camera capture says that the target answered out of focus");
        Check(LineCount(rig.lines, "stage=hold outcome=kept reason=no_original_unexplained") == 1U &&
            LineCount(rig.lines, std::string("capture_pair stage=original_detail camera=") + (target == 0 ? "CAM-A" : "CAM-B") +
                " step=ready_after_shutter ready=rejected mtp=0xa002") == 1U && lines_have_the_shape(rig.lines) == 2U,
            "the log says the reason and the detail of the target");
    }
}

// The rows and the lines of the above with no camera.
void NoOriginalRowsAndLinesAreFixed() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    namespace text = capture_stage_text;
    const auto& words = still_preflight_text::kBodyWords;
    const std::string both_buttons(text::kBothAfButtonDraft);
    {
        VerifiedStillPair pair;
        WpdAgentV3Result none;
        Check(!capture_detail::AddNoOriginalUnexplainedRows(none, pair) && none.rows.empty(), "no body was exposed: nothing is said");
        pair.shutter_dispatched = {true, true};
        pair.originals[0].out_of_focus_after_shutter = true;
        WpdAgentV3Result both;
        Check(capture_detail::AddNoOriginalUnexplainedRows(both, pair), "two bodies were exposed and neither saved");
        const RowList expected_both{{"result", text::DescribeNoOriginalBodyDraft(true, words[0])},
            {std::string(still_preflight_text::kRowKinds[1]), text::DescribeNoOriginalBodyDraft(false, words[1])},
            {"reason", text::DescribeNoOriginalStepsDraft(std::string(words[0]) + "と" + std::string(words[1]), text::kBothAfButtonDraft)}};
        Check(RowsOfResult(both) == expected_both, "the two bodies have a row each, and the steps name both once");
        for (const auto& row : both.rows)
            Check(row.text.size() <= kWpdAgentMaxTextBytes && IsWpdAgentV3DisplayText(row.text), "a row is a displayed sentence inside 512 bytes");
        // A body whose original was saved has no row; the steps name the other.
        pair.originals[0].published = true;
        WpdAgentV3Result second;
        Check(capture_detail::AddNoOriginalUnexplainedRows(second, pair), "the second body alone");
        const RowList expected_second{{"result", text::DescribeNoOriginalBodyDraft(false, words[1])},
            {"reason", text::DescribeNoOriginalStepsDraft(words[1], text::kBothAfButtonDraft)}};
        Check(RowsOfResult(second) == expected_second, "only the body that saved nothing is named");
        // The steps change their press for a calibration shot, and no row of them names an alias.
        text::AdaptRowsToCalibrationShotDraft(second.rows);
        Check(second.rows.back().text.ends_with(text::kPressCaptureInCalibrationDraft) &&
            second.rows.back().text.find("［撮影］") == std::string::npos, "the press of a calibration shot is the one that the adapter gives");
        pair.originals[1].published = true;
        WpdAgentV3Result nothing_left;
        Check(!capture_detail::AddNoOriginalUnexplainedRows(nothing_left, pair) && nothing_left.rows.empty(), "both saved: nothing is said");
    }
    {
        // The reason of the hold when no fact names one.
        std::vector<std::string> lines;
        WpdAgentStillCaptureBoundaries io;
        io.log = [&](std::string_view line) { lines.emplace_back(line); };
        VerifiedStillPair pair;
        for (auto& body : pair.holds) body.notification_read_complete = true;
        Check(capture_detail::HoldKeptReason(pair, {}) == capture_detail::kHoldReasonNoOriginalUnexplained &&
            capture_detail::kHoldReasonNoOriginalUnexplained == "no_original_unexplained", "no fact: the reason is the new word");
        capture_detail::LogHoldDecision(io, pair, true);
        Check(lines == std::vector<std::string>{"capture_pair stage=hold outcome=kept reason=no_original_unexplained"} &&
            records::IsKeptDiagnosticLine(lines[0]), "the log line of that reason has the shape that the diagnostic file keeps");
        pair.holds[0].notification_read_complete = false;
        Check(capture_detail::HoldKeptReason(pair, {}) == "notification_unread", "an unread notice is still named first");
    }
    {
        // The two lines for a body, with every part filled, and for the parts that are empty.
        WpdStillCaptureObservation observation;
        observation.collect_step = WpdStillCollectStep::ImageWait;
        observation.ready_refusal = {WpdStillReadyRefusalKind::MtpRejected, 0xa002};
        observation.collect_rejected_code = 0x4004;
        observation.failure.result = WpdStillFailureObservationResult::ReadFailed;
        observation.failure.rejected_code = 0xc10c;
        observation.completion_wait = WpdStillCompletionWaitResult::AlreadySeen;
        const std::vector<WpdStillEvent> read{{0x4004, 0}, {0xc102, 0}, {0xc101, 5}, {0xc102, 0}};
        observation.collect_codes.Add(read);
        const std::vector<WpdStillEvent> after{{0xc102, 0}};
        observation.failure.codes.Add(after);
        const auto detail = capture_detail::DescribeOriginalDetailLine("CAM-B", observation);
        const auto notices = capture_detail::DescribeOriginalNoticesLine("CAM-B", observation);
        Check(detail == "capture_pair stage=original_detail camera=CAM-B step=image_wait ready=rejected mtp=0xa002 observation=read_failed "
                "completion_wait=already_seen", "the line of detail changed");
        Check(notices == "capture_pair stage=original_notices camera=CAM-B refused_4004=1 after_refused_c10c=1 read_4004=1 read_c101=1 "
                "read_c102=2 after_c102=1", "the line of notices changed");
        Check(records::IsKeptDiagnosticLine(detail) && records::IsKeptDiagnosticLine(notices), "both lines have the shape that the file keeps");
        observation = {};
        observation.collect_step = WpdStillCollectStep::NotStarted;
        observation.ready_refusal = {WpdStillReadyRefusalKind::Transport, 0};
        const auto empty_detail = capture_detail::DescribeOriginalDetailLine("CAM-A", observation);
        Check(empty_detail == "capture_pair stage=original_detail camera=CAM-A step=not_started ready=transport mtp=none observation=not_run "
                "completion_wait=not_reached" && capture_detail::DescribeOriginalNoticesLine("CAM-A", observation) ==
                "capture_pair stage=original_notices camera=CAM-A" && records::IsKeptDiagnosticLine(empty_detail),
            "the lines of an observation that saw nothing");
        // More codes than the line has room for: the line is cut, says so, and keeps the shape, whatever the codes and the counts.
        std::vector<WpdStillEvent> many;
        for (std::uint16_t code = 0x4001; code < 0x4001 + 40; ++code) many.push_back({code, 0});
        for (std::uint16_t code = 0xc101; code < 0xc101 + 40; ++code) many.push_back({code, 0});
        WpdStillCaptureObservation crowded;
        crowded.collect_rejected_code = 0xc10c;
        crowded.failure.rejected_code = 0xc10c;
        for (int i = 0; i < 1500; ++i) crowded.collect_codes.Add(many);
        crowded.failure.codes.Add(many);
        const auto cut = capture_detail::DescribeOriginalNoticesLine("CAM-B", crowded);
        Check(cut.size() <= records::kDiagnosticLineMaxChars && cut.ends_with(" more=1") && records::IsKeptDiagnosticLine(cut) &&
            cut.find("refused_c10c=1") != std::string::npos && cut.find("after_refused_c10c=1") != std::string::npos &&
            cut.find("=999") != std::string::npos, "a crowded line is cut to its room, keeps the refused codes and caps a count");
    }
}

// #466 (M3): a result with the row of one body's kept mark still says the refusal of the other body, and no body has two rows.
void KeptMarkOfOneBodyKeepsTheRefusalOfTheOther() {
    namespace text = capture_stage_text;
    const auto& defaults = DefaultBodySettings();
    const std::string live = "ライブビューが止まり切っていませんでした。カメラ本体でライブビューが入っていないか確かめ、入っていれば止めてから、もう一度［撮影］を押してください";
    for (const int target : {-1, 0, 1}) {
        for (const std::size_t quiet : {std::size_t{0}, std::size_t{1}}) {
            const std::size_t refused = 1 - quiet;
            // A one-camera capture of the body that refused: the other body's own state is set aside, but its notice still keeps its mark.
            if (target >= 0 && target != static_cast<int>(refused)) continue;
            OneCameraRig rig;
            rig.Approve(defaults);
            LetGoASilentFailureOf(rig, quiet);
            rig.body[quiet].preflight_event = 0xc102;
            rig.body[quiet].repeat_preflight_event = true;
            rig.body[refused].live_on = true;
            const auto done = target < 0 ? rig.RunPair() : rig.RunOne(target);
            Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent && !done.may_restart,
                "a capture that stopped at its checks with a kept mark sent no shutter");
            const RowList expected{{"result", std::string(text::kQuietHoldNotSentDraft)},
                {std::string(still_preflight_text::kRowKinds[quiet]),
                    text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::LateNotice, still_preflight_text::kBodyWords[quiet])},
                {std::string(still_preflight_text::kRowKinds[refused]), std::string(still_preflight_text::kBodyWords[refused]) + "：" + live}};
            Check(RowsOfResult(done.result) == expected,
                "the kept mark of one body and the refusal of the other body are both said, one row for each body");
            CheckRefusalRowRules(done.result, "the rows of a kept mark beside a refusal");
        }
    }
    // The pieces: a body that has a row of its own is left out, the other body is not.
    {
        namespace capture_detail = wpd_agent_still_capture_detail;
        const auto id = records::RunId::Check("run-200-1").value();
        VerifiedStillPair pair;
        for (std::size_t i = 0; i < 2; ++i) {
            pair.preflight_checked[i] = true;
            pair.preflight[i].kind = StillPreflightKind::LiveViewOn;
            pair.preflight[i].closed = true;
            pair.preflight[i].ready = false;
        }
        const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
        const QuietHoldOutcomes quiet{{"CAM-A", QuietHoldKept::late_notice}};
        Check(capture_detail::QuietRowBodies(quiet, aliases) == std::array<bool, 2>{true, false}, "the body of a kept mark is covered");
        auto result = capture_detail::EmptyResult(id, text::ResultReason::StoppedBeforeCapture);
        const auto before = result.rows.size();
        capture_detail::AddCheckRefusalRows(result, pair, text::ResultReason::StoppedBeforeCapture, std::nullopt,
            capture_detail::QuietRowBodies(quiet, aliases));
        Check(result.rows.size() == before + 1U && result.rows.back().kind == "refusalRight", "only the other body's refusal is added");
    }
}

// #466 (M4): the words of a one-camera capture's own rows follow the placement of the frozen view. With CAM-B on the left, a refusal or a kept
// mark of CAM-B says "left", and the focus button named is the left one. The commands, their order and the holds are those of today's placement.
void OneCameraRowsFollowThePlacement() {
    namespace text = capture_stage_text;
    const auto& defaults = DefaultBodySettings();
    const auto swapped = m2::SwapSides(m2::RigPlacement{});
    const std::string focus_left = "ピントが合っていないと本体が答えました。［左AF］でピントを合わせてから、もう一度［撮影］を押してください";
    const std::string focus_right = "ピントが合っていないと本体が答えました。［右AF］でピントを合わせてから、もう一度［撮影］を押してください";
    {
        // CAM-B on the left: its refusal is the left row.
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.body[1].out_of_focus_before_shutter = true;
        const auto done = rig.RunOne(1, WpdAgentCapturePurpose::one_camera, swapped);
        Check(rig.Shutters() == 0 && done.result.camera_side == WpdAgentV3CameraSide::NotSent, "no shutter");
        Check(RowsOfResult(done.result) == ExpectedStoppedRows(rig, text::ResultReason::StoppedBeforeCapture,
            RowList{{"refusalLeft", "左のカメラ：" + focus_left}}), "CAM-B on the left: its refusal says the left camera and the left button");
        CheckRefusalRowRules(done.result, "a refusal of the body on the left after a swap");
    }
    {
        // The same refusal with today's placement, as a control: the right camera.
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.body[1].out_of_focus_before_shutter = true;
        const auto done = rig.RunOne(1);
        Check(RowsOfResult(done.result) == ExpectedStoppedRows(rig, text::ResultReason::StoppedBeforeCapture,
            RowList{{"refusalRight", "右のカメラ：" + focus_right}}), "today's placement: the refusal of CAM-B says the right camera");
    }
    {
        // CAM-A on the right after the swap.
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.body[0].out_of_focus_before_shutter = true;
        const auto done = rig.RunOne(0, WpdAgentCapturePurpose::one_camera, swapped);
        Check(RowsOfResult(done.result) == ExpectedStoppedRows(rig, text::ResultReason::StoppedBeforeCapture,
            RowList{{"refusalRight", "右のカメラ：" + focus_right}}), "CAM-A on the right: its refusal says the right camera and the right button");
    }
    {
        // The row of a mark kept for what the Agent remembers: CAM-B, on the left, got a late notice after a silent failure.
        OneCameraRig rig;
        rig.Approve(defaults);
        LetGoASilentFailureOf(rig, 1);
        rig.body[1].preflight_event = 0xc102;
        rig.body[1].repeat_preflight_event = true;
        const auto done = rig.RunOne(1, WpdAgentCapturePurpose::one_camera, swapped);
        const RowList expected{{"result", std::string(text::kQuietHoldNotSentDraft)},
            {"refusalLeft", text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::LateNotice, "左のカメラ")}};
        Check(rig.Shutters() == 0 && !rig.HoldsEmpty() && RowsOfResult(done.result) == expected,
            "CAM-B on the left: the kept mark is said for the left camera");
        CheckRefusalRowRules(done.result, "a kept mark of the body on the left after a swap");
    }
}

// #426 (ADR-0044): a capture that sends through the sessions that Live View lent to it.
//
// The capture core does not know who opened a session: its port says it (WpdAgentStillPort::borrowed). The channels of a borrowed port
// expect Live View on, and the capture says the end of its camera transaction to its host (io.transaction_ended), which gives the
// sessions back. Everything else is the capture of before: the same commands in the same order, the same holds, the same originals, the
// same rows and the same records. The scenes below run the two ways on the same scripted bodies and hold them equal. No camera, no
// device and no Live View is used: a body is the scripted one of wpd_still_fake.hpp, whose Live View state is a flag.

// Makes the bodies of a rig the bodies of a capture with Live View open: Live View is on in both, and every port that the capture asks for
// says that its session was lent. The rig is left as it is otherwise, so what differs between the two ways is the word of the port alone.
void LendSessions(OneCameraRig& rig) {
    for (auto& body : rig.body) body.live_on = true;
    rig.io.open = [open = rig.io.open](std::string_view alias, ProductCaptureSession phase) {
        auto port = open(alias, phase);
        port.borrowed = true;
        return port;
    };
}

// What one capture of a rig left behind, and what its host saw at the moment the end of the camera transaction was said.
struct WayOutcome {
    WpdAgentV3CameraSide side{WpdAgentV3CameraSide::NotSent};
    WpdAgentV3ResultKind kind{WpdAgentV3ResultKind::None};
    std::vector<WpdAgentV3Choice> choices;
    RowList rows;
    std::vector<std::string> images;                        // the role, the alias, the digest and the size of each image, as one word
    std::optional<BodySettings> settings;
    bool may_restart{}, shot_without_approval{};
    std::vector<std::string> trace, lines, loan_lines, files;
    std::array<std::vector<unsigned char>, 2> originals;    // the bytes of the saved original of each body; empty when none was saved
    std::array<int, 2> shutters{};
    std::array<std::array<unsigned, 2>, 2> opens{};
    std::array<unsigned, 2> closed{};
    bool holds_empty{}, sessions_closed{};
    // At the end of the camera transaction.
    unsigned ends{};
    std::size_t commands_at_end{}, lines_at_end{};
    bool holds_empty_at_end{}, sessions_closed_at_end{}, control_seen_at_end{}, said_at_end{};
    std::array<std::uint8_t, 2> live_seen_at_end{kWpdAgentLiveSeenNotRead, kWpdAgentLiveSeenNotRead};
    std::vector<bool> said_at_line;                         // for each line of the log, whether the control already said the end
};

// The names of every folder and file under `folder`, relative to it, in order.
std::vector<std::string> NamesUnder(const fs::path& folder) {
    std::vector<std::string> names;
    if (!fs::exists(folder)) return names;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) names.push_back(fs::relative(entry.path(), folder).generic_string());
    std::ranges::sort(names);
    return names;
}

// Runs one capture of the rig as it was arranged (target -1: the pair; `present`: a one-camera capture of a registration of which only
// those bodies were found) and collects what it left. `end_throws`: the host's boundary for the end of the transaction fails.
WayOutcome RunWay(OneCameraRig& rig, int target, std::optional<std::array<bool, 2>> present = std::nullopt, bool end_throws = false) {
    WayOutcome seen;
    rig.ResetCounts();
    rig.io.transaction_ended = [&] {
        ++seen.ends;
        seen.commands_at_end = rig.trace.size();
        seen.lines_at_end = rig.lines.size();
        seen.holds_empty_at_end = rig.HoldsEmpty();
        seen.sessions_closed_at_end = !rig.opened[0] && !rig.opened[1];
        if (rig.running_control) {
            seen.control_seen_at_end = true;
            seen.said_at_end = rig.running_control->transaction_ended.load();
            for (std::size_t i = 0; i < seen.live_seen_at_end.size(); ++i) seen.live_seen_at_end[i] = rig.running_control->live_seen[i].load();
        }
        if (end_throws) throw std::runtime_error("synthetic failure of the host at the end of the transaction");
    };
    rig.on_line = [&](std::string_view) {
        seen.said_at_line.push_back(rig.running_control && rig.running_control->transaction_ended.load());
    };
    const auto done = target < 0 ? rig.RunPair() : present ? rig.RunOnePresent(target, *present) : rig.RunOne(target);
    rig.io.transaction_ended = nullptr;
    rig.on_line = nullptr;

    seen.side = done.result.camera_side;
    seen.kind = done.result.kind;
    seen.choices = done.result.choices;
    seen.rows = RowsOfResult(done.result);
    for (const auto& image : done.result.images) {
        seen.images.push_back(std::to_string(static_cast<int>(image.role)) + "/" + image.camera_alias.value_or("-") + "/" + image.sha256 +
            "/" + std::to_string(image.bytes));
    }
    if (done.settings) seen.settings = done.settings->bodies;
    seen.may_restart = done.may_restart;
    seen.shot_without_approval = done.shot_without_approval;
    seen.trace = rig.trace;
    for (const auto& line : rig.lines) (line.find("stage=live_loan") != std::string::npos ? seen.loan_lines : seen.lines).push_back(line);
    // The lines about lent sessions, as this capture wrote them (not copies of them), have the shape and the head that the diagnostic
    // file keeps: a line that the file would refuse is found here and not on the machine.
    for (const auto& line : seen.loan_lines) {
        Check(records::IsDiagnosticLine(line) && records::IsKeptDiagnosticLine(line),
            "a line of a capture with lent sessions has the shape that the diagnostic file keeps");
    }
    seen.files = NamesUnder(rig.root.Path() / "pairs" / rig.last_run);
    for (std::size_t i = 0; i < seen.originals.size(); ++i) {
        const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + rig.aliases[i] + "/original.jpg");
        if (fs::exists(original)) seen.originals[i] = synthetic::ReadBytes(original);
        seen.shutters[i] = rig.body[i].shutters;
    }
    seen.opens = rig.opens;
    seen.closed = rig.closed;
    seen.holds_empty = rig.HoldsEmpty();
    seen.sessions_closed = !rig.opened[0] && !rig.opened[1];
    return seen;
}

// The file that the transfer of a body writes in a run (#469).
fs::path TransferCopyOf(const OneCameraRig& rig, const std::string& run, std::size_t body) {
    return rig.root.Path() / "pairs" / run / "transport" / (rig.aliases[body] + ".jpg.partial");
}

// The lines about the copies that a log holds, in order. Each has the shape and the head that the diagnostic file keeps.
std::vector<std::string> TransferLines(const std::vector<std::string>& lines) {
    std::vector<std::string> found;
    for (const auto& line : lines) {
        if (line.find("stage=transfer") == std::string::npos) continue;
        Check(records::IsDiagnosticLine(line) && records::IsKeptDiagnosticLine(line), "a line about a copy has the shape that the diagnostic file keeps");
        found.push_back(line);
    }
    return found;
}

// #469: a saved photograph is on the disk once. The copy that its transfer wrote goes after the camera transaction, for a pair, for one
// camera and for the shots of a calibration.
void SavedPhotographIsOnTheDiskOnce() {
    const auto& defaults = DefaultBodySettings();
    const auto removed = [](const std::string& alias) { return "capture_pair stage=transfer camera=" + alias + " outcome=removed"; };
    const auto check_run = [&](OneCameraRig& rig, const WpdAgentStillCaptureCompletion& done, std::array<bool, 2> exposed, const char* what) {
        Check(done.result.camera_side == WpdAgentV3CameraSide::Complete && rig.HoldsEmpty(), what);
        std::vector<std::string> expected;
        for (std::size_t i = 0; i < 2; ++i) {
            if (!exposed[i]) continue;
            const auto original = rig.root.Path() / "pairs" / rig.last_run / "capture" / rig.aliases[i] / "original.jpg";
            Check(synthetic::ReadBytes(original) == rig.body[i].jpeg && !fs::exists(TransferCopyOf(rig, rig.last_run, i)), what);
            expected.push_back(removed(rig.aliases[i]));
        }
        Check(fs::is_directory(rig.root.Path() / "pairs" / rig.last_run / "transport"), "the folder of the copies stays");
        Check(TransferLines(rig.lines) == expected, "the log says once for each exposed body that its copy was removed");
    };
    for (const int target : {-1, 0, 1}) {
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.ResetCounts();
        // While the camera transaction runs, and when its end is said, the copies are there.
        bool there_at_end = false;
        rig.io.transaction_ended = [&] {
            there_at_end = (target == 1 || fs::exists(TransferCopyOf(rig, rig.last_run, 0))) &&
                (target == 0 || fs::exists(TransferCopyOf(rig, rig.last_run, 1)));
        };
        const auto done = target < 0 ? rig.RunPair() : rig.RunOne(target);
        Check(there_at_end, "no copy goes before the end of the camera transaction");
        Check(done.may_restart, "a saved capture lets Live View start again");
        check_run(rig, done, {target != 1, target != 0}, target < 0 ? "a saved pair" : "a saved photograph of one camera");
    }
    for (const auto purpose : {WpdAgentCapturePurpose::calibration_mat, WpdAgentCapturePurpose::calibration_drawing,
             WpdAgentCapturePurpose::calibration_decided}) {
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.ResetCounts();
        const auto done = rig.RunPair(purpose);
        check_run(rig, done, {true, true}, "a saved shot of a calibration");
        Check(done.calibration && done.calibration->end == WpdAgentCalibrationShotEnd::complete, "the calibration goes on with the shot");
    }
}

// #469: a body with no verified original keeps its copy byte for byte, whatever happened to the other body, and what comes of a copy
// changes nothing of the capture.
void TransferCopyStaysWithoutAVerifiedOriginal() {
    const auto& defaults = DefaultBodySettings();
    // One body's photograph is saved and the other's is not: the import did not end, or the bytes are no photograph.
    const std::vector<unsigned char> no_photograph{0xff, 0xd8, 1, 2, 3, 4, 5, 6, 0xff, 0xd9};
    for (const bool bad_bytes : {false, true}) {
        for (const std::size_t failed : {0U, 1U}) {
            const std::size_t saved = 1 - failed;
            OneCameraRig rig;
            rig.Approve(defaults);
            rig.ResetCounts();
            if (bad_bytes) rig.body[failed].jpeg = no_photograph;
            else rig.body[failed].reject_object_end = true;
            const auto done = rig.RunPair();
            Check(done.result.camera_side == WpdAgentV3CameraSide::Failed && done.result.images.size() == 1 &&
                done.result.images.front().camera_alias == rig.aliases[saved], "one photograph of the pair was saved");
            Check(!fs::exists(TransferCopyOf(rig, rig.last_run, saved)), "the copy of the saved photograph goes");
            Check(synthetic::ReadBytes(TransferCopyOf(rig, rig.last_run, failed)) == rig.body[failed].jpeg,
                "what arrived from the body with no original stays, byte for byte");
            Check(TransferLines(rig.lines) == std::vector<std::string>{
                "capture_pair stage=transfer camera=" + rig.aliases[saved] + " outcome=removed"},
                "nothing is said about the copy of a body with no original");
        }
    }
    // A copy that something else holds open: it stays, and the capture ends as if it had gone.
    {
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.ResetCounts();
        std::ifstream reader;
        rig.io.transaction_ended = [&] { reader.open(TransferCopyOf(rig, rig.last_run, 0), std::ios::binary); };
        const auto done = rig.RunPair();
        Check(reader.is_open(), "the copy was open while the capture ended");
        reader.close();
        Check(done.result.camera_side == WpdAgentV3CameraSide::Complete && done.may_restart && done.result.images.size() >= 2 && rig.HoldsEmpty(),
            "a copy that cannot be taken away changes neither the result, the marks nor the restart");
        Check(synthetic::ReadBytes(TransferCopyOf(rig, rig.last_run, 0)) == rig.body[0].jpeg && !fs::exists(TransferCopyOf(rig, rig.last_run, 1)),
            "the held copy stays and the other one goes");
        Check(TransferLines(rig.lines) == std::vector<std::string>{
            "capture_pair stage=transfer camera=CAM-A outcome=kept reason=remove_failed", "capture_pair stage=transfer camera=CAM-B outcome=removed"},
            "the log says which copy stayed and why");
    }
    // A stop was asked for after the photograph was published: nothing is tidied any more.
    {
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.ResetCounts();
        rig.on_close = [&rig](std::size_t index) {
            if (index == 0 && rig.closed[index] == 2 && rig.running_control) rig.running_control->stop_requested.store(true);
        };
        (void)rig.RunOne(0);
        Check(synthetic::ReadBytes(TransferCopyOf(rig, rig.last_run, 0)) == rig.body[0].jpeg, "a copy stays once a stop was asked for");
        Check(TransferLines(rig.lines) == std::vector<std::string>{"capture_pair stage=transfer camera=CAM-A outcome=kept reason=ending"},
            "the log says that the capture was ending");
    }
}

// #469: the step by itself, with the facts of a capture written out: the deadline, the end of the session, a body that was not published and
// an original that is no longer the recorded one.
void TransferCopyStaysPastTheDeadlineAndAtTheEnd() {
    using wpd_agent_still_capture_detail::RetireTransportCopies;
    OneCameraRig rig;
    rig.ResetCounts();
    struct Scene {
        records::RecordRun run;
        VerifiedStillPair pair;
    };
    const auto make = [&] {
        rig.last_run = rig.NextRun();
        Scene scene{records::RecordRun::CreateExclusive(rig.root, records::RunId::Check(rig.last_run).value()), {}};
        records::CreateRunPart(scene.run, records::RunPart::transport);
        for (std::size_t i = 0; i < 2; ++i) {
            const auto alias = records::SafeName::Check(rig.aliases[i]).value();
            const auto& jpeg = rig.body[i].jpeg;
            records::WriteRunFileExclusive(scene.run, records::RunPart::transport, std::nullopt, alias, records::FileSuffix::jpg_partial, jpeg);
            const auto kept = records::PersistOriginalExactlyOne(scene.run, alias, {records::CaptureCandidate{jpeg}},
                WpdAgentStillClock::now() + std::chrono::seconds{30}, {});
            Check(kept.success, "the synthetic original is saved");
            auto& original = scene.pair.originals[i];
            original.success = original.published = true;
            original.bytes = kept.bytes;
            original.sha256 = kept.sha256;
        }
        rig.lines.clear();
        return scene;
    };
    const auto retire = [&](const Scene& scene, std::chrono::seconds left, const WpdAgentStillCaptureControl& control) {
        const WpdAgentStillCaptureRequest request{records::RunId::Check(rig.last_run).value(), {"CAM-A", "CAM-B"}, rig.digest,
            WpdAgentStillClock::now() + left, rig.setup};
        RetireTransportCopies(request, scene.run, scene.pair, rig.io, control);
    };
    const auto there = [&](std::size_t i) { return fs::exists(TransferCopyOf(rig, rig.last_run, i)); };
    const auto line = [](const std::string& alias, const std::string& end) { return "capture_pair stage=transfer camera=" + alias + " outcome=" + end; };
    using Lines = std::vector<std::string>;
    {
        const auto scene = make();
        WpdAgentStillCaptureControl control;
        retire(scene, std::chrono::seconds{-1}, control);
        Check(there(0) && there(1) && TransferLines(rig.lines) == Lines{line("CAM-A", "kept reason=deadline"), line("CAM-B", "kept reason=deadline")},
            "past the deadline both copies stay");
        // The same run within the deadline: both go. A further call finds nothing and says nothing.
        rig.lines.clear();
        retire(scene, std::chrono::seconds{30}, control);
        Check(!there(0) && !there(1) && TransferLines(rig.lines) == Lines{line("CAM-A", "removed"), line("CAM-B", "removed")}, "within it both go");
        rig.lines.clear();
        retire(scene, std::chrono::seconds{30}, control);
        Check(rig.lines.empty(), "a copy that is not there is not spoken of");
    }
    {
        const auto scene = make();
        WpdAgentStillCaptureControl control;
        control.ending.store(true);
        retire(scene, std::chrono::seconds{30}, control);
        Check(there(0) && there(1) && TransferLines(rig.lines) == Lines{line("CAM-A", "kept reason=ending"), line("CAM-B", "kept reason=ending")},
            "a session that ends leaves both copies");
    }
    {
        auto scene = make();
        scene.pair.originals[0].published = false;
        scene.pair.originals[1].sha256 = std::string(64, '0');
        WpdAgentStillCaptureControl control;
        retire(scene, std::chrono::seconds{30}, control);
        Check(there(0) && there(1) && TransferLines(rig.lines) == Lines{line("CAM-B", "kept reason=original_differs")},
            "a body that was not published is not looked at, and an original that is not the recorded one keeps its copy");
    }
    // The copy of one body holds other bytes of the same length, and the original of the other body is no longer there: each copy stays, as
    // it is, and the log says which is which.
    {
        const auto scene = make();
        auto other = rig.body[0].jpeg;
        other.back() = static_cast<decltype(other)::value_type>(other.back() ^ 0x5a);
        {
            std::ofstream copy(TransferCopyOf(rig, rig.last_run, 0), std::ios::binary | std::ios::trunc);
            copy.write(reinterpret_cast<const char*>(other.data()), static_cast<std::streamsize>(other.size()));
            copy.flush();
            Check(copy.good(), "the copy of the test is written again with other bytes");
        }
        const auto original = rig.root.Path() / fs::path("pairs/" + rig.last_run + "/capture/" + rig.aliases[1] + "/original.jpg");
        fs::rename(original, original.parent_path() / "moved-away.jpg");
        WpdAgentStillCaptureControl control;
        retire(scene, std::chrono::seconds{30}, control);
        Check(synthetic::ReadBytes(TransferCopyOf(rig, rig.last_run, 0)) == other && synthetic::ReadBytes(TransferCopyOf(rig, rig.last_run, 1)) == rig.body[1].jpeg,
            "a copy with other bytes and a copy whose original is gone both stay, byte for byte");
        Check(TransferLines(rig.lines) == Lines{line("CAM-A", "kept reason=transfer_differs"), line("CAM-B", "kept reason=original_missing")},
            "the log says for each copy why it stayed");
    }
}

// T3: the census of what a capture hands to the transport of the bodies. Every entry of the trace is one operation, "<tag>:<opcode>" with
// its first argument when it has one. A capture sends the readiness question (0x90c8), the read of the notices (0x90c7), the read of a
// property of the capture table (0x1015), the shutter (0x90c0 with the argument 0xffffffff, once for each body in `exposed` and never
// for another) and the description and the read of the image (0x1008, 0x1009). It never sends the auto focus (0x90c1), a focus drive
// (0x9204), the focus frame (0x9205), the start or the end of Live View (0x9201, 0x9202), a frame of Live View (0x9203), a write of a
// property (0x1016), 0x9207, 0x90cb or 0x90c2. The scripted body refuses every operation it does not know, so a trace that ends is
// already within the first list; the second list is said again here so that it is read where the capture with Live View open is held.
void CheckCaptureCensus(const std::vector<std::string>& trace, std::array<bool, 2> exposed, const std::string& said) {
    const auto check = [&](bool value, const char* what) { Check(value, (said + what).c_str()); };
    check(!trace.empty() && OnlyAllowedCommands(trace), "only the commands of the check, the shot and the import are sent");
    for (const auto& entry : trace) {
        check(entry.size() >= 6 && (entry[0] == 'A' || entry[0] == 'B') && entry[1] == ':', "an entry of the trace names its body and its operation");
        const auto operation = entry.substr(2, 4);
        if (operation == "1015") {
            check(entry.size() == 16 && entry[6] == '(' && entry.back() == ')', "a property read names its property");
            const auto code = static_cast<std::uint32_t>(std::stoul(entry.substr(7, 8), nullptr, 16));
            check(FindProductCaptureProperty(code) != nullptr, "only the properties of the capture table are read");
        }
        if (operation == "90c0") check(entry.substr(6) == "(ffffffff)", "the shutter is sent in its one form");
    }
    for (const char* forbidden : {"90c1", "9204", "9205", "9201", "9202", "9203", "1016", "9207", "90cb", "90c2"}) {
        check(TraceCount(trace, std::string("A:") + forbidden) == 0 && TraceCount(trace, std::string("B:") + forbidden) == 0,
            "no focus, no drive, no focus frame, no start or end of Live View, no frame and no write is sent");
    }
    for (std::size_t i = 0; i < exposed.size(); ++i) {
        const std::string tag(1, i == 0 ? 'A' : 'B');
        check(TraceCount(trace, tag + ":90c0") == (exposed[i] ? 1U : 0U) && TraceCount(trace, tag + ":90c0(ffffffff)") == (exposed[i] ? 1U : 0U),
            "one shutter for each body that is exposed and none for another");
        check(TraceCount(trace, tag + ":1009") == (exposed[i] ? 1U : 0U) && (TraceCount(trace, tag + ":1008") != 0) == exposed[i],
            "the image of each exposed body is described and read once, and no other body is asked for one");
    }
}

// The lines that a capture on borrowed sessions adds to its log, in order of their words: the Live View state that each channel read at
// the check and at the recheck, and for each exposed body whether it answered "out of focus" after the shutter.
std::vector<std::string> ExpectedLoanLines(int target, std::array<bool, 2> checked = {true, true}) {
    std::vector<std::string> lines;
    for (std::size_t i = 0; i < 2; ++i) {
        const std::string alias = i == 0 ? "CAM-A" : "CAM-B";
        const bool exposed = target < 0 || static_cast<std::size_t>(target) == i;
        if (checked[i]) lines.push_back("capture_pair stage=live_loan step=check camera=" + alias + " live_seen=1 ready_a002=0");
        if (exposed) lines.push_back("capture_pair stage=live_loan step=recheck camera=" + alias + " live_seen=1 ready_a002=0");
        if (exposed) lines.push_back("capture_pair stage=live_loan step=collect camera=" + alias + " focus_answer=0");
    }
    std::ranges::sort(lines);
    return lines;
}

// T3, T5 and the boundary of the end of the transaction: the same scripted bodies and the same approved settings, shot once with sessions
// of the capture's own (Live View off, as before) and once with lent sessions (Live View on), as a pair and as one camera of either side.
void BorrowedSessionsGiveTheCaptureOfBefore() {
    const auto& defaults = DefaultBodySettings();
    for (const int target : {-1, 0, 1}) {
        const std::string said = target < 0 ? "pair: " : target == 0 ? "one camera, CAM-A: " : "one camera, CAM-B: ";
        const auto check = [&](bool value, const char* what) { Check(value, (said + what).c_str()); };
        const std::array<bool, 2> exposed{target != 1, target != 0};
        WayOutcome own, lent;
        std::array<std::vector<unsigned char>, 2> jpeg;
        {
            OneCameraRig rig;
            rig.Approve(defaults);
            own = RunWay(rig, target);
            for (std::size_t i = 0; i < jpeg.size(); ++i) jpeg[i] = rig.body[i].jpeg;
        }
        {
            OneCameraRig rig;
            rig.Approve(defaults);
            LendSessions(rig);
            lent = RunWay(rig, target);
            check(rig.body[0].jpeg == jpeg[0] && rig.body[1].jpeg == jpeg[1], "the bodies of the two ways hold the same images");
        }

        // Each way is a saved capture, with one shutter for each exposed body, A before B, and nothing left behind.
        for (const auto* way : {&own, &lent}) {
            check(way->side == WpdAgentV3CameraSide::Complete && way->may_restart && way->holds_empty && way->sessions_closed &&
                !way->shot_without_approval, "the capture is complete, every session is closed and no hold is left");
            check(way->shutters == std::array<int, 2>{exposed[0] ? 1 : 0, exposed[1] ? 1 : 0}, "one shutter for each exposed body");
            CheckCaptureCensus(way->trace, exposed, said);
            for (std::size_t i = 0; i < 2; ++i)
                check(exposed[i] ? way->originals[i] == jpeg[i] : way->originals[i].empty(), "the original of each exposed body is its own bytes");
            if (target < 0) {
                check(TraceIndex(way->trace, "A:90c8") < TraceIndex(way->trace, "B:90c8") &&
                    TraceIndex(way->trace, "A:90c0") < TraceIndex(way->trace, "B:90c0"), "A is read and exposed before B");
            }
        }

        // T5: what the two ways sent, kept and said is the same.
        check(lent.trace == own.trace, "the commands and their order are the same on both ways");
        check(lent.rows == own.rows && lent.kind == own.kind && lent.side == own.side && lent.choices == own.choices &&
            lent.images == own.images, "the result is the same on both ways");
        check(lent.originals == own.originals, "the originals are the same bytes on both ways");
        check(lent.settings == own.settings, "the settings that the check read are the same bytes on both ways");
        if (target < 0) {
            // A pair keeps the settings of both bodies. Their Live View slot is the byte of a capture of before on both ways.
            check(lent.settings.has_value(), "a pair keeps the settings that its check read");
            for (const auto& body : *lent.settings)
                check(body[PropertyIndexOf(0xd1a2)] == std::vector<unsigned char>{0},
                    "the Live View slot of the settings is the byte of before, not the state of the lent session");
        }
        check(!lent.files.empty() && lent.files == own.files, "the records of the run have the same shape on both ways");
        check(std::ranges::none_of(lent.files, [](const std::string& name) { return name.find("capture-path") != std::string::npos; }),
            "no record of the run says which way the capture took");
        check(lent.opens == own.opens && lent.closed == own.closed, "the capture asks for and ends its ports as before");
        check(lent.lines == own.lines, "the lines of the log are the same on both ways, apart from the lines of the loan");

        // The lines of the loan are written for lent sessions only, and they are these.
        check(own.loan_lines.empty(), "a capture with sessions of its own writes no line of the loan");
        auto loan_lines = lent.loan_lines;
        std::ranges::sort(loan_lines);
        check(loan_lines == ExpectedLoanLines(target), "the log says the Live View state each channel read and the answer after the shutter");

        // The end of the camera transaction is said once on both ways: after the last command, with the holds settled and every port
        // ended, and before the control says it. What was read of the Live View state is in the control by then.
        for (const auto* way : {&own, &lent}) {
            check(way->ends == 1, "the end of the camera transaction is said once");
            check(way->commands_at_end == way->trace.size(), "nothing is sent to a body after the end of the transaction was said");
            check(way->holds_empty_at_end && way->sessions_closed_at_end, "the holds are settled and every port is ended when it is said");
            check(way->control_seen_at_end && !way->said_at_end, "the host is told before the control says the end");
            const auto all_lines = way->lines.size() + way->loan_lines.size();
            check(way->said_at_line.size() == all_lines && way->lines_at_end <= all_lines, "every line of the log was seen");
            for (std::size_t i = 0; i < way->said_at_line.size(); ++i)
                check(way->said_at_line[i] == (i >= way->lines_at_end), "the control says the end from the moment the host was told, not before");
        }
        check(own.live_seen_at_end == std::array<std::uint8_t, 2>{0, 0}, "the control holds Live View off for sessions of the capture's own");
        check(lent.live_seen_at_end == std::array<std::uint8_t, 2>{1, 1}, "the control holds Live View on for lent sessions");
    }
}

// The end of the camera transaction is said once on every way out of a capture, also when nothing was sent, and a host that fails there
// changes nothing of the capture.
void TransactionEndIsSaidOnceOnEveryWayOut() {
    const auto& defaults = DefaultBodySettings();
    WayOutcome saved;
    {
        OneCameraRig rig;
        rig.Approve(defaults);
        LendSessions(rig);
        saved = RunWay(rig, -1);
        Check(saved.side == WpdAgentV3CameraSide::Complete && saved.ends == 1, "the saved pair of the comparison");
    }
    {
        // The host's boundary throws: the capture is the same capture.
        OneCameraRig rig;
        rig.Approve(defaults);
        LendSessions(rig);
        const auto failed = RunWay(rig, -1, std::nullopt, true);
        Check(failed.ends == 1 && failed.side == saved.side && failed.kind == saved.kind && failed.rows == saved.rows &&
            failed.images == saved.images && failed.trace == saved.trace && failed.lines == saved.lines &&
            failed.loan_lines == saved.loan_lines && failed.holds_empty && failed.may_restart,
            "a host that fails at the end of the transaction changes nothing of the capture");
        Check(!failed.said_at_line.empty() && failed.lines_at_end < failed.said_at_line.size() && failed.said_at_line.back(),
            "the control says the end of the transaction although the host failed");
    }
    for (const bool borrowed : {false, true}) {
        // Refused at the check (a settings write rises when the first port is asked for): no shutter, and the end is said once.
        OneCameraRig rig;
        rig.Approve(defaults);
        if (borrowed) LendSessions(rig);
        rig.on_open = [&rig](std::size_t, ProductCaptureSession) { rig.settings_hold = true; };
        const auto refused = RunWay(rig, -1);
        Check(refused.shutters == std::array<int, 2>{0, 0} && refused.side == WpdAgentV3CameraSide::NotSent && refused.ends == 1 &&
            refused.commands_at_end == refused.trace.size() && refused.sessions_closed_at_end && !refused.said_at_end,
            "a capture that stopped at its check says the end of its transaction once");
    }
    for (const bool borrowed : {false, true}) {
        // Refused at the entrance (no such target): nothing is opened, and the end is still said once, when the capture is left.
        OneCameraRig rig;
        rig.Approve(defaults);
        if (borrowed) LendSessions(rig);
        const auto refused = RunWay(rig, 2);
        Check(refused.trace.empty() && refused.opens == std::array<std::array<unsigned, 2>, 2>{} && refused.ends == 1 &&
            refused.live_seen_at_end == std::array<std::uint8_t, 2>{kWpdAgentLiveSeenNotRead, kWpdAgentLiveSeenNotRead} &&
            refused.loan_lines.empty(), "a capture that was refused at its entrance says the end once and read no Live View state");
    }
    for (const int target : {0, 1}) {
        // A body that Live View did not find is not asked for on either way: nothing is read of it and no line names it.
        const std::size_t other = target == 0 ? 1U : 0U;
        OneCameraRig rig;
        rig.Approve(defaults);
        LendSessions(rig);
        const auto one = RunWay(rig, target, std::array<bool, 2>{target == 0, target == 1});
        std::array<bool, 2> checked{target == 0, target == 1};
        auto loan_lines = one.loan_lines;
        std::ranges::sort(loan_lines);
        Check(one.side == WpdAgentV3CameraSide::Complete && one.shutters[static_cast<std::size_t>(target)] == 1 && one.shutters[other] == 0 &&
            TraceCount(one.trace, std::string(1, other == 0 ? 'A' : 'B') + ":") == 0 && one.opens[other] == std::array<unsigned, 2>{0, 0},
            "the body that was not found is not asked for and the target is shot");
        Check(one.ends == 1 && one.live_seen_at_end[static_cast<std::size_t>(target)] == 1 &&
            one.live_seen_at_end[other] == kWpdAgentLiveSeenNotRead && loan_lines == ExpectedLoanLines(target, checked),
            "nothing is read or said of the Live View state of a body that was not found");
    }
}

// A lent session whose body has Live View off is not a session to shoot through: the check refuses that body before any shutter and the
// result names it, with what to do. Nothing is sent that would turn Live View on. For one camera the state of the other body is set
// aside, as its Live View state always was.
void BorrowedSessionWithLiveViewOffIsRefusedAndNamed() {
    const auto& defaults = DefaultBodySettings();
    const std::string off = "カメラのライブビューが止まっていたため、撮影しませんでした。［撮り直す］で映像に戻してから、もう一度［撮影］を押してください。";
    Check(off == std::string(capture_stage_text::kLiveViewOffSentenceDraft) + std::string(capture_stage_text::kLiveViewOffActionDraft),
        "the sentence of a lent session with Live View off is the one of the text table");
    struct Case {
        const char* what;
        std::array<bool, 2> live_off;
    };
    const std::vector<Case> cases{
        {"Live View off in the left body of a lent pair", {true, false}},
        {"Live View off in the right body of a lent pair", {false, true}},
        {"Live View off in both bodies of a lent pair", {true, true}},
    };
    for (const auto& item : cases) {
        std::vector<std::pair<std::size_t, std::string>> refused;
        for (std::size_t i = 0; i < 2; ++i)
            if (item.live_off[i]) refused.emplace_back(i, off);
        const auto arrange = [&](OneCameraRig& rig) {
            rig.Approve(defaults);
            LendSessions(rig);
            for (std::size_t i = 0; i < 2; ++i)
                if (item.live_off[i]) rig.body[i].live_on = false;
        };
        RowList pair_rows;
        {
            OneCameraRig rig;
            arrange(rig);
            const auto pair = RunWay(rig, -1);
            Check(pair.shutters == std::array<int, 2>{0, 0} && pair.side == WpdAgentV3CameraSide::NotSent && pair.images.empty(), item.what);
            const auto expected = ExpectedStoppedRows(rig, capture_stage_text::ResultReason::StoppedBeforeCapture, RefusalRows(refused));
            Check(pair.rows == expected && pair.choices == std::vector{WpdAgentV3Choice::Retake}, item.what);
            Check(pair.holds_empty && pair.may_restart && pair.sessions_closed && pair.ends == 1, item.what);
            // Both bodies are still read, with the reads of a check and nothing else.
            Check(OnlyAllowedCommands(pair.trace) && TraceCount(pair.trace, "A:") != 0 && TraceCount(pair.trace, "B:") != 0 &&
                TraceCount(pair.trace, "A:90c0") == 0 && TraceCount(pair.trace, "B:90c0") == 0 &&
                TraceCount(pair.trace, "A:9201") == 0 && TraceCount(pair.trace, "B:9201") == 0, item.what);
            for (std::size_t i = 0; i < 2; ++i) {
                const std::string alias = i == 0 ? "CAM-A" : "CAM-B";
                // The refused body was asked whether it is ready, for its Live View state and twice for its notices, as a body that a
                // capture of before refuses for its Live View state.
                if (item.live_off[i])
                    Check(CommandsSentTo(pair.trace, i == 0 ? 'A' : 'B') == std::vector<std::string>{"90c8", "1015(0000d1a2)", "90c7", "90c7"},
                        item.what);
                Check(pair.live_seen_at_end[i] == (item.live_off[i] ? 0 : 1) &&
                    LineCount(pair.loan_lines, "capture_pair stage=live_loan step=check camera=" + alias + " live_seen=" +
                        (item.live_off[i] ? "0" : "1") + " ready_a002=0") == 1, item.what);
            }
            Check(LineCount(pair.loan_lines, "step=recheck") == 0 && LineCount(pair.loan_lines, "step=collect") == 0, item.what);
            pair_rows = pair.rows;
        }
        for (const int target : {0, 1}) {
            const std::size_t body = static_cast<std::size_t>(target);
            OneCameraRig rig;
            arrange(rig);
            const auto one = RunWay(rig, target);
            if (!item.live_off[body]) {
                Check(one.shutters[body] == 1 && one.shutters[1 - body] == 0 && one.side == WpdAgentV3CameraSide::Complete &&
                    std::ranges::none_of(one.rows, [](const auto& row) { return row.first.starts_with("refusal"); }), item.what);
                continue;
            }
            const auto expected = ExpectedStoppedRows(rig, capture_stage_text::ResultReason::StoppedBeforeCapture, RefusalRows({{body, off}}));
            Check(one.shutters == std::array<int, 2>{0, 0} && one.side == WpdAgentV3CameraSide::NotSent && one.rows == expected &&
                one.holds_empty && one.ends == 1, item.what);
            Check(refused.size() != 1 || one.rows == pair_rows, item.what);
        }
    }
    // Live View that went off between the check and the recheck right before the shutter is refused in the same words, by the body
    // whose capture session read it (for a pair the left one, which is rechecked first; for one camera the target).
    for (const int target : {-1, 0, 1}) {
        OneCameraRig rig;
        rig.Approve(defaults);
        LendSessions(rig);
        const std::size_t refused = target == 1 ? 1U : 0U;
        rig.on_open = [&rig, refused](std::size_t index, ProductCaptureSession phase) {
            if (phase == ProductCaptureSession::Capture && index == refused) rig.body[index].live_on = false;
        };
        const auto done = RunWay(rig, target);
        const std::string alias = refused == 0 ? "CAM-A" : "CAM-B";
        Check(done.shutters == std::array<int, 2>{0, 0} && done.side == WpdAgentV3CameraSide::NotSent && done.holds_empty && done.may_restart &&
            done.sessions_closed && done.ends == 1, "Live View that went off before the recheck: no shutter and no hold");
        Check(rig.opens[refused] == std::array<unsigned, 2>{1, 1}, "the body passed the check and was asked for again for the recheck");
        const auto expected = ExpectedStoppedRows(rig, capture_stage_text::ResultReason::StoppedBeforeCapture, RefusalRows({{refused, off}}));
        Check(done.rows == expected, "the recheck's refusal of a lent session is said in the result");
        Check(LineCount(done.loan_lines, "capture_pair stage=live_loan step=check camera=" + alias + " live_seen=1 ready_a002=0") == 1 &&
            LineCount(done.loan_lines, "capture_pair stage=live_loan step=recheck camera=" + alias + " live_seen=0 ready_a002=0") == 1 &&
            LineCount(done.loan_lines, "step=collect") == 0, "the log says what the check and the recheck read of the Live View state");
    }
    // Live View that went off inside one step, between the read of the body's state and the read of its settings (the second read of
    // the Live View state in that step): refused in the same words and named, at the check and at the recheck alike. It is the body's
    // own state and not a failure of the transport, and for a pair the other body's settings are not held against it.
    for (const auto phase : {ProductCaptureSession::Preflight, ProductCaptureSession::Capture}) {
        for (const int target : {-1, 0, 1}) {
            for (const std::size_t refused : {std::size_t{0}, std::size_t{1}}) {
                if (target >= 0 && static_cast<std::size_t>(target) != refused) continue;   // the other body's settings are not read
                OneCameraRig rig;
                rig.Approve(defaults);
                LendSessions(rig);
                Check(rig.body[refused].profile_reads == 0, "a new body was not asked for its Live View state yet");
                rig.on_open = [&rig, refused, phase](std::size_t index, ProductCaptureSession opened) {
                    if (opened == phase && index == refused && rig.body[index].live_off_from_profile_read == 0)
                        rig.body[index].live_off_from_profile_read = rig.body[index].profile_reads + 2;
                };
                const auto done = RunWay(rig, target);
                const char* what = phase == ProductCaptureSession::Preflight ? "Live View that went off before the settings read of the check"
                                                                             : "Live View that went off before the settings read of the recheck";
                const std::string alias = refused == 0 ? "CAM-A" : "CAM-B";
                Check(rig.body[refused].profile_reads == rig.body[refused].live_off_from_profile_read,
                    "the read that refused was the second read of the Live View state in that step, and nothing asked again");
                Check(done.shutters == std::array<int, 2>{0, 0} && done.side == WpdAgentV3CameraSide::NotSent && done.images.empty(), what);
                Check(done.holds_empty && done.may_restart && done.sessions_closed && done.ends == 1, what);
                const auto expected = ExpectedStoppedRows(rig, capture_stage_text::ResultReason::StoppedBeforeCapture, RefusalRows({{refused, off}}));
                Check(done.rows == expected, what);
                Check(OnlyAllowedCommands(done.trace) && TraceCount(done.trace, "A:90c0") == 0 && TraceCount(done.trace, "B:90c0") == 0, what);
                if (phase == ProductCaptureSession::Preflight) {
                    Check(LineCount(done.loan_lines, "capture_pair stage=live_loan step=check camera=" + alias + " live_seen=0 ready_a002=0") == 1 &&
                        LineCount(done.loan_lines, "step=recheck") == 0 && LineCount(done.loan_lines, "step=collect") == 0, what);
                } else {
                    Check(LineCount(done.loan_lines, "capture_pair stage=live_loan step=check camera=" + alias + " live_seen=1 ready_a002=0") == 1 &&
                        LineCount(done.loan_lines, "capture_pair stage=live_loan step=recheck camera=" + alias + " live_seen=0 ready_a002=0") == 1 &&
                        LineCount(done.loan_lines, "step=collect") == 0, what);
                    Check(LineCount(done.lines, "capture_pair stage=recheck outcome=refused camera=" + alias) == 1 &&
                        LineCount(done.lines, "reason=read_settings") == 0, "the log names the refusal of the recheck, not a failed read");
                }
            }
        }
    }
    {
        // The rows pass the rules of a displayed sentence, as every refusal row does.
        OneCameraRig rig;
        rig.Approve(defaults);
        LendSessions(rig);
        rig.body[0].live_on = false;
        rig.body[1].live_on = false;
        const auto done = rig.RunPair();
        CheckRefusalRowRules(done.result, "the rows of a lent pair with Live View off");
        Check(std::ranges::count_if(done.result.rows, [](const WpdAgentV3Row& row) { return row.kind.starts_with("refusal"); }) == 2,
            "one row for each body of a lent pair with Live View off");
    }
    {
        // The reverse stays as it was: a capture with sessions of its own refuses a body whose Live View is on, in the words of before.
        OneCameraRig rig;
        rig.Approve(defaults);
        rig.body[0].live_on = true;
        const auto pair = RunWay(rig, -1);
        Check(pair.shutters == std::array<int, 2>{0, 0} && pair.loan_lines.empty() && pair.live_seen_at_end[0] == 1 &&
            std::ranges::none_of(pair.rows, [&](const auto& row) { return row.second.find(off) != std::string::npos; }) &&
            std::ranges::count_if(pair.rows, [](const auto& row) { return row.first == "refusalLeft"; }) == 1,
            "a capture with sessions of its own still refuses a body whose Live View is on, and does not say the sentence of a lent session");
    }
}

// A device of the loan slot's scenes. Nothing is ever sent to it: every method answers "not implemented", so a slot that used its device
// would show. It counts its references and says when the last one was dropped.
class CountedDevice final : public IPortableDevice {
public:
    explicit CountedDevice(bool& released) : released_(released) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IPortableDevice)) {
            *out = static_cast<IPortableDevice*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (left == 0) {
            released_ = true;
            delete this;
        }
        return left;
    }
    HRESULT STDMETHODCALLTYPE Open(LPCWSTR, IPortableDeviceValues*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SendCommand(const DWORD, IPortableDeviceValues*, IPortableDeviceValues**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Content(IPortableDeviceContent**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Capabilities(IPortableDeviceCapabilities**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Cancel() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Close() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Advise(const DWORD, IPortableDeviceEventCallback*, IPortableDeviceValues*, LPWSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Unadvise(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPnPDeviceID(LPWSTR*) override { return E_NOTIMPL; }

private:
    std::atomic<ULONG> references_{0};
    bool& released_;
};

// The slot that holds the sessions a capture borrowed (ProductStillLoan): it keeps a session only when it is given whole, lends it only
// from the moment the host said so and only while the hand-over word says it is lent, and gives every session back once, the device
// first. What the hand-over word of a camera answers is a flag here; the identities are words of the test.
void LoanSlotLendsOnlyWhatIsLentNow() {
    using wpd_agent_product_still_detail::ProductStillLoan;
    using Device = Microsoft::WRL::ComPtr<IPortableDevice>;
    struct Word {
        bool lent{true};
        bool released{};                 // the last reference to the device was dropped
        unsigned returns{};
        bool released_at_return{};
        bool throws{};
    };
    const auto put = [](ProductStillLoan& slot, std::size_t index, Word& word, std::string identity) {
        return slot.Put(index, Device(new CountedDevice(word.released)), [&word] { return word.lent; }, [&word] {
            ++word.returns;
            word.released_at_return = word.released;
            if (word.throws) throw std::runtime_error("synthetic failure of a return");
        }, std::move(identity));
    };
    {
        // What is not a whole session is not kept, and its device is let go at once.
        Word beyond, unnamed, unasked, unreturned;
        ProductStillLoan slot;
        Check(!slot.Active() && !slot.Holds(0) && !slot.Holds(1) && !slot.Holds(2) && !slot.LentNow(0) && !slot.Borrow(0),
            "a new slot holds and lends nothing");
        Check(!put(slot, 2, beyond, "identity-a") && beyond.released, "a place that is not one of the two bodies keeps nothing");
        Check(!put(slot, 0, unnamed, {}) && unnamed.released, "a session without an identity is not kept");
        Check(!slot.Put(0, Device{}, [] { return true; }, [] {}, "identity-a"), "a session without a device is not kept");
        const bool unasked_kept = slot.Put(0, Device(new CountedDevice(unasked.released)), {}, [] {}, "identity-a");
        Check(!unasked_kept && unasked.released, "a session that cannot be asked whether it is lent is not kept");
        const bool unreturned_kept = slot.Put(0, Device(new CountedDevice(unreturned.released)), [] { return true; }, {}, "identity-a");
        Check(!unreturned_kept && unreturned.released, "a session that cannot be given back is not kept");
        Check(!slot.Holds(0) && !slot.Holds(1) && !slot.ReturnAll(), "nothing was kept, and nothing is given back");
    }
    std::array<Word, 2> words;
    {
        Word second;
        ProductStillLoan slot;
        Check(put(slot, 0, words[0], "identity-a") && slot.Holds(0) && !slot.Holds(1), "the session of a body is kept in its place");
        Check(!put(slot, 0, second, "identity-b") && second.released && slot.Holds(0) && words[0].returns == 0 && !words[0].released,
            "a place that is taken keeps its session and refuses another");
        Check(!slot.Active() && !slot.LentNow(0) && !slot.Borrow(0), "nothing is lent before the host said that the capture borrows");
        Check(put(slot, 1, words[1], "identity-b") && slot.Holds(1), "the session of the other body is kept in its place");
        slot.Activate();
        Check(slot.Active() && slot.LentNow(0) && slot.LentNow(1) && !slot.LentNow(2) && !slot.Borrow(2), "both sessions are lent now");
        {
            const auto left = slot.Borrow(0);
            const auto right = slot.Borrow(1);
            Check(left && left->device && left->identity == "identity-a" && right && right->device && right->identity == "identity-b" &&
                left->device.Get() != right->device.Get(), "each body is given its own device and the identity its worker read");
        }
        // The hand-over word of one body no longer says "lent to this capture": that body gives nothing, the other one still does.
        words[1].lent = false;
        Check(!slot.LentNow(1) && !slot.Borrow(1) && slot.Holds(1) && slot.LentNow(0) && slot.Borrow(0).has_value(),
            "a session is lent only while the hand-over word says so");
        words[1].lent = true;
        Check(slot.LentNow(1) && words[0].returns == 0 && words[1].returns == 0 && !words[0].released && !words[1].released,
            "asking changes nothing: nothing was given back and no device was let go");

        Check(slot.ReturnAll(), "the sessions are given back");
        for (const auto& word : words)
            Check(word.returns == 1 && word.released && word.released_at_return, "each session is given back once, its device let go first");
        Check(!slot.Active() && !slot.Holds(0) && !slot.Holds(1) && !slot.LentNow(0) && !slot.Borrow(0) && !slot.Borrow(1),
            "after the return the slot holds and lends nothing");
        Check(!slot.ReturnAll() && words[0].returns == 1 && words[1].returns == 1, "a second return does nothing");
    }
    Check(words[0].returns == 1 && words[1].returns == 1, "a slot that already gave everything back gives nothing back when it ends");
    {
        // A capture that sessions were lent to takes no more: the slot is closed from the moment it lends.
        Word first, late;
        ProductStillLoan slot;
        Check(put(slot, 0, first, "identity-a"), "the first session is kept");
        slot.Activate();
        Check(!put(slot, 1, late, "identity-b") && late.released && !slot.Holds(1), "nothing is added to a slot that lends");
        Check(slot.ReturnAll() && first.returns == 1 && first.released, "the one session it holds is given back");
    }
    {
        // The slot ends while it still holds sessions (the capture was left on a way that did not say the end): they go back then.
        Word kept;
        {
            ProductStillLoan slot;
            Check(put(slot, 1, kept, "identity-b"), "a session is kept");
            slot.Activate();
            Check(kept.returns == 0, "nothing is given back while the slot lives");
        }
        Check(kept.returns == 1 && kept.released && kept.released_at_return, "a slot that ends gives back what it holds");
    }
    {
        // A return that fails does not keep the other session, and nothing stays in the slot.
        Word failing, fine;
        failing.throws = true;
        ProductStillLoan slot;
        Check(put(slot, 0, failing, "identity-a") && put(slot, 1, fine, "identity-b"), "both sessions are kept");
        slot.Activate();
        Check(slot.ReturnAll() && failing.returns == 1 && fine.returns == 1 && failing.released && fine.released &&
            !slot.Holds(0) && !slot.Holds(1) && !slot.Active(), "a return that fails does not hold back the other session");
        Check(!slot.ReturnAll() && failing.returns == 1, "the failed return is not tried again by the slot");
    }
}

// #426: what marks a borrowed session as faulted. Only an answer that says that the session itself failed does: a command that was not
// dispatched, an answer without results or without a status of its own, a failure that the driver reports. An answer of the body, its
// refusal by a response code included, does not: a body that says "no" must not make every later capture close Live View first.
void BorrowedSessionFaultIsNotTheBodysAnswer() {
    using wpd_agent_product_still_detail::BorrowedSessionFaulted;
    Check(!BorrowedSessionFaulted({S_OK, Reply(true)}) && !BorrowedSessionFaulted({S_OK, Reply()}),
        "an answer of the body is not a fault of the session");
    for (const DWORD response : {DWORD{0xa002}, DWORD{0x2019}}) {
        auto refused = Reply(true);
        Check(refused->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, response) == S_OK &&
            !BorrowedSessionFaulted({S_OK, refused}), "a refusal by the body's response code is not a fault of the session");
    }
    Check(BorrowedSessionFaulted({E_FAIL, Reply(true)}), "a command that was not dispatched is a fault of the session");
    Check(BorrowedSessionFaulted({S_OK, nullptr}), "an answer without results is a fault of the session");
    WpdValues bare;
    Check(CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&bare)) == S_OK &&
        BorrowedSessionFaulted({S_OK, bare}), "an answer without a status of its own is a fault of the session");
    auto failed = Reply(true);
    Check(failed->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, E_FAIL) == S_OK && BorrowedSessionFaulted({S_OK, failed}),
        "a command that the driver says failed is a fault of the session, although its dispatch succeeded");
}

// A camera of a stage 2 session that can lend: a real hand-over word, the identity its worker read at the open, and a device that
// nothing is ever sent to.
struct LendingCamera {
    ProductLiveLoan word;
    std::string identity;
    bool with_device{true};
    bool device_released{};
    ProductLiveLoan& Loan() { return word; }
    std::string OpenedIdentity() { return identity; }
    Microsoft::WRL::ComPtr<IPortableDevice> LoanDevice() {
        if (!with_device) return {};
        return Microsoft::WRL::ComPtr<IPortableDevice>(new CountedDevice(device_released));
    }
};

// A stage 2 session that can lend, with the names of the product's session with the cameras of the focus builds (it says kStillLoan).
// What its hold, the end of its Live View and its close answer is scripted, and its calls are counted. Its lend follows the contract of
// the product's: each camera that runs is lent with a fresh token and handed to the visitor; a visitor that does not keep it (false,
// or an exception) gets it returned at once, the lend stops there and the answer is false.
struct LendingStage : FactoryStage {
    static constexpr bool kStillLoan = true;
    enum class StillHoldProgress { waiting, held, closed_path, live_ending };
    enum class LiveEndProgress { waiting, closed, blocked };
    bool hold_active{}, live_ending{}, hold_begins{true}, lend_throws{};
    StillHoldProgress hold_says{StillHoldProgress::waiting};
    LiveEndProgress live_end_says{LiveEndProgress::waiting};
    StillCloseProgress close_says{StillCloseProgress::waiting};
    unsigned hold_polls{}, live_end_polls{}, close_polls{}, hold_begun{}, loan_ended{}, loan_aborted{};
    std::array<LendingCamera, 2> cameras;
    std::array<bool, 2> running{true, true};
    bool StillHoldActive() const { return hold_active; }
    StillHoldProgress PollStillHold() {
        ++hold_polls;
        return hold_says;
    }
    bool StillLiveEnding() const { return live_ending; }
    LiveEndProgress PollLiveEnd() {
        ++live_end_polls;
        return live_end_says;
    }
    StillCloseProgress PollStillClose() {
        ++close_polls;
        return close_says;
    }
    bool BeginStillHold() {
        ++hold_begun;
        return hold_begins;
    }
    bool EndStillLoan() {
        ++loan_ended;
        return true;
    }
    void AbortStillLoan() { ++loan_aborted; }
    template<class Visit>
    bool TakeStillLoan(Visit&& visit) {
        if (lend_throws) throw std::runtime_error("synthetic failure of the lend");
        bool lent = true;
        for (std::size_t index = 0; lent && index < cameras.size(); ++index) {
            if (!running[index]) continue;
            auto& camera = cameras[index];
            const auto token = camera.Loan().Lend();
            if (!token) {
                lent = false;
                break;
            }
            bool kept = false;
            try {
                kept = visit(index, camera, *token);
            } catch (...) {}
            if (!kept) {
                (void)camera.Loan().Return(*token);
                lent = false;
            }
        }
        return lent;
    }
};
static_assert(!wpd_agent_product_still_detail::kStageLendsLiveSessions<FactoryStage>);
static_assert(wpd_agent_product_still_detail::kStageLendsLiveSessions<LendingStage>);

// The product's boundaries compile for a stage 2 session that can lend as well (the lend and the return of the job, the wait and the
// four boundaries of the hold), without a lease, a device or a body in this test process.
[[maybe_unused]] WpdAgentStage3Boundaries<LendingStage> CompileNativeFactoryThatLends(
    const records::TrustedRecordRoot& root, const a0::phase0::HardwareProcessLease& lease) {
    struct Registration {
        std::string map_sha256;
        std::array<std::string, 2> identities;
    };
    WpdAgentProductStillHost host{lease, WpdAgentStillClock::now(), [] { return false; },
        [](IPortableDevice*) { return std::string{}; }, [](std::string_view) {}};
    auto boundaries = MakeWpdAgentProductStillBoundaries<LendingStage>(root, std::move(host),
        [] { return std::optional<Registration>{}; });
    InstallWpdAgentLiveOpenCapture(boundaries);
    return boundaries;
}

// #426: the wait of the stage 3 session on the stage 2 session (the boundary capture_closed of the product). While a hold is open it
// is the wait for the parked workers; a hold that is over without a loan goes on with the close of before in the same call; Live View
// that ends by itself is waited for and said as its own answer. A stage that cannot lend is asked for the close of before only.
void ProductWaitFollowsTheHoldOfAStageThatLends() {
    using wpd_agent_product_still_detail::ProductCaptureClosed;
    using Progress = WpdAgentCaptureCloseProgress;
    using Hold = LendingStage::StillHoldProgress;
    using LiveEnd = LendingStage::LiveEndProgress;
    using Close = FactoryStage::StillCloseProgress;
    const std::vector<std::pair<Close, Progress>> closes{
        {Close::waiting, Progress::Waiting}, {Close::closed, Progress::Closed}, {Close::failed, Progress::Failed}};
    {
        FactoryStage stage;
        Check(ProductCaptureClosed(stage) == Progress::Failed, "a stage that cannot lend answers by its close of before");
    }
    for (const auto& [closed_as, expected] : closes) {
        LendingStage stage;
        stage.close_says = closed_as;
        Check(ProductCaptureClosed(stage) == expected && stage.close_polls == 1 && stage.hold_polls == 0 && stage.live_end_polls == 0,
            "without a hold the wait is the close of before, and nothing of the hold is asked");
    }
    {
        LendingStage stage;
        stage.hold_active = true;
        stage.close_says = Close::closed;
        Check(ProductCaptureClosed(stage) == Progress::Waiting && stage.hold_polls == 1 && stage.close_polls == 0,
            "while the workers have not parked the wait goes on, and the close is not asked");
        stage.hold_says = Hold::held;
        Check(ProductCaptureClosed(stage) == Progress::Held && stage.hold_polls == 2 && stage.close_polls == 0 && stage.live_end_polls == 0,
            "parked workers are said as held, and the close is not asked");
    }
    for (const auto& [closed_as, expected] : closes) {
        LendingStage stage;
        stage.hold_active = true;
        stage.hold_says = Hold::closed_path;
        stage.close_says = closed_as;
        Check(ProductCaptureClosed(stage) == expected && stage.hold_polls == 1 && stage.close_polls == 1 && stage.live_end_polls == 0,
            "a hold that is over without a loan goes on with the close of before in the same call");
    }
    for (const bool hold_still_asked : {true, false}) {
        const std::vector<std::pair<LiveEnd, Progress>> ends{
            {LiveEnd::waiting, Progress::Waiting}, {LiveEnd::closed, Progress::LiveEnded}, {LiveEnd::blocked, Progress::LiveEnded}};
        for (const auto& [ended_as, expected] : ends) {
            LendingStage stage;
            stage.hold_active = hold_still_asked;
            stage.hold_says = Hold::live_ending;
            stage.live_ending = true;
            stage.live_end_says = ended_as;
            stage.close_says = Close::closed;
            Check(ProductCaptureClosed(stage) == expected && stage.live_end_polls == 1 && stage.close_polls == 0 &&
                stage.hold_polls == (hold_still_asked ? 1U : 0U),
                "Live View that ends by itself is waited for and said as ended, and the capture closes nothing");
        }
    }
}

// #426: the lend of the product (the job's take_loan). A session is kept only with the identity that is registered for its body, every
// body that the frozen view found has to be kept, and a lend that is not whole gives everything back: the words say Held again and no
// device is kept, so the capture of that press is taken with closed sessions.
void ProductLendKeepsOnlyWholeRegisteredPairs() {
    using wpd_agent_product_still_detail::ProductStillLoan;
    using wpd_agent_product_still_detail::TakeProductStillLoan;
    using State = ProductLiveLoanState;
    const std::array<std::string, 2> registered{"identity-a", "identity-b"};
    const std::array<bool, 2> both{true, true};
    const auto park = [&](LendingStage& stage) {
        for (std::size_t i = 0; i < stage.cameras.size(); ++i) {
            stage.cameras[i].identity = registered[i];
            Check(stage.cameras[i].word.RequestHold() && stage.cameras[i].word.AcknowledgeHold(), "a camera of the scene is parked");
        }
    };
    const auto all_held = [](LendingStage& stage) {
        return stage.cameras[0].word.State() == State::Held && stage.cameras[1].word.State() == State::Held;
    };
    {
        LendingStage stage;
        park(stage);
        ProductStillLoan slot;
        Check(TakeProductStillLoan(stage, slot, registered, both), "two parked sessions with the registered identities are lent");
        Check(slot.Active() && slot.Holds(0) && slot.Holds(1) && slot.LentNow(0) && slot.LentNow(1), "the slot lends both");
        for (std::size_t i = 0; i < 2; ++i) {
            const auto borrowed = slot.Borrow(i);
            Check(borrowed && borrowed->device && borrowed->identity == registered[i] && stage.cameras[i].word.State() == State::Lent &&
                !stage.cameras[i].device_released, "the capture gets the device and the registered identity of a lent session");
        }
        Check(slot.ReturnAll() && all_held(stage) && stage.cameras[0].device_released && stage.cameras[1].device_released && !slot.Active(),
            "the return gives both sessions back to their workers and lets the devices go");
    }
    {
        LendingStage stage;
        park(stage);
        stage.cameras[1].identity = "identity-of-another-body";
        ProductStillLoan slot;
        Check(!TakeProductStillLoan(stage, slot, registered, both), "a session whose identity is not the registered one is not lent");
        Check(!slot.Active() && !slot.Holds(0) && !slot.Holds(1) && !slot.Borrow(0) && all_held(stage) && stage.cameras[0].device_released,
            "and the session that was already kept goes back with it");
    }
    {
        LendingStage stage;
        park(stage);
        ProductStillLoan slot;
        const std::array<std::string, 2> unregistered{"", "identity-b"};
        Check(!TakeProductStillLoan(stage, slot, unregistered, both) && !slot.Active() && !slot.Holds(1) && all_held(stage),
            "a body without a registered identity is not lent, and nothing is kept");
    }
    {
        LendingStage stage;
        park(stage);
        stage.cameras[0].with_device = false;
        ProductStillLoan slot;
        Check(!TakeProductStillLoan(stage, slot, registered, both) && !slot.Active() && !slot.Holds(0) && !slot.Holds(1) && all_held(stage),
            "a session that is not open any more is not lent, and nothing is kept");
    }
    {
        // The session lent what runs, and a body that the frozen view found is not among it.
        LendingStage stage;
        park(stage);
        stage.running = {true, false};
        ProductStillLoan slot;
        Check(!TakeProductStillLoan(stage, slot, registered, both) && !slot.Active() && !slot.Holds(0) && all_held(stage) &&
            stage.cameras[0].device_released, "a body that the view found and that was not lent gives the other session back");
        ProductStillLoan one;
        Check(TakeProductStillLoan(stage, one, registered, std::array<bool, 2>{true, false}) && one.Active() && one.Holds(0) &&
            !one.Holds(1) && one.LentNow(0) && !one.Borrow(1) && stage.cameras[0].word.State() == State::Lent &&
            stage.cameras[1].word.State() == State::Held, "a view that found one body lends that body's session alone");
        Check(one.ReturnAll() && all_held(stage), "and it goes back");
    }
    {
        // A worker that did not park (its word is not held): the session's lend answers false, and what was lent before it goes back.
        LendingStage stage;
        park(stage);
        Check(stage.cameras[1].word.Release(), "the second camera of the scene is not parked");
        ProductStillLoan slot;
        Check(!TakeProductStillLoan(stage, slot, registered, both) && !slot.Active() && !slot.Holds(0) &&
            stage.cameras[0].word.State() == State::Held && stage.cameras[1].word.State() == State::Live,
            "a lend that is not whole keeps nothing");
    }
    {
        LendingStage stage;
        park(stage);
        stage.lend_throws = true;
        ProductStillLoan slot;
        Check(!TakeProductStillLoan(stage, slot, registered, both) && !slot.Active() && all_held(stage),
            "a lend that fails is answered as not lent");
    }
}

// #426: the four boundaries of the capture with Live View open, as the build with its option installs them on the product's
// boundaries: the hold is asked of the stage 2 session, a hold or a loan ends by the session's close of before, and the abort is the
// session's stop at once. The end of a loan never says that Live View went on without a close.
void LiveOpenCaptureInstallsTheFourBoundaries() {
    const CaptureSandbox sandbox;
    WpdAgentStage3Boundaries<LendingStage> boundaries{records::TrustedRecordRoot::ForKnownFolder()};
    Check(!boundaries.capture_hold_begin && !boundaries.capture_hold_cancel && !boundaries.capture_loan_end && !boundaries.capture_loan_abort,
        "boundaries that nothing was installed on ask for no hold");
    InstallWpdAgentLiveOpenCapture(boundaries);
    Check(boundaries.capture_hold_begin && boundaries.capture_hold_cancel && boundaries.capture_loan_end && boundaries.capture_loan_abort,
        "the four boundaries are installed together");
    LendingStage stage;
    Check(boundaries.capture_hold_begin(stage) && stage.hold_begun == 1, "the hold is asked of the stage 2 session");
    stage.hold_begins = false;
    Check(!boundaries.capture_hold_begin(stage) && stage.hold_begun == 2, "a session that cannot hold now says so");
    boundaries.capture_hold_cancel(stage);
    Check(stage.loan_ended == 1 && stage.loan_aborted == 0, "a hold is cancelled by the close of before");
    for (const bool way : {false, true})
        Check(!boundaries.capture_loan_end(stage, way), "the end of a loan never says that Live View went on without a close");
    Check(stage.loan_ended == 3 && stage.loan_aborted == 0, "a loan ends by the close of before");
    boundaries.capture_loan_abort(stage);
    Check(stage.loan_aborted == 1 && stage.loan_ended == 3 && stage.hold_begun == 2 && stage.close_polls == 0,
        "the abort is the session's stop at once, and nothing is polled by it");
}

int main() {
    try {
        const wpd_agent_still_capture_detail::CaptureApartment apartment;
        PhotoCorrectedCaptureRestartsLive();
        RestartWaitsForTheSessionBefore();
        PhotoCorrectedCaptureWaitsWhileLiveIsHeld();
        PreflightApprovalAndVerifiedCapture();
        ProjectVerifiedComposite();
        EveryWarningOfTheRecordReachesTheResult();
        RegistrationRowsFollowTheEstimateButton();
        SeamViewAnswerFollowsTheSavedComposite();
        ResultAndSeamViewAreMadeFromOneRecord();
        ManyWarningsKeepTheBrightnessAndColourLines();
        SeamViewAnswerIsReadByTheReaderOfTheClient();
        SeamViewSaysUnconfirmedFirst();
        SeamViewListsAreFittedAndCut();
        CompositeResultsSayUnconfirmed();
        FitPipeTextKeepsTheRules();
        OneCameraPurposeAnswers();
        OneCameraSavesOnlyTheTarget();
        OneCameraRefusesWhereThePairRefuses();
        CaptureThatStoppedAtItsCheckNamesTheBodyThatRefused();
        CaptureThatStoppedForAnotherReasonAddsNoRefusalRow();
        CheckRefusalRowsCoverEveryKindAndRespectTheLimits();
        CaptureRefusedByTheStateOfABodyLeavesNoHold();
        RegistrationOrWriteHoldStillStops();
        UnapprovedSettingsShootWithAWarningRow();
        PairRuleStillStops();
        OneCameraIgnoresTheOtherBodysState();
        OneCameraAbsentBodyIsNeverOpenedNorMarked();
        OneCameraWithAnAbsentBodyStillStopsWhereItStops();
        OneCameraWithAnAbsentBodyRespectsAnExistingHold();
        OneCameraWithAnAbsentTargetSendsNothing();
        OneCameraWithBothBodiesPresentIsUnchanged();
        OneCameraStillStopsOnTheOtherBodysNotices();
        CaptureThatStoppedAtItsChecksKeepsTheStartOfLiveView();
        OneCameraHoldsStayWhereTheCaptureFailed();
        OneCameraShotWithAnOriginalThatIsNotCountedIsUncertain();
        OneCameraStartsOnlyWithAValidTargetAndRun();
        OneCameraFinishLeavesThePositionAlone();
        PairEntranceRefusesTheOneCameraPurpose();
        ResultRootFollowsTheCapturesPosition();
        ResultStepKeepsTheAmountWhenRefused();
        ResultRemakeWritesOnlyItsOwnVersion();
        ResultRemakeHoldsOnlyWhatItMust();
        ResultRemakeRefusesAnotherCondition();
        ResultKeepMakesThePositionTheCalibration();
        ResultKeepGivesThePaperSurface();
        ResultKeepFollowsTheConditionThatIsDrawn();
        CalibrationResultIsOfferedForTheHandAdjustment();
        NextCaptureReplacesTheHandAdjustment();
        ResultAdjustIsAnOptionalPart();
        ResultStepsPressedQuicklyAllEnter();
        ResultStepSizesEnterTheirOwnAmounts();
        ResultStepRefusedDropsTheStepsBehindIt();
        ResultStepsPressedBeforeTheRefusalWasSeenAreCounted();
        ResultPreviewDrawsTheNewestDelta();
        ResultPreviewLetsThePhotosGo();
        StopAndCloseWaitsForThePreview();
        ResultPreviewSaysWhyItFailed();
        ResultPreviewWritesNothingAndUsesNoCamera();
        ResultPreviewIsAnOptionalPart();
        ResultHoldKeepsLiveStoppedUntilTheResultIsPutAway();
        ResultHoldIsOffWithoutItsBoundaryOrItsRetake();
        ResultHoldDropsTheKeptStart();
        ResultHoldKeepsNoStartAfterACaptureThatFailedOrWasStopped();
        ResultHoldKeepsLiveStoppedForACaptureThatStoppedAtItsChecks();
        ResultHoldAddsNoRowToAFullResult();
        ResultRemakeKeepsTheCaptureRows();
        ResultRemakeKeepsTheCaptureRowsWhenFull();
        ResultPreviewDrawingSaysPreviousOnlyWhenShown();
        ResultStoppedLiveRowOnAResultWithoutTheKeptStart();
        LiveRowsFollowTheStateOfLive();
        LiveIdleRowWaitsUntilTheResultIsPutAway();
        DrawingSwapRowFollowsAClosedResult();
        ResultFailedRemakeDrawsThePreviewAgain();
        ResultPreviewReloadSaysAgain();
        ResultRemakeHoldsReadSendsEnded();
        ResultDismissIsAnOptionalPart();
        PlacementNeverChangesWhatTheBodiesAreSent();
        FrozenSetupKeepsThePlacementAndTheCaptureGoesAhead();
        RemakeBasisIsRefusedWhenThePlacementDiffers();
        QuarterTurnCaptureSaysItIsNotCalibrated();
        TodaysPlacementsKeepTheReportV13();
        UndrawablePlacementStillSavesTheOriginals();
        CaptureGoesAheadWhenTheConditionDrawsNoPicture();
        TurnedOriginalsSayTheyStandAsShot();
        RemakeBasisIsRefusedForAnotherQuarterTurn();
        UnclassifiedPreflightNoticeKeepsTheHoldAndALeftoverCompletionDoesNot();
        LateCompletionNoticeAfterASilentFailureKeepsTheHoldAndSaysWhat();
        QuietHoldRowsAndDiagnosticWordsAreFixed();
        NoOriginalRowsAndLinesAreFixed();
        NoOriginalWithNoNamedFactSaysWhatReachedTheAgent();
        KeptMarkOfOneBodyKeepsTheRefusalOfTheOther();
        OneCameraRowsFollowThePlacement();
        SavedPhotographIsOnTheDiskOnce();
        TransferCopyStaysWithoutAVerifiedOriginal();
        TransferCopyStaysPastTheDeadlineAndAtTheEnd();
        BorrowedSessionsGiveTheCaptureOfBefore();
        TransactionEndIsSaidOnceOnEveryWayOut();
        BorrowedSessionWithLiveViewOffIsRefusedAndNamed();
        LoanSlotLendsOnlyWhatIsLentNow();
        BorrowedSessionFaultIsNotTheBodysAnswer();
        ProductWaitFollowsTheHoldOfAStageThatLends();
        ProductLendKeepsOnlyWholeRegisteredPairs();
        LiveOpenCaptureInstallsTheFourBoundaries();
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 capture contracts: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
