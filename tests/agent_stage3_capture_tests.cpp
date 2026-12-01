#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "record_root_test_seam.hpp"
#include "wpd_still_fake.hpp"

#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <system_error>
#include <thread>
#include <variant>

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
    bool approved = false;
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
    io.open = [&](std::string_view alias, ProductCaptureSession phase) {
        Check(approved || phase == ProductCaptureSession::Preflight, "unapproved settings never open an exposure session");
        Check(alias == "CAM-A" || alias == "CAM-B", "camera opening uses a registered alias");
        const std::size_t index = alias == "CAM-A" ? 0 : 1;
        Check(!opened[index], "each camera has only one active session");
        opened[index] = true;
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

    const auto approval = WpdAgentCaptureApprovalRecord(digest, result.settings->bodies[0]);
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approval.begin(), approval.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    approved = true;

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
    const auto completed = RunWpdAgentStillCapture(capture, io, root, holds, capture_control);
    Check(shutter_order == std::vector<std::size_t>{0, 1} && body[0].shutters == 1 && body[1].shutters == 1,
        "approved capture sent one shutter to each camera in A/B order");
    Check(body[0].object_reads == 1 && body[1].object_reads == 1 && closed == std::array<unsigned, 2>{3, 3} &&
        !opened[0] && !opened[1], "both originals were downloaded once and all preflight and capture sessions closed");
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
    const auto& composite = completed.result.images.back();
    Check(receipt.jpeg == folder / "review" / "uncalibrated-review.jpg" && receipt.jpeg_bytes > 0 &&
        receipt.jpeg_bytes == fs::file_size(receipt.jpeg) && receipt.jpeg_sha256 == synthetic::Sha(receipt.jpeg) &&
        composite.role == WpdAgentV3ImageRole::Composite && !composite.camera_alias &&
        composite.bytes == receipt.jpeg_bytes && composite.sha256 == receipt.jpeg_sha256,
        "composite file, receipt and image identity agree");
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

} // namespace

int main() {
    try {
        const wpd_agent_still_capture_detail::CaptureApartment apartment;
        PhotoCorrectedCaptureRestartsLive();
        PreflightApprovalAndVerifiedCapture();
        ProjectVerifiedComposite();
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 capture contracts: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
