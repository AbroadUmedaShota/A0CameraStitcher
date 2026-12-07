#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "record_root_test_seam.hpp"
#include "wpd_still_fake.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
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
};
class RestartStage final {
public:
    explicit RestartStage(RestartCounts& counts) : counts_(counts) {}
    std::vector<std::string> RegisteredAliases() { return {"CAM-A", "CAM-B"}; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}}; }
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
        state.presses = {{WpdAgentV2Press::StartLive, counts_.start_allowed, counts_.start_allowed ? "" : "ライブを開始できません"},
            {WpdAgentV2Press::StopLive, running, running ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, running, running ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.step_cameras = {{"CAM-B", "右の映像"}};
        return state;
    }
    bool Press(const WpdAgentV2Request& request) {
        if (request.press == WpdAgentV2Press::StopLive && counts_.camera == WpdAgentCameraState::Live) {
            ++counts_.stops;
            counts_.camera = WpdAgentCameraState::Stopping;
            counts_.start_allowed = false;
            return true;
        }
        if (request.press == WpdAgentV2Press::StartLive && counts_.start_allowed) {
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
        const auto step = machine.HandStep(m2::HandCounts{0, 3, 0}, LiveHandContext{true, true},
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
    bool approved = false;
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
    io.settings_write_hold = [] { return false; };
    io.log = [&](std::string_view line) { diagnostic_lines.emplace_back(line); };
    io.open = [&](std::string_view alias, ProductCaptureSession phase) {
        Check(approved || phase == ProductCaptureSession::Preflight, "unapproved settings never open an exposure session");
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
        result.result.camera_side == WpdAgentV3CameraSide::NotSent && !result.may_restart,
        "unapproved settings close both cameras and send no shutter");
    Check(ReadCameraHolds(holds, location, aliases, digest).holds.empty(), "fully observed nonshooting preflight clears its marks");
    Check(result.mat_tilt_sources.empty(), "a capture that sent no shutter hands no originals to the tilt against the mat");
    Check(logged("capture_pair stage=worker outcome=started") &&
        logged("capture_pair stage=preflight outcome=refused camera=CAM-B reason=settings_not_approved") &&
        logged("capture_pair stage=shutter outcome=not_sent camera=CAM-A") &&
        logged("capture_pair stage=shutter outcome=not_sent camera=CAM-B"),
        "unapproved settings name the stopping stage and show that neither shutter was sent");

    const auto approval = WpdAgentCaptureApprovalRecord(digest, result.settings->bodies[0]);
    Check(approval == WpdAgentCaptureApprovalRecord(digest, result.settings->bodies[0], result.settings->bodies[1]) &&
        approval.starts_with("{\"schemaVersion\":\"a0.camera-agent.wpd-capture-approved-settings.v1\",\"mapSha256\":\""),
        "matching pairs retain the existing approval format");
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approval.begin(), approval.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    approved = true;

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
            body[1].shutters == 0 && !opened[0] && !opened[1] && !refused.may_restart && !refused.seam_view,
            "a recording media refusal closes both cameras without a shutter and makes no seam view answer");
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
    approved = false;
    const auto needs_pair_approval = run_readback("run-100-5");
    Check(did_not_shoot(needs_pair_approval) && needs_pair_approval.settings &&
        needs_pair_approval.settings->bodies == readback &&
        logged("capture_pair stage=preflight outcome=refused camera=CAM-B reason=settings_not_approved"),
        "a matching v1 approval for the left body alone cannot approve an observed differing pair");
    const auto pair_approval = WpdAgentCaptureApprovalRecord(digest, left, right);
    Check(pair_approval.starts_with("{\"schemaVersion\":\"a0.camera-agent.wpd-capture-approved-settings.v2\",\"mapSha256\":\"") &&
        pair_approval != WpdAgentCaptureApprovalRecord(digest, right, left), "the new record binds both sides in order");
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(pair_approval.begin(), pair_approval.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    std::swap(readback[0], readback[1]);
    Check(did_not_shoot(run_readback("run-100-6")) &&
        logged("capture_pair stage=preflight outcome=refused camera=CAM-B reason=settings_not_approved"),
        "an approval is invalid if the bodies swap their values");
    std::swap(readback[0], readback[1]);

    approved = true;
    settings_changed_at_recheck = true;
    Check(did_not_shoot(run_readback("run-100-7")) &&
        logged("capture_pair stage=recheck outcome=refused camera=CAM-B reason=settings_mismatch"),
        "even a permitted property cannot change between preflight and a body's pre-shutter recheck");
    settings_changed_at_recheck = false;
    const auto approved_pair = run_readback("run-100-8");
    Check(shutter_order == std::vector<std::size_t>{0, 1} && body[0].shutters == 1 && body[1].shutters == 1 &&
        approved_pair.result.camera_side == WpdAgentV3CameraSide::Complete && approved_pair.result.images.size() == 2 &&
        !opened[0] && !opened[1] && ReadCameraHolds(holds, location, aliases, digest).holds.empty(),
        "the ordered approved pair with differing settings captures both originals and closes both bodies");

    // A write of the camera settings after the approval (#416, design chapter 5(b)): the record on disk still binds the pair as it was
    // approved, a body now reads another ISO, and the check before the shutters stops the capture on its own. The settings screen's own
    // hold on capture is held by the session and the screen's tests; this is the second line, which does not depend on it.
    shutter_order.clear();
    for (auto& camera : body) {
        camera.shutters = 0;
        camera.event_sent = false;
    }
    approved = false;
    const auto readback_before_write = readback[1];
    readback[1][property_index(0x500fu)] = {0x90, 0x01};
    Check(WpdAgentCaptureApprovalRecord(digest, left, readback[1]) != pair_approval,
        "the pair as the cameras read it after the write is not the pair that the record on disk binds");
    const auto after_write = run_readback("run-100-9");
    const auto not_approved_lines = std::ranges::count_if(diagnostic_lines, [](const std::string& line) {
        return line.starts_with("capture_pair stage=preflight outcome=refused ") && line.find("reason=settings_not_approved") != std::string::npos;
    });
    Check(did_not_shoot(after_write) && body[0].shutters == 0 && body[1].shutters == 0 && not_approved_lines == 1 &&
        after_write.settings && after_write.settings->bodies == readback,
        "an approval record from before a settings write stops the capture with settings_not_approved and no shutter");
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
    Check(codes.size() == m2::kWarningCodeTexts.size() + m2::kWarningCodeTextsV9.size(), "the codes of the record are the codes of its tables");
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
            position.manual_entered = m2::HandCounts{3, 0, 0};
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
                for (auto& line : RegistrationStatusLines(record, estimate_button)) {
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
                const auto position_line = capture_detail::FitPipeTextOrEmpty(ConfirmedPositionText(record, estimate_button));
                Require(!position_line.empty() && std::ranges::find(lines, position_line) != lines.end(),
                    "the sentence of the position is in the registration rows", what);
                if (item.gate_failed || item.beyond) {
                    Require(std::ranges::any_of(lines, [](const auto& line) { return line.find("合わせ直してください") != std::string::npos; }),
                        "the request to adjust again is in the registration rows", what);
                }
                if (estimate_button) {
                    // With the button: the window's status lines as they are, naming the button where the window's do.
                    Require(lines == fitted_lines(true) && std::ranges::any_of(lines, NamesTheEstimateButton),
                        "an Agent with the button says the window's sentences, which name it", what);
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
    const auto shared = MakeSeamView(saved, true);
    Check(answer->title == capture_detail::FitPipeText(shared.title) && answer->title.find(run) == std::string::npos &&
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
    const auto uncut = MakeSeamView(many, true);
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
            const auto shared = MakeSeamView(saved, estimate_button);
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
            Reason::SettingsMismatch, Reason::SettingsNotApproved, Reason::RecordingDestination, Reason::CaptureUncertain, Reason::Composite,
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
            const auto expected = capture_detail::FitPipeTextOrEmpty(ConfirmedPositionText(*saved.fixed_composite_registration, estimate_button));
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
        const auto uncut = MakeSeamView(saved, true);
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

} // namespace

int main() {
    try {
        const wpd_agent_still_capture_detail::CaptureApartment apartment;
        PhotoCorrectedCaptureRestartsLive();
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
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 capture contracts: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
