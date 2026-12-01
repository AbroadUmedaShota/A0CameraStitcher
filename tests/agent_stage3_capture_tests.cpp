#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "record_root_test_seam.hpp"
#include "wpd_still_fake.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <system_error>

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
    Check(result.mat_tilt_sources.empty(), "a capture that sent no shutter hands no originals to the tilt against the mat");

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
    const auto capture_started = MatTiltBoard::Clock::now();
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

        // The product's measuring reads each verified original again as stored and measures it with the component; the synthetic originals
        // are not the size of the profile's pictures, so the component refuses them as such. A file that does not match its record is not read.
        WpdAgentStage3Boundaries<FactoryStage> tilt_boundaries{root};
        std::vector<std::string> logged;
        wpd_agent_product_still_detail::AddMatTiltBoundaries(tilt_boundaries, [&](std::string_view line) { logged.emplace_back(line); });
        Check(tilt_boundaries.measure_mat_tilt && tilt_boundaries.mat_tilt_low_priority && tilt_boundaries.mat_tilt_log,
            "the product gives the three boundaries of the tilt against the mat");
        for (const auto& source : sources) {
            const auto measurement = tilt_boundaries.measure_mat_tilt(source);
            Check(measurement.result.state == a0::m2::experimental::grid_sheet_tilt_display::MatTiltState::not_measured &&
                measurement.result.reason == a0::m2::experimental::grid_sheet_tilt_display::MatTiltReason::picture_settings_mismatch,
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
        PreflightApprovalAndVerifiedCapture();
        ProjectVerifiedComposite();
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 capture contracts: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
