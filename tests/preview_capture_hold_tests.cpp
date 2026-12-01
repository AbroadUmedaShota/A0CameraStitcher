#include "a0/phase0/experimental/preview_capture_holds.hpp"
#include "a0/phase0/experimental/wpd_capture_registration_digest.hpp"
#include "record_root_test_seam.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
using namespace a0::phase0::experimental;
const std::string kMap(64, 'a');
const std::string kChangedMap(64, 'b');

void Check(bool condition, const char* sentence) {
    if (!condition) throw std::runtime_error(sentence);
}

class Sandbox final {
public:
    Sandbox() : parent_(fs::absolute(fs::temp_directory_path()).lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = parent_ / ("a0-window-hold-" + std::to_string(stamp));
        Check(fs::create_directory(directory_), "test folder is exclusive");
        records::test_seam::SetKnownFolderBase(directory_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }
    ~Sandbox() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-window-hold-")) {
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

void PrepareUsingAgent(CameraHoldSession& agent, const records::HoldsLocation& location) {
    const auto state = ReadCameraHolds(agent, location, kPreviewCaptureHoldAliases, kMap);
    Check(state.holds_readable && state.holds.size() == 1 &&
        state.holds.front().kind == CameraHoldKind::records_missing, "new homes start with missing hold records");
    const auto& hold = state.holds.front();
    Check(ReleaseCameraHold(agent, location, kPreviewCaptureHoldAliases, kMap, hold.hold_serial, false, true,
        hold.recovery) == ReleaseCameraHoldResult::released, "Agent acknowledges clean startup");
}

void WindowAndAgentUseTheSameHolds() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    (void)records::EnsureRootFolders(root);
    const auto location = records::HoldsLocation::From(root);
    CameraHoldSession window;
    unsigned invoked = 0;
    const auto never_capture = [&] {
        ++invoked;
        return VerifiedStillPair{};
    };
    const auto project = [](const VerifiedStillPair& pair) { return PreviewHoldFacts(pair); };
    const auto missing = RunPreviewHeldCapture(window, location, kMap, never_capture, project);
    Check(missing.status == HeldPairCaptureResult::camera_hold && !missing.capture && invoked == 0,
        "pair and calibration entry refuse the missing layout before camera I/O");

    CameraHoldSession agent;
    PrepareUsingAgent(agent, location);
    const auto captured = RunPreviewHeldCapture(window, location, kMap, [&] {
        ++invoked;
        CameraHoldSession observer;
        const auto marks = ReadCameraHolds(observer, location, kPreviewCaptureHoldAliases, kMap);
        Check(marks.holds.size() == 2, "both marks exist before the window can send a command");
        VerifiedStillPair pair;
        pair.holds[0] = {.alias = "CAM-A", .original_published_and_verified = true, .notification_read_complete = true};
        pair.holds[1] = {.alias = "CAM-B", .authorized_import_incomplete = true};
        return pair;
    }, project);
    Check(invoked == 1 && captured.capture && captured.holds.holds.size() == 1 &&
        captured.holds.holds.front().alias == "CAM-B", "incomplete window import leaves only B held");
    CameraHoldSession restarted_agent;
    const auto after_window = ReadCameraHolds(restarted_agent, location, kPreviewCaptureHoldAliases, kMap);
    Check(after_window.holds.size() == 1 && after_window.holds.front().alias == "CAM-B" &&
        after_window.holds.front().recovery == CameraHoldRecovery::power_cycle_and_card_check,
        "Agent reopened on the same bytes must keep the window's uncertain outcome held");
    const auto changed = RunPreviewHeldCapture(window, location, kChangedMap, never_capture, project);
    Check(changed.holds.holds.size() == 1 && changed.holds.holds.front().kind == CameraHoldKind::registration_changed && invoked == 1,
        "the window cannot expose after the map changes with holds present");
    Check(RunHeldPairCapture(restarted_agent, location, kPreviewCaptureHoldAliases, kMap, [&] {
        ++invoked;
        return std::vector<CaptureHoldSignals>{};
    }) == HeldPairCaptureResult::camera_hold && invoked == 1, "Agent capture is blocked after window failure");

    const auto hold = after_window.holds.front();
    Check(ReleaseCameraHold(restarted_agent, location, kPreviewCaptureHoldAliases, kMap, hold.hold_serial,
        false, true, hold.recovery) == ReleaseCameraHoldResult::released, "only the simulated Agent acknowledges recovery");
    const auto agent_capture = RunHeldPairCapture(restarted_agent, location, kPreviewCaptureHoldAliases, kMap, [] {
        return std::vector<CaptureHoldSignals>{
            {.alias = "CAM-A", .card_image = true},
            {.alias = "CAM-B", .shutter_not_sent = true, .notification_read_complete = true}};
    });
    Check(agent_capture == HeldPairCaptureResult::completed, "Agent retains its card recovery state");
    const auto blocked_by_agent = RunPreviewHeldCapture(window, location, kMap, never_capture, project);
    Check(!blocked_by_agent.capture && invoked == 1 &&
        std::ranges::any_of(blocked_by_agent.holds.holds, [](const auto& entry) {
            return entry.alias == "CAM-A" && entry.kind == CameraHoldKind::card_check;
        }), "window shares Agent card notice without an exposure");
    const auto single = RunPreviewHeldCapture(window, location, kMap, [&] {
        ++invoked;
        return VerifiedStillOriginal{};
    }, [](const VerifiedStillOriginal& original) { return PreviewHoldFacts(original, 0); });
    Check(!single.capture && invoked == 1, "the single-shot entry shares the same hold");

    fs::rename(root.Path() / "holds", root.Path() / "holds-test-aside");
    { std::ofstream regular_file(root.Path() / "holds"); regular_file.put('x'); }
    const auto unreadable = RunPreviewHeldCapture(window, location, kMap, never_capture, project);
    Check(!unreadable.holds.holds_readable && !unreadable.capture && invoked == 1,
        "an unreadable hold layout admits no window capture");
}

void SingleShotFactsKeepTheOtherCameraClean() {
    const Sandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    (void)records::EnsureRootFolders(root);
    const auto location = records::HoldsLocation::From(root);
    CameraHoldSession agent;
    PrepareUsingAgent(agent, location);
    CameraHoldSession window;
    const auto capture = RunPreviewHeldCapture(window, location, kMap, [] {
        VerifiedStillOriginal original;
        original.published = true;
        original.holds.notification_read_complete = true;
        original.holds.authorized_import_incomplete = true;
        return original;
    }, [](const VerifiedStillOriginal& original) { return PreviewHoldFacts(original, 1); });
    Check(capture.capture && capture.capture->published && capture.holds.holds.empty(),
        "the single-shot guard clears the untouched camera and the verified import");
}

void MapHashUsesExactValidatedBytes() {
    const auto text = "{\"CAM-A\":\"" + kMap + "\",\"CAM-B\":\"" + kChangedMap + "\"}";
    const std::vector<unsigned char> bytes(text.begin(), text.end());
    auto with_newline = bytes;
    with_newline.push_back('\n');
    const auto first = capture_registration_detail::Parse(bytes);
    const auto second = capture_registration_detail::Parse(with_newline);
    Check(first && second && first->identities == second->identities && first->map_sha256 == a0::phase0::Sha256Hex(bytes) &&
        first->map_sha256 != second->map_sha256, "valid aliases and their exact-byte hash come from one read");
    const auto duplicate = "{\"CAM-A\":\"" + kMap + "\",\"CAM-B\":\"" + kMap + "\"}";
    Check(!capture_registration_detail::Parse({duplicate.begin(), duplicate.end()}), "the map cannot bind the same body twice");
}

void WindowCannotRelease(const fs::path& source) {
    for (const auto name : {"src/phase0/experimental/wpd_dual_preview_main.cpp",
             "src/phase0/experimental/wpd_dual_preview_camera.hpp", "src/phase0/experimental/wpd_dual_preview_ui.hpp",
             "src/phase0/experimental/wpd_recalibration_ui.hpp", "src/phase0/include/a0/phase0/experimental/preview_capture_holds.hpp"}) {
        std::ifstream input(source / name, std::ios::binary);
        Check(input.good(), "could read the window source");
        const std::string content{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        Check(content.find("ReleaseCameraHold(") == std::string::npos, "the window has no capture-release call");
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        Check(argc == 2, "expected source folder");
        WindowAndAgentUseTheSameHolds();
        SingleShotFactsKeepTheOtherCameraClean();
        MapHashUsesExactValidatedBytes();
        WindowCannotRelease(argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Preview capture hold contracts: " << error.what() << '\n';
        return 1;
    }
}
