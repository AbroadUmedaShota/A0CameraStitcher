#include "a0/phase0/experimental/agent_stage2_condition.hpp"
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
using namespace a0::phase0::experimental;

struct FactoryStage {
    enum class StillCloseProgress { waiting, closed, failed };
    struct View {
        std::array<std::wstring, 2> ids;
        AgentCondition condition;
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
private:
    fs::path parent_, path_;
};

void PreflightThroughHeldCapture() {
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
        Check(phase == ProductCaptureSession::Preflight, "unapproved settings never open an exposure session");
        const std::size_t index = alias == "CAM-A" ? 0 : 1;
        return WpdAgentStillPort{
            [&, index](auto* command) { return body[index].Emulate(command); },
            [] { return true; },
            [&, index] { ++closed[index]; return true; }};
    };
    const auto result = RunWpdAgentStillCapture(request, io, root, holds, control);
    Check(result.settings && result.settings->bodies[0] == result.settings->bodies[1] &&
        result.settings->bodies[0][3] == std::vector<unsigned char>{1}, "both WPD preflights returned genuine setting bytes");
    Check(closed == std::array<unsigned, 2>{1, 1} && body[0].shutters == 0 && body[1].shutters == 0 &&
        result.result.camera_side == WpdAgentV3CameraSide::NotSent && !result.may_restart,
        "unapproved settings close both cameras and send no shutter");
    Check(ReadCameraHolds(holds, location, aliases, digest).holds.empty(), "fully observed nonshooting preflight clears its marks");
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
        PreflightThroughHeldCapture();
        ProjectVerifiedComposite();
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 capture contracts: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
