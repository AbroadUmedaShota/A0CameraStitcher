// The position that the stage 2 session drew the live C with is the position that the capture's JPEG is made with, through the functions that
// the product Agent calls (no mapping is made again in this file). The stage 2 session runs as in agent_stage2_harness.hpp (fake cameras, a settings
// folder with a condition v3 made by the development tool, 640 x 424 frames); a press is sent the way the pipe sends it; the frozen view is taken
// with FreezeStillView(the serial of the picture that was on the screen), the setup of the capture with CaptureSetupFromFrozenView, the capture
// itself with RunWpdAgentStillCapture on two fake bodies that hold full-size originals with a pattern in them, and the answer of the capture is
// given back to the frozen runtime with ApplyVerifiedReview, as the Agent's job does. Then Live is started again, as the host does.
//
//  - A position P that hand steps made (two different sets of steps in the normal mount, one in the turned mount) and the condition's own position
//    after the steps are taken back to zero: the baked mapping of the picture on the screen, the grant, the position that the setup carries, the
//    position and the level's mapping in the saved report are one mapping (the sign of a zero is not compared across the report; every other
//    bit is), the level is "confirmed" (G4 for the condition's own position), the report has no last resort, and the capture's JPEG is the JPEG
//    that the development window's assembly makes of the same originals and the same grant. That assembly calls ComposePairWithSelection (with the
//    declaration that its live view takes a corrected position, as the window gives it) and the position that ConfirmedPositionOfGrant makes of
//    the grant. That function is the shared one of live_capture_handoff.hpp, which the window and the Agent both call; a copy of it is kept here
//    as the expected form, the body of the shared function is read as a file against the copy, the window's source is read to see that it holds
//    no definition of its own and calls the shared function, and the copy and the shared function are compared on every grant of every scene.
//  - A capture given no position makes another JPEG than a hand position gives: the comparison sees the position.
//  - The remake of a capture's composite from its two saved photos (#445), through what the capture leaves for it: with the capture's own
//    position it is the capture's JPEG; with one more hand step it is the JPEG of the window's whole composition at that position and the JPEG
//    of a capture made after the same step on the live view.
//  - After the capture: the frozen runtime is free, P, its serial, its source and the amounts are as they were, the next StartLive carries P, and
//    the picture that is drawn then is baked with the mapping that the JPEG was made with.
//  - A freeze with a serial that is not the one of the picture on the screen (older or not yet reached) gives nothing and holds nothing. A press
//    that has not entered when the capture asks for the position is not in it: the position is the drawn one, the press is counted as not entered,
//    and what the check of that press finds afterwards does not move P.
//  - A hand position with a carried paper height that moves the seam outside camera B's image gives a composite of the condition's mapping at the
//    level G4, with the position kept in the report as given, the check saying it was not used, the reasons of the level in the result's warning,
//    and the window's assembly agrees. P in the live runtime is kept.
//  - A condition calibrated with CAM-B at the left (a record v4 with a profile 2.1.0, the condition's own placement, not provisional): the
//    condition's own position and a hand position after three steps go through the same chain and the same checks; the JPEG's mapping changes
//    between the two by the change of the live C's mapping; each report is v14 with that placement, and its confirmed position names CAM-B, the
//    camera at the left, as the reference.
//  - Conditions calibrated with the cameras turned by quarter turns (a record v4 with the condition's own placement, not provisional): both cameras a
//    quarter, both cameras three quarters, a quarter at the left with three at the right and three at the left with a quarter at the right (the two
//    sides differ by a half turn), each with CAM-A at the left and with CAM-B at the left, and one placement in which only one camera is turned by a
//    half turn (CAM-A at the left not turned, CAM-B at the right a half turn). Each goes through the same chain and the same checks as the scene with CAM-B at the left:
//    the condition's own position and a hand position after three steps; the JPEG's mapping changes between the two by the change of the live C's
//    mapping, member by member; each report is v14 with that placement and those counts, and the live log's position lines name the camera at the
//    left as the reference and the one at the right as the target.
//  - Positions estimated from the Live View (#437; the scripted entrance of the harness stands in for the estimate): the estimate at the start
//    (auto-start), the one of the button "自動調整" (auto-button) and the button over a hand position are each said on the pipe with their source
//    and serial and go into the JPEG as a hand position does, by the same checks.
//  - An estimate that runs when a pair capture begins: the capture is given the position before the estimate, its JPEG is the JPEG of that
//    position, the estimate's result comes in afterwards and is dropped. A capture whose JPEG is applied ends the ask (the next Live session runs
//    no estimate); a capture that ends with no JPEG leaves it, and the next Live session runs it once, and that position is what the next JPEG is
//    made with (live_placement.hpp, BeginCapture and ApplyCapture).
//  - Hand steps from an estimated position, then "自動に戻す": P is the estimate's position again to the bit, with its source auto-start and the
//    next serial, and the JPEG made there is the JPEG made at the estimated position before the hand steps.
//  - A control: a copy of the script whose pose is moved across the other axis makes another JPEG at the start of the same condition, made with
//    the moved pose (the comparisons above see the estimated position).
//
// A position that the photos correct (the second half of the file; the first half above uses originals that hold no scene, so no estimate is
// made on them and the photo correction has nothing to say). The originals of these scenes show one drawing in the strip around the overlap, as
// each camera's own projection of the profile sees it (the side-by-side rig of pair_review_synthetic.hpp); the copy that camera B sees is moved
// by a few tenths of a millimetre, as when a drawing is put in place of the one the condition was made with, so the estimate on the originals
// finds a position that is not the one the live C was drawn with. The conditions are made by the development tool, with a registration policy of
// this file (its seam gate guard band is below its line, as the photo correction needs; the first half's policy is not), with the lower limit of
// the seam difference that the photo correction needs (a number of this file, not a product value) or without it.
//  - Swapped drawing, P is the condition's own position: the capture's level is photo-corrected, the photo correction's outcome is "corrected",
//    the JPEG's mapping is the corrected mapping of the report and is not the mapping the live C was drawn with, the JPEG is another JPEG than
//    the one that the given position alone makes, and it is the JPEG that the development window's assembly makes with its declaration true.
//  - After that capture: the frozen runtime takes the corrected mapping and waits (P, its serial, its source and its amounts are as they were);
//    the next StartLive draws the corrected mapping, bit for bit the JPEG's, and P becomes it with the source after-capture and the serial
//    one more; the pipe's serial is that serial.
//  - Capturing again, with the same originals: the capture is given that P (after-capture, the new serial), the position is kept (the
//    photos agree with it) and the JPEG is made with the same mapping.
//  - Another drawing, P is the after-capture position (not by hand, so the photos may correct it again): corrected again, with another mapping.
//    Live is started late after this capture, as when the result is kept on the screen (#449): the corrected mapping waits while Live is
//    stopped, and the first settled picture after the start is baked with it and carries the serial one more.
//  - Hand position, the same originals as the first scene: not corrected ("kept-by-hand"); P is not moved and the JPEG has the hand position.
//  - A condition without the lower limit, the same originals: not corrected ("kept-not-enabled"). The scenes that expect a correction say
//    plainly when the capture did not correct, and why (a condition without the limit and a capture that does not declare that its live view
//    takes the position are told apart), and the file ends with a count of the scenes that expected a correction against those that got one.
//  - The photo correction after a position estimated from the Live View (#437, a condition of these scenes with registration.live and the
//    scripted entrance): the estimate at the start is not a hand position, so the photos correct it (after-capture, the serial one more, no
//    estimate is asked for by it); a hand step from there is kept ("kept-by-hand") and P stays where the hand put it.
// Everything is synthetic. No camera, no pipe, no window. Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
#include "agent_stage2_harness.hpp"

#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/phase0/experimental/live_capture_handoff.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "record_root_test_seam.hpp"
#include "rig_turn_cases.hpp"
#include "similarity_scene.hpp"
#include "wpd_still_fake.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace records = a0::phase0::record_store;
namespace render = a0::m2::render;
namespace synthetic = a0::phase0::experimental::pair_synthetic;
namespace product = a0::phase0::experimental::wpd_agent_product_still_detail;

namespace {

void Must(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// ---------------------------------------------------------------------------------------------------------------------
// Values. A report is written in text and read back, and a zero may come back with another sign; every other bit is compared.
// ---------------------------------------------------------------------------------------------------------------------
bool SameNumber(double a, double b) { return BitsOf(a) == BitsOf(b) || (a == 0 && b == 0); }
bool SamePoseValue(const a0::m2::experimental::content_registration::PoseParameters& a,
    const a0::m2::experimental::content_registration::PoseParameters& b) {
    return SameNumber(a.rx_deg, b.rx_deg) && SameNumber(a.ry_deg, b.ry_deg) && SameNumber(a.rz_deg, b.rz_deg) && SameNumber(a.tx_mm, b.tx_mm) &&
        SameNumber(a.ty_mm, b.ty_mm) && SameNumber(a.tz_percent, b.tz_percent);
}
bool SameSurfaceValue(const m2::SurfacePlane& a, const m2::SurfacePlane& b) {
    return SameNumber(a.h0_mm, b.h0_mm) && SameNumber(a.slope_x, b.slope_x) && SameNumber(a.slope_y, b.slope_y);
}
bool SameMappingValue(const m2::RegisteredMapping& a, const m2::RegisteredMapping& b) {
    return SamePoseValue(a.pose, b.pose) && SameSurfaceValue(a.surface, b.surface) && a.parallax.has_value() == b.parallax.has_value();
}
bool SamePositionValue(const m2::ConfirmedPosition& a, const m2::ConfirmedPosition& b) {
    return SameMappingValue(a.mapping, b.mapping) && a.source == b.source && a.serial == b.serial && a.condition_sha256 == b.condition_sha256 &&
        a.base_source == b.base_source && a.manual_entered == b.manual_entered;
}
bool SameCheckValue(const std::optional<m2::ConfirmedPositionCheck>& a, const std::optional<m2::ConfirmedPositionCheck>& b) {
    if (a.has_value() != b.has_value()) return false;
    if (!a) return true;
    if (a->used != b->used || a->seam_difference_px.has_value() != b->seam_difference_px.has_value()) return false;
    return !a->seam_difference_px || SameNumber(*a->seam_difference_px, *b->seam_difference_px);
}

// P as the position machine of the runtime holds it.
struct PositionSnapshot {
    m2::RegisteredMapping mapping;
    std::uint64_t serial{};
    LivePlacementSource source{LivePlacementSource::fixed_condition};
    std::optional<m2::HandCounts> entered;
};
PositionSnapshot SnapshotOf(LiveRegistrationRuntime& runtime) {
    const auto view = runtime.Status().placement;
    return {view.mapping, view.serial, view.source, view.hand_entered};
}
bool SameSnapshot(const PositionSnapshot& a, const PositionSnapshot& b) {
    return SameMappingBits(a.mapping, b.mapping) && a.serial == b.serial && a.source == b.source && a.entered == b.entered;
}

// ---------------------------------------------------------------------------------------------------------------------
// The window's conversion of a grant into the position that a capture is given (a copy of ConfirmedPositionOfGrant of the development window,
// which is part of the window's translation unit and cannot be included), and the check that the copy is still that function.
// ---------------------------------------------------------------------------------------------------------------------
m2::ConfirmedPositionSource WindowConfirmedSourceOf(LivePlacementSource source) {
    const auto parsed = m2::ParseConfirmedPositionSource(LivePlacementSourceCode(source));
    if (!parsed) throw std::logic_error("a position source that the report does not know");
    return *parsed;
}
m2::ConfirmedPosition WindowConfirmedPositionOfGrant(const LivePlacementGrant& grant) {
    m2::ConfirmedPosition position;
    position.mapping = grant.mapping;
    position.source = WindowConfirmedSourceOf(grant.source);
    position.serial = grant.serial;
    position.condition_sha256 = grant.condition_sha256;
    if (grant.base_source) position.base_source = WindowConfirmedSourceOf(*grant.base_source);
    position.manual_entered = grant.hand_entered;
    return position;
}
std::string WithoutSpaces(const std::string& text) {
    std::string out;
    for (const char c : text) if (c != ' ' && c != '\t' && c != '\r' && c != '\n') out += c;
    return out;
}
// The text of a function from its head up to the end of its body, with the comments and the spaces taken out; empty when the head is not there once.
std::string BodyOf(const std::string& flat_source, const std::string& flat_head, const std::string& flat_end) {
    const auto at = flat_source.find(flat_head);
    if (at == std::string::npos || flat_source.find(flat_head, at + 1) != std::string::npos) return {};
    const auto end = flat_source.find(flat_end, at);
    return end == std::string::npos ? std::string{} : flat_source.substr(at, end + flat_end.size() - at);
}
void WindowConversionIsStillTheCopy(const fs::path& root_of_repository) {
    // The two functions live in the shared header that the window and the Agent both include. The copy above is read against their bodies there.
    // A header that no longer holds them (once each) is a failure, not a note: the position that every scene gives the window's assembly is made
    // by the shared function, and the copy is the only independent statement of what it has to make.
    const auto flat = WithoutSpaces(Source(root_of_repository, "src/phase0/include/a0/phase0/experimental/live_capture_handoff.hpp"));
    const auto function = BodyOf(flat, WithoutSpaces("ConfirmedPositionOfGrant(const LivePlacementGrant& grant){"), "returnposition;}");
    Expect(!function.empty(), "the shared header holds ConfirmedPositionOfGrant once");
    const auto expected = WithoutSpaces(
        "ConfirmedPositionOfGrant(const LivePlacementGrant& grant){ a0::m2::experimental::ConfirmedPosition position;"
        " position.mapping=grant.mapping; position.source=ConfirmedSourceOf(grant.source); position.serial=grant.serial;"
        " position.condition_sha256=grant.condition_sha256; if(grant.base_source)position.base_source=ConfirmedSourceOf(*grant.base_source);"
        " position.manual_entered=grant.hand_entered; return position;}");
    Expect(function == expected, "the shared header's ConfirmedPositionOfGrant is the function that this file copies");
    const auto source_of = BodyOf(flat, WithoutSpaces("ConfirmedSourceOf(LivePlacementSource source){"), "return*parsed;}");
    Expect(!source_of.empty(), "the shared header holds ConfirmedSourceOf once");
    const auto expected_source = WithoutSpaces(
        "ConfirmedSourceOf(LivePlacementSource source){ const auto parsed=a0::m2::experimental::ParseConfirmedPositionSource(LivePlacementSourceCode(source));"
        " if(!parsed)throw std::logic_error(\"a position source that the report does not know\"); return *parsed;}");
    Expect(source_of == expected_source, "the shared header's ConfirmedSourceOf is the function that this file copies");

    // The window keeps no definition of its own and gives its capture what the shared function makes of the grant; the Agent's Confirmed returns it.
    const auto window = WithoutSpaces(Source(root_of_repository, "src/phase0/experimental/live_placement_controls_ui.hpp"));
    Expect(Count(window, WithoutSpaces("ConfirmedPositionOfGrant(const LivePlacementGrant& grant){")) == 0 &&
            Count(window, WithoutSpaces("ConfirmedSourceOf(LivePlacementSource source){")) == 0,
        "the window holds no definition of the conversion of its own");
    Expect(Count(window, "position=ConfirmedPositionOfGrant(*begin.grant);") == 1, "the window's capture is given what the shared function makes of the grant");
    const auto agent = WithoutSpaces(Source(root_of_repository, "src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp"));
    Expect(Count(agent, "returnConfirmedPositionOfGrant(grant);") == 1, "the Agent's capture is given what the shared function makes of the grant");
}

// The Agent's capture passes its declaration (that its live view takes a position corrected from the photos) to the one call that makes the JPEG, and
// the declaration is the constant that this file's photo scenes read. A capture that declares nothing never corrects (the scenes would say so by
// the outcome "kept-not-enabled" on a condition that has the lower limit); this says it before any scene runs.
void AgentPassesItsDeclaration(const fs::path& root_of_repository) {
    const auto flat = WithoutSpaces(Source(root_of_repository, "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp"));
    Expect(Count(flat, WithoutSpaces("ComposePairWithSelection(request.setup.selection, parameters, std::nullopt, request.setup.position, true, agent_live_takes_photo_correction, assembled_only)")) == 1,
        "the Agent's capture gives ComposePairWithSelection its declaration, the constant agent_live_takes_photo_correction");
    Expect(Count(flat, WithoutSpaces("inline constexpr bool agent_live_takes_photo_correction = true;")) == 1, "the Agent's declaration is true");
}

// ---------------------------------------------------------------------------------------------------------------------
// Originals with a pattern in them: blocks of 8 x 8 pixels with a level each (the JPEG's own block size), so that a position that differs by a
// fraction of a source pixel draws other edges. Full size (7360 x 4912), as the profile's cameras fix it.
// ---------------------------------------------------------------------------------------------------------------------
std::uint32_t MixBlock(std::uint32_t bx, std::uint32_t by, std::uint32_t seed) {
    std::uint32_t h = bx * 73856093U ^ by * 19349663U ^ seed * 83492791U;
    h ^= h >> 13;
    h *= 0x5bd1e995U;
    h ^= h >> 15;
    return h;
}
render::BgrImage BlockPattern(std::uint32_t seed) {
    constexpr std::uint32_t kBlock = 8, kWidth = synthetic::kWidth, kHeight = synthetic::kHeight;
    render::BgrImage image{kWidth, kHeight, std::vector<std::uint8_t>(static_cast<std::size_t>(kWidth) * kHeight * 3)};
    const std::uint32_t blocks_x = (kWidth + kBlock - 1) / kBlock;
    std::vector<std::array<std::uint8_t, 3>> row(blocks_x);
    for (std::uint32_t by = 0; by * kBlock < kHeight; ++by) {
        for (std::uint32_t bx = 0; bx < blocks_x; ++bx) {
            const auto h = MixBlock(bx, by, seed);
            row[bx] = {static_cast<std::uint8_t>(40 + h % 176U), static_cast<std::uint8_t>(40 + (h >> 8) % 176U), static_cast<std::uint8_t>(40 + (h >> 16) % 176U)};
        }
        for (std::uint32_t y = by * kBlock; y < std::min(kHeight, (by + 1) * kBlock); ++y) {
            auto* out = &image.bgr[static_cast<std::size_t>(y) * kWidth * 3];
            for (std::uint32_t x = 0; x < kWidth; ++x) {
                const auto& colour = row[x / kBlock];
                out[x * 3] = colour[0];
                out[x * 3 + 1] = colour[1];
                out[x * 3 + 2] = colour[2];
            }
        }
    }
    return image;
}
std::array<std::vector<unsigned char>, 2> MakeOriginals(const fs::path& folder) {
    std::array<std::vector<unsigned char>, 2> bytes;
    for (std::uint32_t i = 0; i < 2; ++i) {
        const auto path = folder / (i == 0 ? "a.jpg" : "b.jpg");
        synthetic::WriteJpeg(path, BlockPattern(i + 1));
        bytes[i] = synthetic::ReadBytes(path);
        Must(!bytes[i].empty(), "a synthetic original was encoded");
    }
    Must(bytes[0] != bytes[1], "the two synthetic originals can be told apart");
    return bytes;
}

// ---------------------------------------------------------------------------------------------------------------------
// Two fake bodies, a record root in a folder of the test, and the capture of the product Agent (RunWpdAgentStillCapture) on them.
// ---------------------------------------------------------------------------------------------------------------------
struct CapturedPair {
    WpdAgentStillCaptureCompletion completion;
    std::optional<m2::SavedFixedCompositeRegistration> verified;   // what the host is given when the review is verified (what the job applies)
    m2::SavedStillReview saved;                                    // the report read back from its file
    std::string run_id;
};
struct WindowMade {
    std::string jpeg_sha256;
    m2::SavedStillReview saved;
};

class StillRig {
public:
    explicit StillRig(std::array<std::vector<unsigned char>, 2> originals)
        : folder_(PrepareFolder()), root_(records::TrustedRecordRoot::ForKnownFolder()), originals_(std::move(originals)) {
        (void)records::EnsureRootFolders(root_);
        const auto location = records::HoldsLocation::From(root_);
        const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
        const auto initial = ReadCameraHolds(holds_, location, aliases, digest_);
        Must(initial.holds_readable && initial.holds.size() == 1, "a new record root has its initial hold");
        const auto& hold = initial.holds.front();
        Must(ReleaseCameraHold(holds_, location, aliases, digest_, hold.hold_serial, false, true, hold.recovery) == ReleaseCameraHoldResult::released,
            "the initial hold is acknowledged");
        // The first run reads the bodies' settings and sends no shutter; the operator's approval of what it read is written.
        const auto first = Run(records::RunId::Check("run-100-1").value(), {}, false, nullptr);
        Must(first.settings && first.settings->bodies[0] == first.settings->bodies[1], "both bodies gave their settings");
        const auto approval = WpdAgentCaptureApprovalRecord(digest_, first.settings->bodies[0]);
        records::WriteApprovedSettingsExclusive(root_, std::vector<unsigned char>(approval.begin(), approval.end()),
            WpdAgentStillClock::now() + std::chrono::seconds{5});
    }
    ~StillRig() { RemoveAll(folder_); }
    StillRig(const StillRig&) = delete;
    StillRig& operator=(const StillRig&) = delete;

    // The capture of the Agent, with the setup that the frozen view gave. Nothing is returned when the capture did not end in a verified composite.
    std::optional<CapturedPair> Capture(const WpdAgentStillCaptureSetup& setup, const std::string& label) {
        const auto id = records::RunId::Check("run-100-" + std::to_string(++run_serial_)).value();
        CapturedPair captured;
        captured.run_id = id.Str();
        captured.completion = Run(id, setup, true, &captured.verified);
        const auto& result = captured.completion.result;
        if (!(result.kind == WpdAgentV3ResultKind::Composite && captured.verified && captured.completion.may_restart)) {
            std::string rows;
            for (const auto& row : result.rows) rows += " [" + row.kind + "] " + row.text;
            Expect(false, label + ": the capture ended in a verified composite:" + rows);
            return std::nullopt;
        }
        const auto report = root_.Path() / "pairs" / id.Str() / "review" / "uncalibrated-review.json";
        captured.saved = m2::LoadSavedStillReview(report);
        Expect(captured.saved.fixed_composite_registration.has_value() && captured.saved.pair_id == id.Str(), label + ": the saved report is the registered one of this capture");
        if (!captured.saved.fixed_composite_registration) return std::nullopt;
        return captured;
    }

    // The originals that the next captures take (the same two bodies, another drawing).
    void SetOriginals(std::array<std::vector<unsigned char>, 2> originals) { originals_ = std::move(originals); }
    // The originals that the bodies hold now, in alias order ([0] CAM-A, [1] CAM-B).
    const std::array<std::vector<unsigned char>, 2>& Originals() const { return originals_; }
    // The report that a capture of this rig wrote, by its run id.
    fs::path ReportOf(const std::string& run_id) const { return root_.Path() / "pairs" / run_id / "review" / "uncalibrated-review.json"; }

    // The development window's assembly of a composite from the same originals: ComposePairWithSelection with the position that the window
    // makes of its grant (given here), its own review folder, and a preview geometry of its own (the window's differ from the Agent's). The window
    // declares that its live view takes a position corrected from the photos (`takes_photo_correction`, true as the window gives it); a scene
    // may ask for the same call without the declaration, to see what the given position alone makes.
    std::optional<WindowMade> ComposeAsTheWindow(const WpdAgentStillCaptureSetup& setup, const unsigned view_width, const unsigned view_height,
        const m2::SavedStillReview& product_review, std::optional<m2::ConfirmedPosition> position, const std::string& label,
        bool takes_photo_correction = true) {
        const auto review_folder = folder_ / ("window-" + std::to_string(++window_serial_)) / "review";
        fs::create_directories(review_folder);
        m2::StillReviewRequest request;
        request.camera_a_original = product_review.camera_a_original;
        request.camera_b_original = product_review.camera_b_original;
        request.camera_a_sha256 = product_review.camera_a_sha256;
        request.camera_b_sha256 = product_review.camera_b_sha256;
        request.output_directory = review_folder;
        request.pair_id = "window-" + std::to_string(window_serial_);
        request.geometry = m2::PreviewReviewGeometry{view_width, view_height, view_width / 5U, 2, setup.geometry.revision + 1000U, setup.geometry.orientation};
        request.deadline = WpdAgentStillClock::now() + std::chrono::seconds{180};
        const auto composed = ComposePairWithSelection(setup.selection, request, std::nullopt, std::move(position), true, takes_photo_correction);
        Expect(composed.review.has_value(), label + ": the window's assembly made a composite: " + composed.detail);
        if (!composed.review) return std::nullopt;
        WindowMade made;
        made.jpeg_sha256 = composed.review->sha256;
        made.saved = m2::LoadSavedStillReview(composed.review->report);
        Expect(made.saved.fixed_composite_registration.has_value() && made.saved.jpeg_sha256 == made.jpeg_sha256, label + ": the window's report is the registered one");
        if (!made.saved.fixed_composite_registration) return std::nullopt;
        return made;
    }

private:
    static fs::path PrepareFolder() {
        const auto path = NewFolder("rig");
        records::test_seam::SetKnownFolderBase(path / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
        return path;
    }

    WpdAgentStillCaptureCompletion Run(const records::RunId& id, const WpdAgentStillCaptureSetup& setup, bool approved,
        std::optional<m2::SavedFixedCompositeRegistration>* verified) {
        WpdAgentStillCaptureRequest request{id, {"CAM-A", "CAM-B"}, digest_, WpdAgentStillClock::now() + std::chrono::seconds{180}, setup};
        WpdAgentStillCaptureControl control;
        std::array<Fake, 2> body;
        std::array<bool, 2> opened{};
        for (std::size_t i = 0; i < body.size(); ++i) {
            body[i].capture_setting = [](DWORD code) -> std::vector<unsigned char> {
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
            body[i].jpeg = originals_[i];
        }
        WpdAgentStillCaptureBoundaries io;
        io.current_registration_digest = [this] { return digest_; };
        // #458: the approval no longer stops a capture. A run without one is the run that only reads the settings: a settings write hold
        // rises when its first preflight opens, so both bodies are read and no exposure session is opened.
        bool write_hold = false;
        io.settings_write_hold = [&write_hold] { return write_hold; };
        if (verified) io.verified_review = [verified](const m2::SavedFixedCompositeRegistration& report) { verified->emplace(report); };
        io.open = [&](std::string_view alias, ProductCaptureSession phase) {
            Must(approved || phase == ProductCaptureSession::Preflight, "a run that only reads the settings never opens an exposure session");
            if (!approved) write_hold = true;
            Must(alias == "CAM-A" || alias == "CAM-B", "camera opening uses a registered alias");
            const std::size_t index = alias == "CAM-A" ? 0 : 1;
            Must(!opened[index], "each camera has only one active session");
            opened[index] = true;
            return WpdAgentStillPort{
                [&, index](auto* command) {
                    auto reply = body[index].Emulate(command);
                    DWORD command_id{};
                    if (body[index].current_operation == 0x1009 && reply.results &&
                        command->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &command_id) == S_OK &&
                        command_id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid) {
                        // The shared fake uses three-byte chunks for small protocol tests; an original is large.
                        Must(reply.results->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64 * 1024) == S_OK,
                            "synthetic object returns a practical transfer chunk size");
                    }
                    return reply;
                },
                [&, index] { return opened[index]; },
                [&, index] { opened[index] = false; return true; }};
        };
        return RunWpdAgentStillCapture(request, io, root_, holds_, control);
    }

    fs::path folder_;
    records::TrustedRecordRoot root_;
    CameraHoldSession holds_;
    std::string digest_{std::string(64, 'a')};
    std::array<std::vector<unsigned char>, 2> originals_;
    int run_serial_{1};
    int window_serial_{0};
};

// ---------------------------------------------------------------------------------------------------------------------
// ---------------------------------------------------------------------------------------------------------------------
// One capture of the Agent from the picture that is on the screen, and everything that it has to agree with.
// ---------------------------------------------------------------------------------------------------------------------
struct CaptureOptions {
    m2::GeometryLevel level{m2::GeometryLevel::confirmed};
    bool settle{true};                        // wait for the hand lane to be quiet first (not when a press is held on purpose)
    bool control{false};                      // also assemble with no position, and see that it is another JPEG
    bool refuse{false};                       // give the capture a position that its cover check refuses
    std::function<void()> after_freeze;       // called right after the view is frozen
    // The photo correction. `corrected`: the photos are expected to move the position (the level is photo-corrected, the outcome is "corrected");
    // the capture that does not correct says so, and why, and the scene ends there. `outcome`: when not empty, the outcome code that the report
    // has to carry (the scenes that must not correct name the reason they do not).
    bool corrected{false};
    std::string outcome;
    // Also assemble as the window does but without its declaration, and see that the given position alone makes another JPEG (a corrected scene).
    bool control_given_position{false};
    // An estimate was running when the capture began (its result is dropped). After the answer and the restart of Live, the chain stops before it
    // looks at P of the next session: whether that session runs the estimate is the scene's to say (it depends on the answer).
    bool estimate_dropped{false};
    // Live stays stopped for a while after the answer, as when the result is kept on the screen (#449), before it is started again. The stage 3
    // session, which keeps the one start and sends it when the result is put away, is not in this file: here the start is only sent later.
    bool live_stays_stopped{false};
};
struct CaptureAgreement {
    bool ok{false};
    PositionSnapshot given;                   // P just before the freeze
    m2::RegisteredMapping drawn;              // the mapping that the picture on the screen was baked with
    std::string jpeg_sha256;
    unsigned unentered{};
    std::string outcome;                      // the photo correction's outcome in the report ("none": the report has no record of it)
    m2::RegisteredMapping jpeg_mapping;       // the mapping of the JPEG (the report's level)
    std::optional<PositionSnapshot> after;    // P of the session after the capture, once it is drawn (a corrected scene)
    // For the scene of the remake: what the capture left for remaking its composite, its run folder, its report and its run id, the setup it was
    // given and the size of the view that the window's assembly is called with. Set when the capture ended in a verified composite, before its
    // answer is given back.
    std::optional<WpdAgentRemakeBasis> remake;
    std::optional<records::RecordRun> run;
    m2::SavedStillReview saved;
    std::string run_id;
    std::optional<WpdAgentStillCaptureSetup> setup;
    unsigned view_width{}, view_height{};
};

const WpdAgentV3Warning* FindWarning(const WpdAgentV3Result& result, WpdAgentV3WarningCode code) {
    for (const auto& warning : result.warnings) if (warning.code == code) return &warning;
    return nullptr;
}
// A row of the kind with exactly this text (the kind can have several rows: the registration rows are one per sentence).
bool HasRow(const WpdAgentV3Result& result, const std::string& kind, const std::string& text) {
    for (const auto& row : result.rows) if (row.kind == kind && row.text == text) return true;
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// The photo correction as the report says it, and the words for a capture that did not correct.
// ---------------------------------------------------------------------------------------------------------------------
// A number of this file, not a product value: the lower limit of the seam difference (output px) that the conditions of the photo scenes carry.
constexpr double kMadeUpLowerLimitPx = 0.5;
constexpr const char* kMadeUpLowerLimitText = "0.5";

bool SameCorrectionValue(const std::optional<m2::PhotoCorrectionRecord>& a, const std::optional<m2::PhotoCorrectionRecord>& b) {
    if (a.has_value() != b.has_value()) return false;
    if (!a) return true;
    if (a->outcome != b->outcome || a->minimum_difference_px != b->minimum_difference_px || a->corrected_mapping.has_value() != b->corrected_mapping.has_value())
        return false;
    return !a->corrected_mapping || SameMappingValue(*a->corrected_mapping, *b->corrected_mapping);
}

// Why a capture left the position as it was: the row of the decision that held (photo_correction.hpp), in words.
std::string ReasonOfOutcome(const std::string& outcome) {
    static const std::pair<const char*, const char*> reasons[] = {
        {"not-given", "the capture was not given a position of this condition"},
        {"kept-not-enabled", "the capture has no usable lower limit (the condition carries none, or the capture did not declare that its live view takes the position)"},
        {"kept-by-hand", "the position was set by hand"},
        {"kept-estimate-not-verified", "the estimate on the originals is missing or not trusted, or gave no mapping or no difference"},
        {"kept-beyond-range", "the estimate is beyond the condition's range"},
        {"kept-difference-within-band", "the seam difference is not above the lower limit"},
        {"kept-gate-unmeasured", "the seam gate has no maximum on the given position, or its lines are not usable"},
        {"kept-gate-within-line", "the seam gate on the given position is within its line"},
        {"kept-time-budget", "the time plan of the capture has no stage for a remake"},
        {"kept-remade-unmeasured", "the seam gate on the remade composite has no maximum"},
        {"kept-no-improvement", "the remade composite is not better than the first one"},
        {"none", "the report holds no record of the photo correction"},
    };
    for (const auto& [code, text] : reasons) if (outcome == code) return text;
    return "an outcome that this file does not know";
}
// The sentence for a scene that expected a correction and did not get one. "The capture did not correct" is told apart from every way the
// correction can be wrong: it names the outcome and the row's reason, and, for "kept-not-enabled", whether the condition has the lower limit
// (then it is the capture's declaration that is missing: agent_live_takes_photo_correction) or not.
std::string DidNotCorrect(const std::string& outcome, bool condition_has_the_limit, const m2::SavedFixedCompositeRegistration& record) {
    std::string text = "the capture did not correct the position from the photos: outcome " + outcome + " (" + ReasonOfOutcome(outcome) + ")";
    if (outcome == "kept-not-enabled") {
        text += condition_has_the_limit
            ? std::string("; the condition carries the lower limit, so the capture's declaration is what is missing (agent_live_takes_photo_correction is ") +
                (agent_live_takes_photo_correction ? "true" : "false") + ")"
            : std::string("; the condition carries no lower limit");
    }
    const auto sentence = PhotoCorrectionText(record);
    if (!sentence.empty()) text += "; the report says: " + sentence;
    return text;
}

// The scenes that expected a correction, and the ones that got it (the count at the end of the photo scenes).
int scenes_expecting_a_correction = 0, scenes_that_corrected = 0;

// ---------------------------------------------------------------------------------------------------------------------
// The waits of this file, with P read as the product's pipe reads it. The product's state (the stage 3 session) says the placement of the
// position machine (PlacementOf of the session's PlacementView), which can say after-capture. The stage 2 state, which the waits of the shared
// harness compare the picture with, cannot: it says no source and serial 0 for an after-capture position, so a wait on it never ends once the
// photos corrected P. For the condition's position and a hand position the two say the same serial.
// ---------------------------------------------------------------------------------------------------------------------
WpdAgentV3Placement PipePlacement(Agent& agent) { return wpd_agent_v3_session_detail::PlacementOf(agent.session.PlacementView()); }
// StartAndDraw of the harness: starts Live and waits until a picture of P is out, P as the product's pipe says it. Returns the picture.
std::optional<WpdAgentV2CompositeFramePayload> StartAndDrawOnThePipe(Agent& agent) {
    Expect(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted", "StartLive is accepted");
    std::optional<WpdAgentV2CompositeFramePayload> picture;
    const bool drawn = PumpUntil(agent, [&] {
        picture = CompositeFrame(agent);
        const auto placement = PipePlacement(agent);
        return picture && placement.source != WpdAgentV3PlacementSource::None && picture->placement_serial == placement.serial;
    });
    if (!drawn) {
        const auto state = State(agent);
        std::string rows;
        for (const auto& row : state.composite.rows) rows += " [" + row.kind + "] " + row.text;
        Expect(false, "a picture of P is drawn after StartLive: status=" + std::string(WpdAgentV2CompositeStatusName(state.composite.status)) +
            " serial=" + std::to_string(PipePlacement(agent).serial) + " picture=" + (picture ? std::to_string(picture->placement_serial) : std::string("none")) + rows);
    }
    return picture;
}
// SettledNow of the harness: waits until the hand lane is quiet and the picture on the pipe was drawn with the P that is now, P as the
// product's pipe says it. Returns the serial.
std::optional<std::uint32_t> SettledOnThePipe(Agent& agent) {
    std::optional<std::uint32_t> serial;
    const bool ok = PumpUntil(agent, [&] {
        const auto placement = PipePlacement(agent);
        const auto picture = CompositeFrame(agent);
        if (agent.session.HandBusy() || placement.source == WpdAgentV3PlacementSource::None || !picture || picture->placement_serial != placement.serial)
            return false;
        serial = placement.serial;
        return true;
    }, 30000);
    return ok ? serial : std::nullopt;
}

CaptureAgreement CaptureHere(Agent& agent, StillRig& rig, const std::string& label, const CaptureOptions& options) {
    CaptureAgreement agreement;
    if (options.settle) Expect(SettledOnThePipe(agent).has_value(), label + ": the picture on the screen is of P");
    const auto runtime = agent.session.PositionRuntime();
    const auto picture = agent.session.LastPicture();
    Expect(runtime != nullptr && picture.has_value() && picture->plan != nullptr && picture->plan->live != nullptr, label + ": there is a picture of P with its plan");
    if (!runtime || !picture || !picture->plan || !picture->plan->live) return agreement;
    agreement.given = SnapshotOf(*runtime);
    agreement.drawn = picture->plan->live->baked;
    Expect(picture->placement_serial == agreement.given.serial && SameMappingBits(agreement.drawn, agreement.given.mapping),
        label + ": the picture on the screen is baked with P and carries its serial");

    // The freeze, with the serial of the picture that is on the screen (the press of the host carries it).
    std::optional<Session::StillView> view;
    const auto seen = static_cast<std::uint32_t>(agreement.given.serial);
    Expect(PumpUntil(agent, [&] { view = agent.session.FreezeStillView(seen); return view.has_value(); }, 20000), label + ": the picture on the screen can be frozen");
    if (!view) return agreement;
    const auto release = [&] {
        agent.session.EndStillClose();
        if (view->runtime) view->runtime->EndCapture();
    };
    agreement.unentered = view->unentered_presses;
    if (options.after_freeze) options.after_freeze();
    Expect(view->runtime == runtime && view->grant.has_value() && view->drawn != nullptr && view->drawn->live != nullptr, label + ": the view has the runtime, a grant and the drawn plan");
    if (!view->grant || !view->drawn || !view->drawn->live) { release(); return agreement; }
    const auto& grant = *view->grant;
    Expect(grant.serial == agreement.given.serial && grant.source == agreement.given.source && grant.hand_entered == agreement.given.entered &&
            SameMappingBits(grant.mapping, agreement.given.mapping) && SameMappingBits(view->drawn->live->baked, agreement.given.mapping),
        label + ": the grant is P as it was drawn, with its serial, source and amounts");
    Expect(runtime->Status().placement.capturing, label + ": P is held for the capture");
    // The copy of the conversion and the shared function make one position of this grant (the text of the shared function is read in main).
    Expect(SamePositionValue(WindowConfirmedPositionOfGrant(grant), ConfirmedPositionOfGrant(grant)), label + ": the copy of the conversion and the shared function make one position of the grant");

    // The Live View is closed, as the host does before the shutter.
    Expect(agent.session.BeginStillClose(), label + ": the Live View is asked to stop for the capture");
    auto progress = Session::StillCloseProgress::waiting;
    (void)PumpUntil(agent, [&] { progress = agent.session.PollStillClose(); return progress != Session::StillCloseProgress::waiting; }, 30000);
    Expect(progress == Session::StillCloseProgress::closed, label + ": the Live View is closed");
    if (progress != Session::StillCloseProgress::closed) { release(); return agreement; }

    auto setup = product::CaptureSetupFromFrozenView(view->condition, view->drawn.get(), view->grant);
    // As the product's freeze does: the result's rows name "自動調整" exactly when the stage 2 session has the entrance of the estimate.
    setup.estimate_button = agent.session.EstimateConnected();
    Expect(setup.position.has_value() && SameMappingBits(setup.position->mapping, agreement.given.mapping) && setup.position->serial == agreement.given.serial &&
            setup.position->manual_entered == agreement.given.entered,
        label + ": the setup of the capture carries P");
    if (!setup.position || !view->condition.source.loaded_v3) { release(); return agreement; }
    LivePlacementGrant window_grant = grant;
    if (options.refuse) {
        // A hand step changes the pose and keeps the paper surface it inherited. The fixture policy admits
        // heights beyond its surface range. With this synthetic rig a flat surface at 100 mm moves B's
        // projection by about 50 mm on the document, taking the seam out of B while A still covers the output.
        setup.position->mapping.surface.h0_mm = 100.0;
        window_grant.mapping = setup.position->mapping;
        const auto& loaded = *view->condition.source.loaded_v3;
        const auto cover = m2::CheckRegisteredMappingCover(loaded.profile.parameters, setup.position->mapping,
            loaded.condition.seam.column, m2::kSeamBlendDesign, 1);
        Expect(!cover.seam_covered && cover.output_covered, label + ": only the seam loses cover at the supplied paper height");
    }

    auto captured = rig.Capture(setup, label);
    if (!captured) { release(); return agreement; }
    const auto& record = *captured->saved.fixed_composite_registration;
    const auto& registration = record.registration;
    const auto level_name = [](m2::GeometryLevel level) { return std::string(m2::GeometryLevelCode(level)); };
    agreement.outcome = registration.photo_correction ? registration.photo_correction->outcome : std::string("none");
    agreement.jpeg_mapping = registration.level.mapping;
    std::cerr << "  " << label << ": level " << level_name(registration.level.level) << ", photo correction " << agreement.outcome << ", serial "
              << agreement.given.serial << ", unentered presses " << agreement.unentered << std::endl;

    // The answer goes back to the frozen runtime, as the Agent's job does it (at the end of the capture, whatever it found).
    const auto give_the_answer_back = [&] {
        agent.session.EndStillClose();
        try {
            product::ApplyVerifiedReview(*view->runtime, *captured->verified);
        } catch (const std::exception& error) {
            Expect(false, label + ": the verified review is applied: " + error.what());
            view->runtime->EndCapture();
        }
    };

    // A scene that expects the photos to correct the position: when the capture did not, the scene says so and why, and goes no further (every
    // later line would only repeat it in the words of the JPEG and the live C).
    if (options.corrected) {
        ++scenes_expecting_a_correction;
        const auto& condition = view->condition.source.loaded_v3->condition;
        const bool corrected_here = agreement.outcome == "corrected";
        Expect(agent_live_takes_photo_correction, label + ": the Agent declares that its live view takes a position corrected from the photos");
        Expect(condition.registration.photo_correction.has_value() && condition.registration.photo_correction->minimum_seam_difference_px == kMadeUpLowerLimitPx,
            label + ": the condition of the scene carries the lower limit of the seam difference");
        Expect(corrected_here, label + ": " + (corrected_here ? std::string("the capture corrected the position from the photos")
                                                              : DidNotCorrect(agreement.outcome, condition.registration.photo_correction.has_value(), record)));
        if (!corrected_here) {
            give_the_answer_back();
            return agreement;
        }
        ++scenes_that_corrected;
        // The result has no row of a kind of its own for the photo correction: the report's sentence of it is one of the registration rows.
        const auto correction_text = wpd_agent_still_capture_detail::FitPipeTextOrEmpty(PhotoCorrectionText(record));
        Expect(captured->completion.result.record.photo_correction == WpdAgentV3PhotoCorrection::Corrected && !correction_text.empty() &&
                HasRow(captured->completion.result, "registration", correction_text),
            label + ": the capture's result says the photo correction in its record and in a registration row");
    }
    if (!options.outcome.empty()) {
        Expect(agreement.outcome == options.outcome, label + ": the photo correction's outcome is " + options.outcome + " (" + ReasonOfOutcome(options.outcome) + "), not " +
            agreement.outcome + " (" + ReasonOfOutcome(agreement.outcome) + ")");
        std::cerr << "  " << label << ": the position was not corrected from the photos, as the scene expects: " << ReasonOfOutcome(agreement.outcome) << std::endl;
    }

    // The report: the position as given, the level it was made at, and the mapping of the JPEG.
    Expect(registration.confirmed_position.has_value() && SamePositionValue(*registration.confirmed_position, *setup.position),
        label + ": the report holds the position that the capture was given, as it was given");
    Expect(registration.level.level == options.level, label + ": the level is " + level_name(options.level) + ", not " + level_name(registration.level.level));
    Expect(!registration.composite_fallback.has_value() && !registration.refused_position.has_value(), label + ": the report has no last resort and no refused position");
    if (options.corrected) {
        // A remade composite: the given position was measured against the estimate and was not what the JPEG was made with.
        Expect(registration.confirmed_check.has_value() && !registration.confirmed_check->used && registration.confirmed_check->seam_difference_px.has_value() &&
                *registration.confirmed_check->seam_difference_px > kMadeUpLowerLimitPx,
            label + ": the check says the given position was not used and the photos put it further from the estimate than the lower limit");
    } else {
        Expect(registration.confirmed_check.has_value() && registration.confirmed_check->used == (options.level == m2::GeometryLevel::confirmed),
            label + ": the check says the position was used exactly when the level is confirmed");
    }
    Expect(!registration.level.mapping.parallax.has_value(), label + ": the JPEG's mapping has no layer 2");
    if (options.corrected) {
        const auto& decided = *registration.photo_correction;
        Expect(decided.minimum_difference_px.has_value() && *decided.minimum_difference_px == kMadeUpLowerLimitPx &&
                decided.seam_difference_px == registration.confirmed_check->seam_difference_px,
            label + ": the report keeps the lower limit and the seam difference that the decision read");
        Expect(decided.corrected_mapping.has_value() && SameMappingValue(*decided.corrected_mapping, registration.level.mapping),
            label + ": the JPEG's mapping is the corrected mapping of the report");
        // The photos moved the position: the JPEG's mapping is not the one the live C was drawn with, and the given position is still on record.
        Expect(!SameMappingValue(registration.level.mapping, agreement.drawn), label + ": the corrected mapping is not the mapping that the live C was drawn with");
        Expect(SameMappingValue(registration.confirmed_position->mapping, agreement.drawn), label + ": the position in the report is still the mapping that the live C was drawn with");
    } else if (!options.refuse) {
        // The one that matters: the mapping the picture was baked with is the mapping the JPEG was drawn with.
        Expect(SameMappingValue(registration.level.mapping, agreement.drawn), label + ": the JPEG's mapping is the mapping that the live C was drawn with");
        Expect(SameMappingValue(registration.confirmed_position->mapping, agreement.drawn), label + ": the position in the report is the mapping that the live C was drawn with");
    } else {
        const m2::RegisteredMapping condition_mapping{view->condition.source.loaded_v3->condition.base_pose, {}, std::nullopt};
        Expect(SameMappingValue(registration.level.mapping, condition_mapping), label + ": a refused position gives the condition's own mapping");
        Expect(!SameMappingValue(registration.level.mapping, registration.confirmed_position->mapping), label + ": the mapping of the JPEG is not the refused position");
        Expect(!registration.level.reasons.empty(), label + ": the level says why it is not the position's");
        const auto* warning = FindWarning(captured->completion.result, WpdAgentV3WarningCode::GeometryLevel);
        Expect(warning != nullptr && (warning->text.find("継ぎ目が重なりの外に出るため") != std::string::npos ||
                   warning->text.find("合成の端に、どちらのカメラにも写っていない所が出るため") != std::string::npos),
            label + ": the result tells that the cover check refused the position");
    }

    // The development window's assembly of the same originals with the same grant (the position that the shared function makes of it, and the
    // declaration that its live view takes a corrected position).
    agreement.jpeg_sha256 = captured->saved.jpeg_sha256;
    const auto window = rig.ComposeAsTheWindow(setup, view->drawn->view_width, view->drawn->view_height, captured->saved, ConfirmedPositionOfGrant(window_grant), label);
    if (window) {
        const auto& other = window->saved.fixed_composite_registration->registration;
        Expect(window->jpeg_sha256 == captured->saved.jpeg_sha256, label + ": the capture's JPEG is the JPEG of the window's assembly of the same originals and grant");
        Expect(other.level.level == registration.level.level && SameMappingValue(other.level.mapping, registration.level.mapping) &&
                other.confirmed_position.has_value() && SamePositionValue(*other.confirmed_position, *registration.confirmed_position) &&
                SameCheckValue(other.confirmed_check, registration.confirmed_check) && other.composite_fallback == registration.composite_fallback,
            label + ": the window's report says what the capture's report says of the position and the level");
        Expect(SameCorrectionValue(other.photo_correction, registration.photo_correction),
            label + ": the window's report says what the capture's report says of the photo correction (its outcome and its corrected mapping)");
    }
    if (options.control) {
        const auto control = rig.ComposeAsTheWindow(setup, view->drawn->view_width, view->drawn->view_height, captured->saved, std::nullopt, label + " (no position)");
        Expect(control.has_value() && control->jpeg_sha256 != captured->saved.jpeg_sha256,
            label + ": a capture that is given no position makes another JPEG (the comparison sees the position)");
    }
    if (options.control_given_position) {
        // The same call without the declaration keeps the given position: another JPEG than the corrected one, at the level of the given position
        // alone. That level is G4 when the given position is the condition's own (a position that is the condition's own is not a candidate of its
        // own in the choice of the level, which then is the condition's mapping at G4), and confirmed for any other position.
        const auto alone = agreement.given.source == LivePlacementSource::fixed_condition ? m2::GeometryLevel::g4 : m2::GeometryLevel::confirmed;
        const auto kept = rig.ComposeAsTheWindow(setup, view->drawn->view_width, view->drawn->view_height, captured->saved, ConfirmedPositionOfGrant(window_grant),
            label + " (given position, no declaration)", false);
        Expect(kept.has_value() && kept->jpeg_sha256 != captured->saved.jpeg_sha256,
            label + ": the given position alone makes another JPEG than the corrected one (the comparison sees the correction)");
        if (kept) {
            const auto& stayed = kept->saved.fixed_composite_registration->registration;
            Expect(stayed.level.level == alone && SameMappingValue(stayed.level.mapping, agreement.drawn) && stayed.photo_correction.has_value() &&
                    stayed.photo_correction->outcome == "kept-not-enabled",
                label + ": without the declaration the same call keeps the given position (kept-not-enabled, level " + std::string(m2::GeometryLevelCode(alone)) +
                    ", not " + std::string(m2::GeometryLevelCode(stayed.level.level)) + ")");
        }
    }

    agreement.remake = captured->completion.remake;
    agreement.run = captured->completion.run;
    agreement.saved = captured->saved;
    agreement.run_id = captured->run_id;
    agreement.setup = setup;
    agreement.view_width = view->drawn->view_width;
    agreement.view_height = view->drawn->view_height;

    // The answer goes back to the frozen runtime, as the Agent's job does it; then Live starts again, as the host does.
    give_the_answer_back();
    Expect(!runtime->Status().placement.capturing, label + ": P is free after the answer");
    Expect(SameSnapshot(SnapshotOf(*runtime), agreement.given), label + ": the answer leaves P, its serial, its source and its amounts as they were");
    {
        // A corrected mapping waits to be drawn (taken only when the machine allows it); any other record leaves nothing waiting.
        const auto wanted = runtime->Status().placement.photo_corrected_wanted;
        if (options.corrected) {
            Expect(wanted.has_value() && SameMappingBits(*wanted, captured->verified->registration.level.mapping),
                label + ": the frozen runtime waits to draw the corrected mapping of the record");
        } else {
            Expect(!wanted.has_value(), label + ": the answer leaves no corrected position waiting");
        }
    }
    if (options.live_stays_stopped) {
        // Nothing is drawn while Live is stopped, so nothing is taken: P, its serial, its source and its amounts stay as they were, and a
        // corrected mapping goes on waiting for the first picture of the next session (the checks after the start, below).
        (void)PumpUntil(agent, [] { return false; }, 1500);
        Expect(State(agent).presses[0].allowed, label + ": Live is still stopped (StartLive is allowed)");
        Expect(SameSnapshot(SnapshotOf(*runtime), agreement.given), label + ": while Live stays stopped P, its serial, its source and its amounts are as they were");
        const auto waiting = runtime->Status().placement.photo_corrected_wanted;
        if (options.corrected) {
            Expect(waiting.has_value() && SameMappingBits(*waiting, captured->verified->registration.level.mapping),
                label + ": while Live stays stopped the corrected mapping of the record goes on waiting");
        } else {
            Expect(!waiting.has_value(), label + ": while Live stays stopped no corrected position waits");
        }
    }
    Expect(StartAndDrawOnThePipe(agent).has_value(), label + ": Live starts again with a picture");
    if (options.estimate_dropped) {
        agreement.ok = true;
        return agreement;
    }
    if (options.corrected) {
        // The first picture of the new session can be drawn with the base plan, which is still P (the corrected mapping is baked and committed by
        // the next pass of the worker). Wait for the commit, which is the serial one more; the settled picture below is then the corrected one.
        Expect(PumpUntil(agent, [&] {
                   const auto next_runtime = agent.session.PositionRuntime();
                   return next_runtime != nullptr && next_runtime->Status().placement.serial == agreement.given.serial + 1;
               }, 30000),
            label + ": the next session draws the corrected mapping and makes it P (the serial is one more)");
    }
    Expect(SettledOnThePipe(agent).has_value(), label + ": the picture after the capture is of P");
    const auto carried_runtime = agent.session.PositionRuntime();
    const auto after = agent.session.LastPicture();
    Expect(carried_runtime != nullptr && carried_runtime != runtime && after.has_value() && after->plan != nullptr && after->plan->live != nullptr,
        label + ": the next session has a runtime of its own and a picture");
    if (options.corrected && carried_runtime && after && after->plan && after->plan->live) {
        // The next StartLive draws the corrected mapping with no estimate and makes it P: the JPEG's mapping to the bit, the source after-capture,
        // the serial one more, no hand amounts; the pipe says that serial.
        const auto& corrected_mapping = captured->verified->registration.level.mapping;
        const auto next = SnapshotOf(*carried_runtime);
        agreement.after = next;
        Expect(SameMappingBits(next.mapping, corrected_mapping) && next.source == LivePlacementSource::after_capture && next.serial == agreement.given.serial + 1 &&
                !next.entered.has_value(),
            label + ": the next StartLive makes the corrected mapping P: its source is after-capture, its serial is one more, it has no hand amounts");
        const auto next_view = carried_runtime->Status().placement;
        Expect(!next_view.photo_corrected_wanted.has_value() && !next_view.photo_corrected_not_drawn, label + ": nothing waits and nothing failed to be drawn after the corrected mapping was drawn");
        Expect(SameMappingBits(after->plan->live->baked, corrected_mapping) && after->placement_serial == next.serial,
            label + ": the picture after the capture is baked with the corrected mapping and carries the new serial");
        Expect(SameMappingValue(after->plan->live->baked, registration.level.mapping),
            label + ": the live C after the capture is drawn with the mapping that the JPEG was made with");
        Expect(!SameMappingBits(after->plan->live->baked, agreement.drawn), label + ": the live C moved from the position it was drawn with before the capture");
        // The pipe's placement is the machine's view of the session (the stage 3 session reads it so; the stage 2 placement cannot say after-capture).
        const auto pipe_placement = wpd_agent_v3_session_detail::PlacementOf(agent.session.PlacementView());
        Expect(pipe_placement.source == WpdAgentV3PlacementSource::AfterCapture && static_cast<std::uint64_t>(pipe_placement.serial) == next.serial,
            label + ": the pipe's placement says after-capture and the new serial");
    } else if (carried_runtime && after && after->plan && after->plan->live) {
        Expect(SameSnapshot(SnapshotOf(*carried_runtime), agreement.given), label + ": the next StartLive carries P, its serial, its source and its amounts");
        Expect(SameMappingBits(after->plan->live->baked, agreement.given.mapping) && after->placement_serial == agreement.given.serial,
            label + ": the picture after the capture is baked with P");
        if (!options.refuse) {
            Expect(SameMappingValue(after->plan->live->baked, registration.level.mapping),
                label + ": the live C after the capture is drawn with the mapping that the JPEG was made with");
        } else {
            Expect(!SameMappingValue(after->plan->live->baked, registration.level.mapping),
                label + ": the live C keeps P while the JPEG was made with the condition's mapping (the rule of the level G4)");
        }
    }
    agreement.ok = true;
    return agreement;
}

// ---------------------------------------------------------------------------------------------------------------------
// Scenes.
// ---------------------------------------------------------------------------------------------------------------------
using HandMove = std::pair<WpdAgentV2Direction, WpdAgentV2StepSize>;
constexpr auto kCoarse = WpdAgentV2StepSize::Coarse;
constexpr auto kFine = WpdAgentV2StepSize::Fine;

void MoveBy(Agent& agent, const std::vector<HandMove>& moves, const std::string& label) {
    for (const auto& [direction, size] : moves) {
        const auto runtime = agent.session.PositionRuntime();
        Expect(runtime != nullptr, label + ": there is a position runtime");
        if (!runtime) return;
        const auto before = runtime->Status().placement.serial;
        Expect(Step(agent, direction, static_cast<std::uint32_t>(before), size) == "PressAccepted", label + ": a hand step is accepted");
        const auto settled = SettledOnThePipe(agent);
        Expect(settled.has_value() && static_cast<std::uint64_t>(*settled) == before + 1, label + ": the step moved P by one serial");
    }
}

// Normal mount: three captures one after the other from one Live session of the Agent, each from another P; the last one after the steps are taken
// back so that the sum of the hand is zero.
void HandPositionsInTheNormalMount(const fs::path& folder, StillRig& rig) {
    const auto condition = ReadAgentCondition(folder, kHash);
    Expect(condition.Read(), "the condition is read: normal mount");
    if (!condition.Read()) return;
    Agent agent(Boundaries(folder));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "normal: a picture of the condition's position");
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::Up, kFine}, {WpdAgentV2Direction::RotateCw, kCoarse}}, "normal, first steps");
    CaptureOptions first;
    first.control = true;
    const auto one = CaptureHere(agent, rig, "normal, first hand position", first);
    Expect(one.ok && one.given.source == LivePlacementSource::manual, "normal, first hand position: P is a hand position");

    MoveBy(agent, {{WpdAgentV2Direction::Left, kFine}, {WpdAgentV2Direction::Left, kFine}, {WpdAgentV2Direction::Down, kCoarse}}, "normal, second steps");
    const auto two = CaptureHere(agent, rig, "normal, second hand position", CaptureOptions{});
    Expect(two.ok && two.given.source == LivePlacementSource::manual && two.given.serial != one.given.serial, "normal, second hand position: another P");
    Expect(!one.jpeg_sha256.empty() && one.jpeg_sha256 != two.jpeg_sha256, "two hand positions make two JPEGs");

    // Everything entered so far, undone: the sum is zero and P is the condition's own position again, to the bit.
    MoveBy(agent, {{WpdAgentV2Direction::Left, kCoarse}, {WpdAgentV2Direction::Down, kFine}, {WpdAgentV2Direction::RotateCcw, kCoarse},
                      {WpdAgentV2Direction::Right, kFine}, {WpdAgentV2Direction::Right, kFine}, {WpdAgentV2Direction::Up, kCoarse}}, "normal, steps undone");
    const auto runtime = agent.session.PositionRuntime();
    if (runtime) {
        const auto zero = SnapshotOf(*runtime);
        const auto& base = condition.source.loaded_v3->condition.base_pose;
        Expect(zero.source == LivePlacementSource::fixed_condition && !zero.entered.has_value() && SamePoseBits(zero.mapping.pose, base) && zero.mapping.surface.IsZero() &&
                !zero.mapping.parallax.has_value(),
            "normal: with the sum of the hand at zero P is the condition's own position, to the bit");
    }
    CaptureOptions back;
    back.level = m2::GeometryLevel::g4;
    const auto three = CaptureHere(agent, rig, "normal, position back at the condition's", back);
    Expect(three.ok && three.given.source == LivePlacementSource::fixed_condition, "normal, position back at the condition's: P is the condition's");
    Expect(three.jpeg_sha256 != one.jpeg_sha256 && three.jpeg_sha256 != two.jpeg_sha256, "the position that came back is not the JPEG of a hand position");
    StopAndWait(agent);
}

// The turned mount: the same chain with one set of steps.
void HandPositionInTheTurnedMount(const fs::path& folder, StillRig& rig) {
    Agent agent(Boundaries(folder));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "rotated: a picture of the condition's position");
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::Up, kFine}, {WpdAgentV2Direction::RotateCw, kCoarse}}, "rotated, steps");
    CaptureOptions options;
    options.control = true;
    const auto captured = CaptureHere(agent, rig, "rotated, hand position", options);
    Expect(captured.ok && captured.given.source == LivePlacementSource::manual, "rotated, hand position: P is a hand position");
    StopAndWait(agent);
}

// The remake of a capture's composite from its two saved photos (#445), with the product's writer. What the capture leaves for it
// (WpdAgentStillCaptureCompletion::remake, made by RemakeBasisOf) is called as the stage 3 session calls it: the position of
// WpdAgentRemakePositionOf, the intent record of WpdAgentRevisionIntentText, prepare and then compose (BeginRemake); an amount that is not
// zero is solved from the root's base by the check of the product's result_hand_checker, which is MakeLiveHandChecker on the capture's own
// condition (BeginResultStep). The stage 3 session itself is not in this file; its presses are held to made-up composites in
// agent_stage3_capture_tests.cpp.
//  - Amount 0 (the capture's own position again, as ResultAdjustOf keeps it): version 2 is the capture's JPEG, at the capture's level.
//  - One coarse step down: version 3 is another JPEG than the capture's. It is the JPEG that the development window's assembly makes of the same
//    originals with the same position (a whole composition, with no stage copied from the capture), and it is the JPEG of a capture that was
//    made after the same step was entered on the live view: a step on the result screen and the same step on the live view give one composite.
// The preview of a remake (#446) is held to the raster that the remake encodes in still_review_registration_tests.cpp, through the writer's
// raster hook; this program is not linked with that hook, so the preview is not compared here.
void RemadeCompositeIsTheCaptureOfThatPosition(const fs::path& folder, StillRig& rig) {
    Agent agent(Boundaries(folder));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "remake: a picture of the condition's position");
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::Up, kFine}}, "remake, steps");
    const auto first = CaptureHere(agent, rig, "remake, the capture", CaptureOptions{});
    Expect(first.ok && first.given.source == LivePlacementSource::manual && first.given.entered.has_value(), "remake, the capture: P is a hand position");
    // The same step that the result screen is given below, entered on the live view, and a capture there.
    const auto step = LiveHandCountsOf(wpd_agent_v3_session_detail::ResultHandButtonOf(WpdAgentV2Direction::Down), false);
    MoveBy(agent, {{WpdAgentV2Direction::Down, kCoarse}}, "remake, the same step on the live view");
    const auto second = CaptureHere(agent, rig, "remake, the capture after the step on the live view", CaptureOptions{});
    StopAndWait(agent);
    Expect(second.ok && second.given.source == LivePlacementSource::manual && second.given.entered.has_value(),
        "remake, the capture after the step on the live view: P is a hand position");
    if (!first.ok || !second.ok || !first.given.entered || !second.given.entered) return;

    Expect(first.remake.has_value() && first.run.has_value() && first.setup.has_value() && !first.run_id.empty(),
        "remake: the capture leaves what its remake needs, and its run folder");
    if (!first.remake || !first.run || !first.setup) return;
    const auto& basis = *first.remake;
    Expect(basis.run_id == first.run_id && basis.root.has_value() && basis.root->kind == WpdAgentResultRootKind::hand && basis.given.has_value() &&
            basis.condition != nullptr && static_cast<bool>(basis.prepare) && static_cast<bool>(basis.compose),
        "remake: the capture's result has a root of the kind hand, the position it was given, its condition and the two calls of a remake");
    if (!basis.root || !basis.given || !basis.condition || !basis.prepare || !basis.compose) return;
    const auto& root = *basis.root;
    Expect(root.counts == *first.given.entered, "remake: the root's amount is the amount that the live view had entered at the capture");
    const auto total = m2::AddHandCounts(root.counts, step);
    Expect(*second.given.entered == total, "remake: the step on the live view made the amount that the root's amount and the step add up to");

    // One version: its position, its intent record, its folder, the composition and the report read back from the version's own folder.
    struct Version {
        m2::ConfirmedPosition position;
        m2::SavedStillReview saved;
    };
    const auto make = [&](std::uint32_t number, std::uint32_t shown, const m2::HandCounts& delta, const m2::RegisteredMapping& solved,
                          const std::string& label) -> std::optional<Version> {
        const auto revision = records::ReviewRevisionNumber::Check(number);
        Expect(revision.has_value(), label + ": the version has a number of the record store");
        if (!revision) return std::nullopt;
        Version version;
        version.position = WpdAgentRemakePositionOf(basis, root, delta, solved);
        const auto intent = WpdAgentRevisionIntentText(basis, root, number, shown, delta);
        const auto prepared = basis.prepare(*revision, std::vector<unsigned char>(intent.begin(), intent.end()));
        Expect(prepared == WpdAgentRemakePrepared::created, label + ": the folder of the version and its intent record are made");
        if (prepared != WpdAgentRemakePrepared::created) return std::nullopt;
        const auto outcome = basis.compose(*revision, version.position, WpdAgentStillClock::now() + std::chrono::seconds{180});
        Expect(outcome.end == WpdAgentRemakeEnd::saved && outcome.result.has_value(), label + ": the version is composed, saved and verified");
        if (outcome.end != WpdAgentRemakeEnd::saved || !outcome.result) return std::nullopt;
        Expect(outcome.result->kind == WpdAgentV3ResultKind::Composite && outcome.result->run_id == first.run_id &&
                outcome.result->revision == std::optional<std::uint32_t>{number},
            label + ": the result of the version is a composite of the capture's run and carries the version");
        version.saved = m2::LoadSavedStillReview(records::RevisionReviewPath(*first.run, *revision) / "uncalibrated-review.json");
        Expect(version.saved.fixed_composite_registration.has_value() && version.saved.pair_id == first.run_id,
            label + ": the report of the version is the registered one of the capture's run");
        if (!version.saved.fixed_composite_registration) return std::nullopt;
        const auto& made = version.saved.fixed_composite_registration->registration;
        Expect(made.confirmed_position.has_value() && SamePositionValue(*made.confirmed_position, version.position),
            label + ": the report of the version holds the position that the remake was given");
        return version;
    };
    const auto& capture_level = first.saved.fixed_composite_registration->registration.level;

    // Amount 0: the position that the capture was given, as the session keeps it for a root of the kind hand (ResultAdjustOf).
    const m2::RegisteredMapping capture_solved{basis.given->mapping.pose, basis.given->mapping.surface, std::nullopt};
    const auto again = make(2, 1, m2::HandCounts{}, capture_solved, "remake, amount 0");
    if (again) {
        const auto& level = again->saved.fixed_composite_registration->registration.level;
        Expect(SamePositionValue(again->position, *basis.given), "remake, amount 0: the position of the remake is the position that the capture was given");
        Expect(again->saved.jpeg_sha256 == first.jpeg_sha256, "remake, amount 0: version 2 is the capture's JPEG");
        Expect(level.level == capture_level.level && SameMappingValue(level.mapping, capture_level.mapping),
            "remake, amount 0: version 2 is made at the capture's level with the capture's mapping");
    }

    // One step: solved from the root's base for the whole amount, as the check of a step on the result screen solves it.
    LiveCoverGate gate;
    LiveHandProposal proposal;
    proposal.base = root.base;
    proposal.total = total;
    const auto check = EvaluateLiveHandCheck(MakeLiveHandChecker(*basis.condition, gate), proposal);
    Expect(check.status == LiveHandCheck::Status::accepted, "remake, one step: the check of the step accepts the amount");
    if (check.status != LiveHandCheck::Status::accepted) return;
    Expect(SameMappingBits(check.mapping, second.given.mapping),
        "remake, one step: the check of the result screen solves the position that the live view had after the same step, to the bit");
    const auto moved = make(3, 2, step, check.mapping, "remake, one step");
    if (!moved) return;
    const auto& level = moved->saved.fixed_composite_registration->registration.level;
    Expect(moved->position.source == m2::ConfirmedPositionSource::manual && moved->position.manual_entered == std::optional<m2::HandCounts>{total},
        "remake, one step: the position of the remake is a hand position with the whole amount");
    Expect(level.level == m2::GeometryLevel::confirmed && SameMappingValue(level.mapping, moved->position.mapping),
        "remake, one step: version 3 is made at the level confirmed with the position of the remake");
    Expect(moved->saved.jpeg_sha256 != first.jpeg_sha256, "remake, one step: version 3 is another JPEG than the capture's (the comparison sees the amount)");
    const auto window = rig.ComposeAsTheWindow(*first.setup, first.view_width, first.view_height, first.saved, moved->position, "remake, one step");
    if (window) {
        const auto& other = window->saved.fixed_composite_registration->registration;
        Expect(window->jpeg_sha256 == moved->saved.jpeg_sha256,
            "remake, one step: version 3 is the JPEG of the window's whole composition of the same originals with the same position");
        Expect(other.level.level == level.level && SameMappingValue(other.level.mapping, level.mapping),
            "remake, one step: the window's report says the level and the mapping that the report of version 3 says");
    }
    Expect(moved->saved.jpeg_sha256 == second.jpeg_sha256,
        "remake, one step: version 3 is the JPEG of the capture that was made after the same step on the live view");
}

// A serial that is not the one of the picture on the screen, and a press that is on its way when the capture asks.
void StaleSerialsAndAPressOnItsWay(const fs::path& folder, StillRig& rig) {
    Agent agent(Boundaries(folder));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "stale: a picture of the condition's position");
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}}, "stale, one step");
    const auto runtime = agent.session.PositionRuntime();
    Expect(runtime != nullptr, "stale: there is a position runtime");
    if (!runtime) return;
    const auto on_screen = SnapshotOf(*runtime);
    const auto now = static_cast<std::uint32_t>(on_screen.serial);
    // Older, not yet reached, and none: nothing is frozen, nothing is held, and nothing changes. The calls are made at different moments, against
    // a picture that is there (the freeze with the serial of that picture succeeds below).
    for (const std::uint32_t seen : {now - 1U, now + 5U, 0U}) {
        for (int round = 0; round < 3; ++round) {
            agent.dispatcher.Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            auto view = agent.session.FreezeStillView(seen);
            Expect(!view.has_value(), "stale: a freeze with the serial " + std::to_string(seen) + " gives nothing while the picture on the screen has " + std::to_string(now));
            if (view && view->runtime) view->runtime->EndCapture();
        }
    }
    Expect(!runtime->Status().placement.capturing && SameSnapshot(SnapshotOf(*runtime), on_screen), "stale: refused freezes held nothing and moved nothing");

    // A press whose check is held inside the gate is not in the capture: the position is the one that is drawn.
    struct HoldCheck {
        HoldCheck() { world.check_held = true; }
        ~HoldCheck() { world.check_held = false; }
    };
    {
        const int entered_before = world.checks_entered.load();
        const HoldCheck hold;
        Expect(Step(agent, WpdAgentV2Direction::Up, now, kFine) == "PressAccepted", "on its way: the press is accepted");
        Expect(PumpUntil(agent, [&] { return world.checks_entered.load() > entered_before; }, 20000), "on its way: the check of the press is held inside the gate");
        CaptureOptions options;
        options.settle = false;
        options.after_freeze = [] { world.check_held = false; };
        const auto taken = CaptureHere(agent, rig, "a press on its way", options);
        Expect(taken.ok && taken.given.serial == on_screen.serial && SameMappingBits(taken.given.mapping, on_screen.mapping),
            "on its way: the capture was given the position that was drawn, not the one that the press would make");
        Expect(taken.unentered >= 1, "on its way: the press is counted as not entered");
    }
    // What the check found does not move P afterwards, in the session that follows.
    Expect(PumpUntil(agent, [&] { return !agent.session.HandBusy(); }, 20000), "on its way: the lane is quiet again");
    Expect(SettledOnThePipe(agent).has_value() && SameSnapshot(SnapshotOf(*agent.session.PositionRuntime()), on_screen), "on its way: the late result did not move P");
    StopAndWait(agent);
}

void APositionTheCoverCheckRefuses(const fs::path& folder, StillRig& rig) {
    Agent agent(Boundaries(folder));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "refused: a picture of the condition's position");
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}}, "refused, one step");
    CaptureOptions options;
    options.refuse = true;
    options.level = m2::GeometryLevel::g4;
    const auto captured = CaptureHere(agent, rig, "refused position", options);
    Expect(captured.ok && captured.given.source == LivePlacementSource::manual, "refused position: P of the live runtime is a hand position and stays one");
    StopAndWait(agent);
}

// ---------------------------------------------------------------------------------------------------------------------
// #463, #464 M-12: a condition calibrated with CAM-B at the left, through the same chain as the scenes above.
// ---------------------------------------------------------------------------------------------------------------------
const m2::RigPlacement kCamBLeft = m2::SwapSides(m2::RigPlacement{});

// `text` with the one occurrence of `from` replaced; a token that is absent or there twice fails the test, so that no edit edits nothing.
std::string ReplacedOnce(std::string text, const std::string& from, const std::string& to) {
    const auto at = text.find(from);
    Expect(at != std::string::npos && text.find(from, at + 1) == std::string::npos, "a token of the shared profile is there once: " + from);
    if (at != std::string::npos) text.replace(at, from.size(), to);
    return text;
}

// The shared profile with the rig of two cameras side by side that look at the raster near their principal points (the camera at the left at
// X = 620 mm, the one at the right at X = 680 mm, both at Y = 240 mm; 10 pixels per mm; the fixture's lens), CAM-B at the left and CAM-A at the
// right, no turn: profile 2.1.0 with the camera order of that placement. The same profile as CamBLeftProfile of agent_stage2_agreement_tests.cpp
// (the rig of QuarterTurnRigProfile of agent_stage3_capture_tests.cpp for this placement). Every value is a value of this test.
std::string CamBLeftProfile(const std::string& base) {
    std::string text = base;
    text = synthetic::detail::WithMatrix(text, 0, {10, 0, -3120.5, 0, 10, 55.5});   // CAM-A, at the right
    text = synthetic::detail::WithMatrix(text, 1, {10, 0, -2520.5, 0, 10, 55.5});   // CAM-B, at the left
    text = ReplacedOnce(text, "\"schemaVersion\": \"2.0.0\"", "\"schemaVersion\": \"2.1.0\"");
    text = ReplacedOnce(text, "\"cameraOrder\": \"CAM-A-left-CAM-B-right\"", "\"cameraOrder\": \"CAM-B-left-CAM-A-right\"");
    return text;
}

// A settings folder whose condition (a record v4 with the placement) was calibrated with CAM-B at the left: the condition's own placement, read by
// the Agent from the condition, with no record of the placement and nothing made in memory (not a provisional condition). Written with the
// condition writer, as the calibration writes its revisions (MakeCamBLeftSettings of agent_stage2_agreement_tests.cpp). The raster is the one of
// the sample condition of agent_stage4_live_agreement_tests.cpp (X 560 to 740 mm, Y 100 to 260 mm, 0.1 mm for a pixel; the seam column of the
// sample condition, 900, is X = 650 mm as in TallRaster), shorter than TallRaster so that the scene's composites stay small.
fs::path MakeCamBLeftSettings(const std::string& name) {
    const auto root = NewFolder(name);
    const auto profile = CamBLeftProfile(ReadAll(profile_path));
    auto condition = synthetic::SampleCondition(root, profile, m2::MountOrientation::normal, synthetic::Raster(560000, 100000, 740000, 260000, 254));
    condition.placement = kCamBLeft;
    m2::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = root / std::string(m2::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2::WriteFixedCompositeConditionV3(revisions, condition);
    return root;
}

// The change of the mapping from `from` to `to`, member by member (the pose, then the paper surface).
std::array<double, 9> ChangeOfMapping(const m2::RegisteredMapping& from, const m2::RegisteredMapping& to) {
    return {to.pose.rx_deg - from.pose.rx_deg, to.pose.ry_deg - from.pose.ry_deg, to.pose.rz_deg - from.pose.rz_deg, to.pose.tx_mm - from.pose.tx_mm,
        to.pose.ty_mm - from.pose.ty_mm, to.pose.tz_percent - from.pose.tz_percent, to.surface.h0_mm - from.surface.h0_mm,
        to.surface.slope_x - from.surface.slope_x, to.surface.slope_y - from.surface.slope_y};
}
bool SameChange(const std::array<double, 9>& a, const std::array<double, 9>& b) {
    for (std::size_t i = 0; i < a.size(); ++i) if (!SameNumber(a[i], b[i])) return false;
    return true;
}
bool AnyChange(const std::array<double, 9>& change) {
    return std::any_of(change.begin(), change.end(), [](double value) { return value != 0; });
}

// A line of the log that holds every one of `parts`.
bool LogLineHas(const std::vector<std::string>& parts) {
    for (const auto& line : LogCopy()) {
        if (std::all_of(parts.begin(), parts.end(), [&](const std::string& part) { return line.find(part) != std::string::npos; })) return true;
    }
    return false;
}

// The chain of the scenes above (the real stage 2 session, FreezeStillView, CaptureSetupFromFrozenView, RunWpdAgentStillCapture on the fake
// bodies, ApplyVerifiedReview, Live started again; CaptureHere) for a condition calibrated with CAM-B at the left, with the S of the test (each
// body's S on the side where that body is drawn, as WindowAndAgentAgreeWithCamBAtTheLeft of agent_stage2_agreement_tests.cpp draws it). The
// bodies hold the originals of the first half, CAM-A's and CAM-B's under their own aliases. Two captures from one Live session:
//  - not moved: P is the condition's own position (serial 1), the JPEG is the condition's mapping at the level G4, the mapping that the live C was
//    drawn with;
//  - after hand steps: P is the hand position (serial 4), the JPEG is made with it at the level confirmed, the mapping that the live C was drawn
//    with, and it is the JPEG of the window's assembly of the same originals and grant (CaptureHere).
// Then: the two JPEGs differ, and the JPEG's mapping changed from the first capture to the second by the change of the live C's mapping, member by
// member (the same direction and the same amount). Each capture's setup carries the placement CAM-B at the left, calibrated; each report is v14 with
// that rigLayout, not provisional, no parent condition, the record of the placement read; its confirmed position names CAM-B as the reference (the
// camera at the left) and CAM-A as the target, and the reader gives back the same placement; the originals stay in alias order. The live log's
// position line names the cameras by the same roles. That the composite puts the left body's original at the left of the picture is held in
// rig_layout_review_tests.cpp; this scene holds the hand-over of the position from the live C to the JPEG in that placement.
void HandPositionWithCamBAtTheLeft(StillRig& rig) {
    ClearLog();
    const auto folder = MakeCamBLeftSettings("capture-cam-b-left");
    const auto condition = ReadAgentCondition(folder, kHash);
    Expect(condition.Read() && condition.rig.placement == kCamBLeft && !condition.rig.provisional && condition.turns == m2::SideTurns{} &&
            condition.mount == m2::MountOrientation::normal,
        "CAM-B at the left: the Agent reads the condition with CAM-B at the left as its own placement");
    if (!condition.Read()) {
        RemoveAll(folder);
        return;
    }
    const auto& loaded = condition.source.loaded_v3->condition;
    Expect(loaded.placement == std::optional<m2::RigPlacement>{kCamBLeft} && m2::PlacementOfCondition(loaded) == kCamBLeft,
        "CAM-B at the left: the condition is a record v4 that says the placement");

    Agent agent(Boundaries(folder, synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight)));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "CAM-B at the left: a picture of the condition's position");

    // Not moved: the condition's own position.
    CaptureOptions not_moved;
    not_moved.level = m2::GeometryLevel::g4;
    const auto unmoved = CaptureHere(agent, rig, "CAM-B at the left, the condition's position", not_moved);
    Expect(unmoved.ok && unmoved.given.source == LivePlacementSource::fixed_condition && unmoved.given.serial == 1 && !unmoved.given.entered.has_value() &&
            SamePoseBits(unmoved.given.mapping.pose, loaded.base_pose) && unmoved.given.mapping.surface.IsZero() && !unmoved.given.mapping.parallax.has_value(),
        "CAM-B at the left, the condition's position: P is the condition's own position (serial 1, no hand amounts)");

    // After hand steps: a hand position.
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::Up, kFine}, {WpdAgentV2Direction::RotateCw, kCoarse}}, "CAM-B at the left, steps");
    const auto moved = CaptureHere(agent, rig, "CAM-B at the left, hand position", CaptureOptions{});
    Expect(moved.ok && moved.given.source == LivePlacementSource::manual && moved.given.entered.has_value() && moved.given.serial == 4,
        "CAM-B at the left, hand position: P is the hand position after three steps (serial 4)");
    StopAndWait(agent);

    if (unmoved.ok && moved.ok) {
        // The live C moved, and the JPEG moved with it: the same change of the mapping, member by member.
        const auto live_change = ChangeOfMapping(unmoved.drawn, moved.drawn);
        const auto jpeg_change = ChangeOfMapping(unmoved.jpeg_mapping, moved.jpeg_mapping);
        Expect(AnyChange(live_change), "CAM-B at the left: the hand steps moved the mapping that the live C is drawn with");
        Expect(SameChange(live_change, jpeg_change),
            "CAM-B at the left: the JPEG's mapping changed from the condition's position to the hand position by the change of the live C's mapping "
            "(the same direction and the same amount)");
        Expect(!unmoved.jpeg_sha256.empty() && !moved.jpeg_sha256.empty() && unmoved.jpeg_sha256 != moved.jpeg_sha256,
            "CAM-B at the left: the hand position makes another JPEG than the condition's position");
    }

    // The placement in the setup, the report and the roles of the confirmed position.
    const m2::CompositePlacement calibrated_b_left{kCamBLeft, false, std::nullopt, false};
    const auto hashes = std::array<std::string, 2>{kHash(rig.Originals()[0]), kHash(rig.Originals()[1])};
    for (const auto* one : {&unmoved, &moved}) {
        const std::string label = one == &unmoved ? "CAM-B at the left, the condition's position" : "CAM-B at the left, hand position";
        if (!one->ok) continue;
        Expect(one->setup.has_value() && one->setup->composite_placement == std::optional<m2::CompositePlacement>{calibrated_b_left},
            label + ": the setup of the capture carries the placement CAM-B at the left, calibrated");
        Expect(one->saved.placement == std::optional<m2::CompositePlacement>{calibrated_b_left},
            label + ": the reader gives back the placement CAM-B at the left, not provisional, the record of the placement read");
        Expect(one->saved.camera_a_sha256 == hashes[0] && one->saved.camera_b_sha256 == hashes[1],
            label + ": the report keeps the originals in alias order (CAM-A's at the right, CAM-B's at the left)");
        const auto text = ReadAll(rig.ReportOf(one->run_id));
        Expect(text.find("\"a0.uncalibrated-still-review.v14\"") != std::string::npos && text.find("\"mountOrientation\"") == std::string::npos,
            label + ": the report is v14 and says the placement in the place of the orientation");
        Expect(text.find("\"rigLayout\":" + m2::RigPlacementJson(kCamBLeft) +
                   ",\"provisionalCondition\":false,\"parentConditionSha256\":null,\"rigLayoutRecordUnreadable\":false") != std::string::npos,
            label + ": the report's rigLayout is CAM-B at the left and CAM-A at the right, calibrated");
        Expect(text.find("\"confirmedPosition\":{\"referenceCamera\":\"CAM-B\",\"targetCamera\":\"CAM-A\",\"serial\":" + std::to_string(one->given.serial) + ",") !=
                    std::string::npos &&
                text.find("\"referenceCamera\":\"CAM-A\"") == std::string::npos,
            label + ": the confirmed position names CAM-B, the camera at the left, as the reference and CAM-A as the target");
    }
    Expect(LogLineHas({"C live_placement serial=4 ", " drawn=1 reference_camera=CAM-B target_camera=CAM-A"}) &&
            !LogLineHas({"C live_placement ", "reference_camera=CAM-A"}),
        "CAM-B at the left: the live log's position line names CAM-B as the reference and CAM-A as the target");
    RemoveAll(folder);
}

// ---------------------------------------------------------------------------------------------------------------------
// #463: conditions calibrated with the cameras turned by quarter turns, through the same chain as the scenes above.
// ---------------------------------------------------------------------------------------------------------------------
// The rig of CamBLeftProfile by side in today's placement: the camera at the left at X = 620 mm, the one at the right at X = 680 mm, both at
// Y = 240 mm, 10 pixels per mm. The same rig as QuarterTurnRigProfile of agent_stage3_capture_tests.cpp and of agent_stage2_agreement_tests.cpp. Every
// value is a value of this test.
const std::array<render::Matrix3, 2> kQuarterTurnRigBySide{render::Matrix3{10, 0, -2520.5, 0, 10, 55.5, 0, 0, 1},
    render::Matrix3{10, 0, -3120.5, 0, 10, 55.5, 0, 0, 1}};

// The matrix of `body` in `placement`: the matrix of its side, turned about the principal point of the fixture's lens (no distortion) by the body's
// count, so that a camera turned a quarter still sees the whole raster.
render::Matrix3 QuarterTurnMatrixOf(const m2::RigPlacement& placement, m2::RigBody body) {
    const m2::RigSide side = m2::SideOf(placement, body);
    const render::CameraProjection upright(render::CameraIntrinsics{10000, 10000, 3679.5, 2455.5}, render::LensDistortion{0, 0, 0, 0, 0},
        kQuarterTurnRigBySide[m2::SlotOf(side)]);
    return m2::TurnCameraAboutPrincipalPoint(upright, m2::TurnsAt(placement, side)).document_to_image;
}

// The shared profile with the matrices of that rig in `placement` (profile 2.1.0 with the camera order of the placement when CAM-B is at the left).
std::string QuarterTurnProfile(const std::string& base, const m2::RigPlacement& placement) {
    std::string text = base;
    for (const auto body : {m2::RigBody::cam_a, m2::RigBody::cam_b}) {
        const auto m = QuarterTurnMatrixOf(placement, body);
        text = synthetic::detail::WithMatrix(text, static_cast<int>(m2::RegisteredIndexOf(body)), {m[0], m[1], m[2], m[3], m[4], m[5]});
    }
    if (m2::BodyAt(placement, m2::RigSide::left) == m2::RigBody::cam_b) {
        text = ReplacedOnce(text, "\"schemaVersion\": \"2.0.0\"", "\"schemaVersion\": \"2.1.0\"");
        text = ReplacedOnce(text, "\"cameraOrder\": \"CAM-A-left-CAM-B-right\"", "\"cameraOrder\": \"CAM-B-left-CAM-A-right\"");
    }
    return text;
}

// A settings folder whose condition (a record v4 with the placement) was calibrated in `placement`, a placement that one mount orientation cannot say:
// the condition's own placement, read by the Agent from the condition, with no record of the placement and nothing made in memory (not a provisional
// condition). Written with the condition writer, as the calibration writes its revisions. The raster is the one of MakeCamBLeftSettings (X 560 to
// 740 mm, Y 100 to 260 mm, 0.1 mm for a pixel), which both cameras of the rig above see whole when each is turned about its principal point.
fs::path MakeQuarterTurnSettings(const std::string& name, const m2::RigPlacement& placement) {
    Expect(!m2::IsMountOrientationPlacement(placement), name + ": the placement is one that a mount orientation cannot say");
    const auto root = NewFolder(name);
    const auto profile = QuarterTurnProfile(ReadAll(profile_path), placement);
    auto condition = synthetic::SampleCondition(root, profile, m2::UniformMountOrientation(placement).value_or(m2::MountOrientation::normal),
        synthetic::Raster(560000, 100000, 740000, 260000, 254));
    condition.placement = placement;
    m2::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = root / std::string(m2::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2::WriteFixedCompositeConditionV3(revisions, condition);
    return root;
}

// A scene of this section: the placement, and what the scene expects of it, written out here (not made from the placement by the functions that the
// product calls): the alias of the camera at the left (the reference) and of the one at the right (the target), and the value of "rigLayout" that the
// report carries (the aliases and the counts).
struct QuarterTurnScene {
    const char* label;
    const char* folder_name;
    m2::RigPlacement placement;
    const char* left_alias;
    const char* right_alias;
    const char* rig_layout;
};

// The chain of HandPositionWithCamBAtTheLeft (the real stage 2 session, FreezeStillView, CaptureSetupFromFrozenView, RunWpdAgentStillCapture on the
// fake bodies, ApplyVerifiedReview, Live started again; CaptureHere, which also holds the JPEG to the window's assembly of the same originals and
// grant) for a condition calibrated with the cameras turned. Two captures from one Live session:
//  - not moved: P is the condition's own position (serial 1), the JPEG is the condition's mapping at the level G4, the mapping that the live C was
//    drawn with;
//  - after three hand steps: P is the hand position (serial 4), the JPEG is made with it at the level confirmed, the mapping that the live C was
//    drawn with.
// Then: the two JPEGs differ, and the JPEG's mapping changed from the first capture to the second by the change of the live C's mapping, member by
// member (the same direction and the same amount). Each capture's setup carries the placement with its counts, calibrated; each report is v14 with
// that rigLayout (the aliases and the counts, as the scene writes them), not provisional, no parent condition, the record of the placement read; its
// confirmed position names the camera at the left as the reference and the one at the right as the target; the originals stay in alias order. Every
// position line of the live log names the same two cameras by the same roles.
void HandPositionWithQuarterTurns(StillRig& rig, const QuarterTurnScene& scene) {
    ClearLog();
    const std::string label = scene.label;
    const auto said = [&label](const std::string& what) { return label + ": " + what; };
    const auto& placement = scene.placement;
    Expect(std::string(m2::RigBodyAlias(placement.left.body)) == scene.left_alias && std::string(m2::RigBodyAlias(placement.right.body)) == scene.right_alias,
        said("the placement of the scene has the cameras that the scene names at the left and at the right"));
    const auto folder = MakeQuarterTurnSettings(scene.folder_name, placement);
    const auto condition = ReadAgentCondition(folder, kHash);
    Expect(condition.Read() && condition.rig.placement == placement && !condition.rig.provisional && condition.turns == m2::SideTurnsOf(placement) &&
            condition.mount == m2::MountOrientation::normal,
        said("the Agent reads the condition with the cameras turned as its own placement"));
    if (!condition.Read()) {
        RemoveAll(folder);
        return;
    }
    const auto& loaded = condition.source.loaded_v3->condition;
    Expect(loaded.placement == std::optional<m2::RigPlacement>{placement} && m2::PlacementOfCondition(loaded) == placement,
        said("the condition is a record v4 that says the placement"));

    Agent agent(Boundaries(folder, synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight)));
    Expect(StartAndDrawOnThePipe(agent).has_value(), said("a picture of the condition's position"));

    // Not moved: the condition's own position.
    CaptureOptions not_moved;
    not_moved.level = m2::GeometryLevel::g4;
    const auto unmoved = CaptureHere(agent, rig, said("the condition's position"), not_moved);
    Expect(unmoved.ok && unmoved.given.source == LivePlacementSource::fixed_condition && unmoved.given.serial == 1 && !unmoved.given.entered.has_value() &&
            SamePoseBits(unmoved.given.mapping.pose, loaded.base_pose) && unmoved.given.mapping.surface.IsZero() && !unmoved.given.mapping.parallax.has_value(),
        said("the condition's position: P is the condition's own position (serial 1, no hand amounts)"));

    // After hand steps: a hand position.
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::Up, kFine}, {WpdAgentV2Direction::RotateCw, kCoarse}}, said("steps"));
    const auto moved = CaptureHere(agent, rig, said("hand position"), CaptureOptions{});
    Expect(moved.ok && moved.given.source == LivePlacementSource::manual && moved.given.entered.has_value() && moved.given.serial == 4,
        said("hand position: P is the hand position after three steps (serial 4)"));
    StopAndWait(agent);

    if (unmoved.ok && moved.ok) {
        // The live C moved, and the JPEG moved with it: the same change of the mapping, member by member.
        const auto live_change = ChangeOfMapping(unmoved.drawn, moved.drawn);
        const auto jpeg_change = ChangeOfMapping(unmoved.jpeg_mapping, moved.jpeg_mapping);
        Expect(AnyChange(live_change), said("the hand steps moved the mapping that the live C is drawn with"));
        Expect(SameChange(live_change, jpeg_change),
            said("the JPEG's mapping changed from the condition's position to the hand position by the change of the live C's mapping "
                 "(the same direction and the same amount)"));
        Expect(!unmoved.jpeg_sha256.empty() && !moved.jpeg_sha256.empty() && unmoved.jpeg_sha256 != moved.jpeg_sha256,
            said("the hand position makes another JPEG than the condition's position"));
    }

    // The placement in the setup, the report and the roles of the confirmed position.
    const m2::CompositePlacement calibrated{placement, false, std::nullopt, false};
    const auto hashes = std::array<std::string, 2>{kHash(rig.Originals()[0]), kHash(rig.Originals()[1])};
    const std::string left = scene.left_alias, right = scene.right_alias;
    for (const auto* one : {&unmoved, &moved}) {
        const std::string which = one == &unmoved ? said("the condition's position") : said("hand position");
        if (!one->ok) continue;
        Expect(one->setup.has_value() && one->setup->composite_placement == std::optional<m2::CompositePlacement>{calibrated},
            which + ": the setup of the capture carries the placement with its counts, calibrated");
        Expect(one->saved.placement == std::optional<m2::CompositePlacement>{calibrated},
            which + ": the reader gives back the placement with its counts, not provisional, the record of the placement read");
        Expect(one->saved.camera_a_sha256 == hashes[0] && one->saved.camera_b_sha256 == hashes[1],
            which + ": the report keeps the originals in alias order (CAM-A's, then CAM-B's, whichever side each is on)");
        const auto text = ReadAll(rig.ReportOf(one->run_id));
        Expect(text.find("\"a0.uncalibrated-still-review.v14\"") != std::string::npos && text.find("\"mountOrientation\"") == std::string::npos,
            which + ": the report is v14 and says the placement in the place of the orientation");
        Expect(text.find("\"rigLayout\":" + std::string(scene.rig_layout) +
                   ",\"provisionalCondition\":false,\"parentConditionSha256\":null,\"rigLayoutRecordUnreadable\":false") != std::string::npos,
            which + ": the report's rigLayout is " + scene.rig_layout + ", calibrated");
        Expect(text.find("\"confirmedPosition\":{\"referenceCamera\":\"" + left + "\",\"targetCamera\":\"" + right + "\",\"serial\":" +
                       std::to_string(one->given.serial) + ",") != std::string::npos &&
                text.find("\"referenceCamera\":\"" + right + "\"") == std::string::npos,
            which + ": the confirmed position names " + left + ", the camera at the left, as the reference and " + right + " as the target");
    }
    // The live log: every line of the position names the camera at the left as the reference and the one at the right as the target (the line of
    // the hand position, serial 4, is among them).
    const std::string roles = "reference_camera=" + left + " target_camera=" + right;
    std::size_t position_lines = 0;
    bool every_line_has_the_roles = true;
    for (const auto& line : LogCopy()) {
        if (line.find("C live_placement serial=") == std::string::npos) continue;
        ++position_lines;
        if (line.find(roles) == std::string::npos) every_line_has_the_roles = false;
    }
    Expect(position_lines >= 1 && every_line_has_the_roles,
        said("the live log's position lines name " + left + " as the reference and " + right + " as the target (" + std::to_string(position_lines) + " lines)"));
    Expect(LogLineHas({"C live_placement serial=4 ", " drawn=1 " + roles}) && !LogLineHas({"C live_placement ", "reference_camera=" + right}),
        said("the live log's position line of the hand position names " + left + " as the reference and " + right + " as the target"));
    RemoveAll(folder);
}

// The placements of kTwelvePlacements (rig_turn_cases.hpp) that this section goes through, with what each is expected to say (the counts in the
// words are clockwise quarter turns; the value of "rigLayout" is written out below for each, not made from the placement):
//   [2]  CAM-A at the left a quarter, CAM-B at the right a quarter;   [3]  CAM-B at the left a quarter, CAM-A at the right a quarter;
//   [6]  CAM-A at the left three, CAM-B at the right three;           [7]  CAM-B at the left three, CAM-A at the right three;
//   [8]  CAM-A at the left a quarter, CAM-B at the right three;       [10] CAM-B at the left a quarter, CAM-A at the right three;
//   [9]  CAM-A at the left three, CAM-B at the right a quarter;       [11] CAM-B at the left three, CAM-A at the right a quarter.
// [8] to [11] are the placements of the twelve whose two sides differ by a half turn (a condition can be calibrated in them: the rig above turns
// each camera about its principal point and both see the raster whole); [9] and [11] are [8] and [10] with the counts exchanged.
// After them, one placement that is not one of the twelve: only the camera at the right is turned, by a half turn (CAM-A at the left not turned,
// CAM-B at the right two), made with rig_turn_cases_detail::Placed (one of the 32 of AllPlacements() that the twelve do not name). Its two counts
// differ, so a mount orientation cannot say it (the condition is a record v4, which MakeQuarterTurnSettings also checks), and the rig above is
// turned about each camera's principal point as for the placements before it.
const std::array<QuarterTurnScene, 9> kQuarterTurnScenes{{
    {"both cameras a quarter, CAM-A at the left", "capture-quarter-a-left", kTwelvePlacements[2], "CAM-A", "CAM-B",
        R"({"left":{"camera":"CAM-A","quarterTurns":1},"right":{"camera":"CAM-B","quarterTurns":1}})"},
    {"both cameras a quarter, CAM-B at the left", "capture-quarter-b-left", kTwelvePlacements[3], "CAM-B", "CAM-A",
        R"({"left":{"camera":"CAM-B","quarterTurns":1},"right":{"camera":"CAM-A","quarterTurns":1}})"},
    {"a quarter at the left and three at the right, CAM-A at the left", "capture-quarter-three-a-left", kTwelvePlacements[8], "CAM-A", "CAM-B",
        R"({"left":{"camera":"CAM-A","quarterTurns":1},"right":{"camera":"CAM-B","quarterTurns":3}})"},
    {"a quarter at the left and three at the right, CAM-B at the left", "capture-quarter-three-b-left", kTwelvePlacements[10], "CAM-B", "CAM-A",
        R"({"left":{"camera":"CAM-B","quarterTurns":1},"right":{"camera":"CAM-A","quarterTurns":3}})"},
    {"both cameras three quarters, CAM-A at the left", "capture-three-quarters-a-left", kTwelvePlacements[6], "CAM-A", "CAM-B",
        R"({"left":{"camera":"CAM-A","quarterTurns":3},"right":{"camera":"CAM-B","quarterTurns":3}})"},
    {"both cameras three quarters, CAM-B at the left", "capture-three-quarters-b-left", kTwelvePlacements[7], "CAM-B", "CAM-A",
        R"({"left":{"camera":"CAM-B","quarterTurns":3},"right":{"camera":"CAM-A","quarterTurns":3}})"},
    {"three at the left and a quarter at the right, CAM-A at the left", "capture-three-then-quarter-a-left", kTwelvePlacements[9], "CAM-A", "CAM-B",
        R"({"left":{"camera":"CAM-A","quarterTurns":3},"right":{"camera":"CAM-B","quarterTurns":1}})"},
    {"three at the left and a quarter at the right, CAM-B at the left", "capture-three-then-quarter-b-left", kTwelvePlacements[11], "CAM-B", "CAM-A",
        R"({"left":{"camera":"CAM-B","quarterTurns":3},"right":{"camera":"CAM-A","quarterTurns":1}})"},
    {"only the camera at the right turned by a half turn, CAM-A at the left", "capture-half-turn-right-only",
        rig_turn_cases_detail::Placed(rig_turn_cases_detail::A, 0, rig_turn_cases_detail::B, 2), "CAM-A", "CAM-B",
        R"({"left":{"camera":"CAM-A","quarterTurns":0},"right":{"camera":"CAM-B","quarterTurns":2}})"},
}};

// Positions estimated from the Live View (#437), through the same capture as a hand position: the estimate at the start of the first Live session
// (auto-start) and the one of the button "自動調整" (auto-button), each said on the pipe with its source and serial, each the mapping of the JPEG to the
// bit and the JPEG of the window's assembly of the same originals and grant (CaptureHere). The estimate is the scripted entrance of the harness
// (one usable position a few hundredths of a millimetre from the condition's base pose), so that what is tested is the hand-over of the position,
// not the estimate. A hand step after the estimate and the button again: the hand position is replaced by the estimate's, and that is what the next
// JPEG is made with. Returns the base pose of the condition and the JPEG of the estimate at the start (the control below compares with them).
struct EstimatedStart {
    Pose base{};
    std::string jpeg_sha256;
};
EstimatedStart EstimatedPositions(StillRig& rig) {
    const auto folder = MakeSettings("capture-live", false, kRegion, true);
    const auto base = BasePoseOf(folder);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(folder, script));
    Expect(agent.session.EstimateConnected(), "estimated: the session has the entrance of the estimate");
    Expect(StartAndDrawOnThePipe(agent).has_value(), "estimated: a picture after the start");
    const auto settled_at = [&](WpdAgentV3PlacementSource source, std::uint32_t serial) {
        return PumpUntil(agent, [&] {
            const auto view = agent.session.PlacementView();
            const auto placement = PipePlacement(agent);
            const auto picture = CompositeFrame(agent);
            return view && view->activity == LivePlacementActivity::idle && placement.source == source && placement.serial == serial && picture &&
                picture->placement_serial == serial && !agent.session.HandBusy();
        }, 30000);
    };
    // The start: one estimate, drawn, said as auto-start with the serial one more than the condition's.
    Expect(settled_at(WpdAgentV3PlacementSource::AutoStart, 2), "estimated: the estimate at the start is drawn and said as auto-start, serial 2");
    const auto start = CaptureHere(agent, rig, "estimated at the start", CaptureOptions{});
    Expect(start.ok && start.given.source == LivePlacementSource::auto_start && start.given.serial == 2 &&
            SameMappingBits(start.given.mapping, ScriptedMapping(base, 1)),
        "estimated at the start: the capture is given the estimate's position");
    // The button: another estimate, said as auto-button with the next serial.
    Expect(settled_at(WpdAgentV3PlacementSource::AutoStart, 2), "estimated: the next session carries the estimate at the start and asks for none");
    Expect(agent.session.AskEstimate(2), "estimated: the button is taken");
    Expect(settled_at(WpdAgentV3PlacementSource::AutoButton, 3), "estimated: the estimate of the button is drawn and said as auto-button, serial 3");
    const auto button = CaptureHere(agent, rig, "estimated by the button", CaptureOptions{});
    Expect(button.ok && button.given.source == LivePlacementSource::auto_button && button.given.serial == 3 &&
            SameMappingBits(button.given.mapping, ScriptedMapping(base, 2)) && button.jpeg_sha256 != start.jpeg_sha256,
        "estimated by the button: the capture is given the new estimate, and makes another JPEG");
    // A hand step, then the button: the estimate replaces the hand position, and the next capture is given it.
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}}, "estimated, a hand step");
    Expect(PipePlacement(agent).source == WpdAgentV3PlacementSource::Manual && PipePlacement(agent).serial == 4, "estimated: the hand step made P manual, serial 4");
    Expect(agent.session.AskEstimate(4), "estimated: the button is taken over a hand position");
    Expect(settled_at(WpdAgentV3PlacementSource::AutoButton, 5), "estimated: the estimate replaced the hand position (auto-button, serial 5)");
    const auto replaced = CaptureHere(agent, rig, "estimated over a hand position", CaptureOptions{});
    Expect(replaced.ok && replaced.given.source == LivePlacementSource::auto_button && !replaced.given.entered.has_value() &&
            SameMappingBits(replaced.given.mapping, ScriptedMapping(base, 3)),
        "estimated over a hand position: the capture is given the estimate, with no hand amounts");
    Expect(script->calls.load() == 3 && !script->hold_expired, "estimated: three estimates, one per start of the condition and per press");
    StopAndWait(agent);
    RemoveAll(folder);
    return {base, start.jpeg_sha256};
}

// Waits until P is said on the pipe with this source and serial, no estimate is asked for or runs, the picture on the pipe carries the serial and
// the hand lane is quiet.
bool EstimateSettledOnThePipe(Agent& agent, WpdAgentV3PlacementSource source, std::uint32_t serial) {
    return PumpUntil(agent, [&] {
        const auto view = agent.session.PlacementView();
        const auto placement = PipePlacement(agent);
        const auto picture = CompositeFrame(agent);
        return view && view->activity == LivePlacementActivity::idle && placement.source == source && placement.serial == serial && picture &&
            picture->placement_serial == serial && !agent.session.HandBusy();
    }, 30000);
}
// The entrance was called `calls` times, and is not called again for a while (nothing asks for an estimate behind the scene's back).
bool CalledOnly(Agent& agent, const ScriptedEstimate& script, int calls) {
    return script.calls.load() == calls && !PumpUntil(agent, [&] { return script.calls.load() != calls; }, 800);
}
// The line of the runtime for a pair capture's request that was admitted while the button's estimate ran (live_registration_runtime.hpp,
// BeginCapture): P before the estimate, nothing waited to be drawn, the estimate's result is dropped.
constexpr const char* kRequestDroppedTheEstimate =
    "C live_capture_request admission=accepted serial=2 source=auto-start dropped_pending=0 dropped_estimate=1 quality_accepted=0";
// The line of the job whose result came in after the request (JobLineLocked; the scripted outcome has no reasons and no detail).
constexpr const char* kButtonEstimateDiscarded = "C live_registration job=full reason=button accept=discarded-stale quality_accepted=0";

// An estimate that runs when a pair capture begins (#437; live_placement.hpp BeginCapture: the capture is given P as it is drawn, the result of the
// estimate that runs is dropped and the ask stays; ApplyCapture: the capture's result ends the ask). The JPEG is the JPEG of the position before
// the estimate (the JPEG that a capture made before the button, of the same originals). Then the two ways a capture ends:
//  1. its JPEG is applied: the ask is gone, and the next Live session runs no estimate;
//  2. it ends with no JPEG (the Agent's job gives the frozen runtime EndCapture): the ask stays, the next Live session runs it once (the button's,
//     its next call of the script), and the JPEG made after it is made with that position.
// The expectations come from the script (the n-th call answers the base pose moved by n steps) and the rules above, not from what the runtime said.
void EstimateRunningWhenACaptureBegins(StillRig& rig) {
    const auto folder = MakeSettings("capture-live-running", false, kRegion, true);
    const auto base = BasePoseOf(folder);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(folder, script));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "running: a picture after the start");
    Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoStart, 2), "running: the estimate at the start is drawn (auto-start, serial 2)");
    // The JPEG of the position before the button, with nothing running.
    const auto before = CaptureHere(agent, rig, "running, the position before the button", CaptureOptions{});
    Expect(before.ok && before.given.source == LivePlacementSource::auto_start && before.given.serial == 2 &&
            SameMappingBits(before.given.mapping, ScriptedMapping(base, 1)),
        "running, the position before the button: the capture is given the estimate at the start");
    Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoStart, 2), "running: the next session draws the estimate at the start and asks for none");

    // 1. The button's estimate runs (held inside the entrance) when the capture begins; the capture's JPEG is applied.
    ClearLog();
    script->held = true;
    Expect(agent.session.AskEstimate(2), "running, applied: the button is taken");
    Expect(PumpUntil(agent, [&] { return script->calls.load() == 2; }, 20000), "running, applied: the button's estimate runs (the entrance is called and held)");
    Expect(PumpUntil(agent, [&] { return RowText(State(agent), "placementNote") == "自動合成中です…"; }, 5000),
        "running, applied: the band says that the estimate runs");
    CaptureOptions applied;
    applied.estimate_dropped = true;
    applied.after_freeze = [&] {
        Expect(LogHas(kRequestDroppedTheEstimate), "running, applied: the request of the capture says that the running estimate is dropped");
        script->held = false;
        Expect(PumpUntil(agent, [&] { return LogHas(kButtonEstimateDiscarded); }, 20000),
            "running, applied: the estimate's result came in after the request and was dropped");
    };
    const auto taken = CaptureHere(agent, rig, "running, a capture while the button's estimate runs", applied);
    Expect(taken.ok && taken.given.source == LivePlacementSource::auto_start && taken.given.serial == 2 && !taken.given.entered.has_value() &&
            SameMappingBits(taken.given.mapping, ScriptedMapping(base, 1)),
        "running, applied: the capture is given the position before the estimate (auto-start, serial 2)");
    Expect(!before.jpeg_sha256.empty() && taken.jpeg_sha256 == before.jpeg_sha256,
        "running, applied: the JPEG is the JPEG of the position before the estimate");
    Expect(SameMappingValue(taken.jpeg_mapping, before.jpeg_mapping), "running, applied: the JPEG's mapping is the mapping of the position before the estimate");
    // The JPEG was applied: the ask ended with it. The next session (started by the chain) draws the position before the estimate and runs nothing.
    Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoStart, 2),
        "running, applied: the next session draws the position before the estimate (auto-start, serial 2), with nothing asked for");
    Expect(CalledOnly(agent, *script, 2), "running, applied: the next session runs no estimate (the applied JPEG ended the ask)");
    Expect(!LogHas("C live_registration job=full reason=button accept=applied"), "running, applied: the dropped estimate is never applied");

    // 2. The button's estimate runs when the capture begins; the capture ends with no JPEG.
    ClearLog();
    script->held = true;
    Expect(agent.session.AskEstimate(2), "running, no JPEG: the button is taken");
    Expect(PumpUntil(agent, [&] { return script->calls.load() == 3; }, 20000), "running, no JPEG: the button's estimate runs");
    std::optional<Session::StillView> view;
    Expect(PumpUntil(agent, [&] { view = agent.session.FreezeStillView(2); return view.has_value(); }, 20000), "running, no JPEG: the picture on the screen can be frozen");
    if (view) {
        Expect(view->grant && view->grant->serial == 2 && view->grant->source == LivePlacementSource::auto_start &&
                SameMappingBits(view->grant->mapping, ScriptedMapping(base, 1)),
            "running, no JPEG: the grant is the position before the estimate");
        Expect(LogHas(kRequestDroppedTheEstimate), "running, no JPEG: the request of the capture says that the running estimate is dropped");
        script->held = false;
        Expect(PumpUntil(agent, [&] { return LogHas(kButtonEstimateDiscarded); }, 20000), "running, no JPEG: the estimate's result was dropped");
        Expect(agent.session.BeginStillClose(), "running, no JPEG: the Live View is asked to stop for the capture");
        auto progress = Session::StillCloseProgress::waiting;
        (void)PumpUntil(agent, [&] { progress = agent.session.PollStillClose(); return progress != Session::StillCloseProgress::waiting; }, 30000);
        Expect(progress == Session::StillCloseProgress::closed, "running, no JPEG: the Live View is closed");
        // The capture ended with nothing to apply, as the Agent's job ends it then.
        agent.session.EndStillClose();
        if (view->runtime) {
            view->runtime->EndCapture();
            const auto left = view->runtime->Status().placement;
            Expect(left.activity == LivePlacementActivity::requested && left.serial == 2 && left.source == LivePlacementSource::auto_start &&
                    SameMappingBits(left.mapping, ScriptedMapping(base, 1)),
                "running, no JPEG: the ask stays and P is the position before the estimate");
        }
    }
    Expect(CalledOnly(agent, *script, 3), "running, no JPEG: nothing runs while Live is closed");
    Expect(StartAndDrawOnThePipe(agent).has_value(), "running, no JPEG: Live starts again");
    Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoButton, 3),
        "running, no JPEG: the next session runs the button's estimate once (auto-button, serial 3)");
    Expect(script->calls.load() == 4 && script->Reason(4) == LiveFullReason::button, "running, no JPEG: the estimate that runs is the button's");
    const auto continued = CaptureHere(agent, rig, "running, the estimate continued after a capture with no JPEG", CaptureOptions{});
    Expect(continued.ok && continued.given.source == LivePlacementSource::auto_button && continued.given.serial == 3 &&
            SameMappingBits(continued.given.mapping, ScriptedMapping(base, 4)) && continued.jpeg_sha256 != before.jpeg_sha256,
        "running, no JPEG: the next capture is given the continued estimate and makes another JPEG");
    Expect(CalledOnly(agent, *script, 4), "running, no JPEG: the continued estimate ran once, and no more");
    Expect(!script->hold_expired, "running: no hold of the entrance ran out");
    StopAndWait(agent);
    RemoveAll(folder);
}

// Hand steps from a position estimated from the Live View, then "自動に戻す" (#437; live_placement.hpp ReturnToAutomatic: P goes back to the position
// before the first hand press, bit for bit, with the source it had). P is the estimate's position again (the script's first call), with the source
// auto-start, the serial one more than the hand position's and no hand mark; the JPEG made there is the JPEG made at the estimated position before the
// hand steps (the same originals), and the way back asks for no estimate.
void EstimatedPositionBackFromHand(StillRig& rig) {
    const auto folder = MakeSettings("capture-live-back", false, kRegion, true);
    const auto base = BasePoseOf(folder);
    auto script = std::make_shared<ScriptedEstimate>();
    Agent agent(EstimateBoundaries(folder, script));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "back: a picture after the start");
    Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoStart, 2), "back: the estimate at the start is drawn (auto-start, serial 2)");
    const auto automatic = CaptureHere(agent, rig, "back, the estimated position", CaptureOptions{});
    Expect(automatic.ok && automatic.given.source == LivePlacementSource::auto_start && automatic.given.serial == 2 &&
            SameMappingBits(automatic.given.mapping, ScriptedMapping(base, 1)),
        "back, the estimated position: the capture is given the estimate at the start");
    Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoStart, 2), "back: the next session carries the estimate");
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::Up, kFine}, {WpdAgentV2Direction::RotateCw, kCoarse}}, "back, hand steps");
    Expect(PipePlacement(agent).source == WpdAgentV3PlacementSource::Manual && PipePlacement(agent).serial == 5, "back: three hand steps made P manual, serial 5");
    const auto by_hand = CaptureHere(agent, rig, "back, the hand position", CaptureOptions{});
    Expect(by_hand.ok && by_hand.given.source == LivePlacementSource::manual && by_hand.given.entered.has_value() &&
            !SameMappingBits(by_hand.given.mapping, ScriptedMapping(base, 1)) && by_hand.jpeg_sha256 != automatic.jpeg_sha256,
        "back, the hand position: the capture is given the hand position and makes another JPEG");
    const auto on_screen = SettledOnThePipe(agent);
    Expect(on_screen.has_value() && *on_screen == 5, "back: the next session carries the hand position (serial 5)");
    // The way back, with the serial of the picture on the pipe.
    Expect(agent.session.ReturnToAutomatic(5), "back: the way back is taken");
    Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoStart, 6),
        "back: P is the estimate at the start again, said as auto-start with the next serial (6)");
    const auto view = agent.session.PlacementView();
    Expect(view && SameMappingBits(view->mapping, ScriptedMapping(base, 1)) && view->source == LivePlacementSource::auto_start &&
            !view->hand_entered.has_value() && !view->hand_base.has_value() && view->hand_returned,
        "back: P is the estimate's position to the bit, with no hand mark, and says that it went back");
    const auto back = CaptureHere(agent, rig, "back, the estimated position after the way back", CaptureOptions{});
    Expect(back.ok && back.given.source == LivePlacementSource::auto_start && back.given.serial == 6 && !back.given.entered.has_value() &&
            SameMappingBits(back.given.mapping, ScriptedMapping(base, 1)),
        "back, after the way back: the capture is given the estimate's position (auto-start, serial 6)");
    Expect(SameMappingValue(back.jpeg_mapping, automatic.jpeg_mapping) && !automatic.jpeg_sha256.empty() && back.jpeg_sha256 == automatic.jpeg_sha256,
        "back, after the way back: the JPEG is the JPEG of the estimated position before the hand steps");
    Expect(CalledOnly(agent, *script, 1), "back: the way back and the captures ask for no estimate");
    Expect(!script->hold_expired, "back: no hold of the entrance ran out");
    StopAndWait(agent);
    RemoveAll(folder);
}

// A control (#437): a copy of the script whose position is moved by this much across the other axis (y) makes the estimate at the start of the same
// condition. The JPEG is then made with the moved position and is another JPEG than the unmoved script's (EstimatedPositions, the same originals): the
// comparisons of the estimated scenes see the estimated position, not a position that would agree with the JPEG whatever the estimate said.
constexpr double kOtherAxisStepMm = 0.05;
void AnotherScriptedPoseMakesAnotherJpeg(StillRig& rig, const EstimatedStart& unmoved) {
    const auto folder = MakeSettings("capture-live-other-pose", false, kRegion, true);
    const auto base = BasePoseOf(folder);
    Expect(SamePoseBits(base, unmoved.base), "control: the condition is the one of the unmoved script (the same base pose to the bit)");
    auto script = std::make_shared<ScriptedEstimate>();
    auto boundaries = Boundaries(folder);
    boundaries.live_estimate = [inner = ScriptedEntrance(script)](const LiveEstimatorInputs& in) {
        auto outcome = inner(in);
        if (outcome.usable) outcome.pose.ty_mm += kOtherAxisStepMm;
        return outcome;
    };
    Agent agent(std::move(boundaries));
    Expect(StartAndDrawOnThePipe(agent).has_value(), "control: a picture after the start");
    Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoStart, 2), "control: the moved estimate at the start is drawn (auto-start, serial 2)");
    auto moved = ScriptedMapping(base, 1);
    moved.pose.ty_mm += kOtherAxisStepMm;
    const auto captured = CaptureHere(agent, rig, "control, the moved script", CaptureOptions{});
    Expect(captured.ok && SameMappingBits(captured.given.mapping, moved) && !SameMappingBits(captured.given.mapping, ScriptedMapping(base, 1)),
        "control: the capture is given the moved position, not the unmoved one");
    Expect(SameMappingValue(captured.jpeg_mapping, moved), "control: the JPEG is made with the moved position");
    Expect(!unmoved.jpeg_sha256.empty() && !captured.jpeg_sha256.empty() && captured.jpeg_sha256 != unmoved.jpeg_sha256,
        "control: the moved position makes another JPEG than the unmoved script's");
    Expect(CalledOnly(agent, *script, 1), "control: one estimate, at the start");
    StopAndWait(agent);
    RemoveAll(folder);
}

// ---------------------------------------------------------------------------------------------------------------------
// The photo scenes: originals that hold a drawing, and conditions of this file's own.
// ---------------------------------------------------------------------------------------------------------------------
// The conditions of these scenes are made by the development tool from the side-by-side rig of pair_review_synthetic.hpp (the shared profile with
// the matrices and the lens of that rig: the cameras side by side, 10 pixels per mm), over a region inside the overlap, at 254 dpi (0.1 mm for a
// pixel). The first half's conditions (a region of 18 x 8 mm at 1016 dpi, and a policy whose seam gate guard band is above its line) are not used: the
// first leaves the estimate nothing to work on, and the second makes the photo correction's row "the seam gate's lines are not usable" hold.
constexpr std::array<long long, 4> kPhotoRegion{600000, 100000, 700000, 300000};
constexpr std::uint32_t kPhotoDpi = 254;
// Where camera B's copy of a drawing lies from the nominal place (mm, document plane): numbers of this file, one pair for each drawing.
constexpr double kFirstShiftXMm = 0.75, kFirstShiftYMm = -0.375;
constexpr double kSecondShiftXMm = -0.5, kSecondShiftYMm = 0.25;

// The registration policy of the photo scenes: the ranges, limits and lines of the sample condition of pair_review_synthetic.hpp (the ones the
// corrected capture of the window's test is known to run with), the seam gate's guard band below its line, and the photo correction's lower limit
// of the seam difference when asked for. `live`: the condition has registration.live with the same limits (the scene of a position estimated from
// the Live View); otherwise live is null, as the photo scenes have always had it (the text is then the same as before the switch was added).
std::string DrawingPolicy(bool with_lower_limit, bool live = false) {
    const std::string limits = "{\"brownLoweAlpha\":8,\"brownLoweBeta\":0.3,\"minimumUniqueBlocks\":2,\"maximumPredictionSigmaPx\":1,\"maximumResidualRmsPx\":0.5,"
                               "\"maximumResidualP95Px\":1,\"maximumBinBiasPx\":0.5,\"convergencePx\":0.02,\"startAgreementPx\":0.3}";
    return std::string("{\"schema\":\"a0.wpd-registration-policy.v1\",\"registration\":{\"envelope\":{\"positionMm\":10,\"rotationDeg\":2,"
               "\"tiltDeg\":1,\"heightPercent\":5},"
               "\"limits\":") + limits + ","
               "\"geometry\":{\"omegaMarginPx\":8,\"guardPx\":72,\"bandHalfWidthPx\":256},\"surfaceEnvelope\":{\"heightMm\":40,\"tiltDeg\":8},"
               "\"applyBeyondEnvelope\":true,\"surfaceScaleWarnPercent\":null,\"parallax\":{\"maxLiftMm\":1},\"live\":" +
        (live ? "{\"limits\":" + limits + "}" : std::string("null")) +
        (with_lower_limit ? std::string(",\"photoCorrection\":{\"minimumSeamDifferencePx\":") + kMadeUpLowerLimitText + "}" : std::string()) +
        "},\"seamGate\":{\"limitPx\":1,\"guardBandPx\":0.25},\"revisionRules\":{\"manualAdjustmentMaxSeamPx\":null}}";
}

// A settings folder of the photo scenes: the policy above, the profile of the side-by-side rig, and a condition v3 made by the tool.
fs::path MakeDrawingSettings(const std::string& name, bool with_lower_limit, bool live = false) {
    const auto root = NewFolder(name);
    WriteAll(root / "wpd-registration-policy.json", DrawingPolicy(with_lower_limit, live));
    const auto source = NewFolder(name + "-profile");
    const auto profile_file = source / "rig-profile.json";
    WriteAll(profile_file, synthetic::ProfileText(ReadAll(profile_path), false));
    FixedConditionV3Request request;
    request.settings_folder = root;
    request.kind = m2::FixedCompositeRevisionKind::created;
    request.profile = profile_file;
    request.region_um = kPhotoRegion;
    request.dpi = kPhotoDpi;
    request.layer_two = m2::LayerTwoStrainDesignV3{64.0, 0.5};
    const auto made = MakeToolCondition(request);
    Expect(made.made, name + ": the tool made the condition v3 of the photo scenes: " + made.message);
    RemoveAll(source);
    return root;
}

// A drawing: a scene of ruled lines, boxes and glyph blocks (similarity_scene.hpp), 5 pixels per mm over the strip around the overlap of the rig
// (X 546 to 756 mm, Y -13 to 485 mm of the document plane); the paper's colour outside it.
struct DrawingWorld {
    similarity_scene::Scene scene;
    static constexpr double kX0 = 546, kY0 = -13, kPerMm = 5;
    explicit DrawingWorld(std::uint64_t seed)
        : scene(similarity_scene::MakeScene(static_cast<int>((756 - kX0) * kPerMm), static_cast<int>((485 - kY0) * kPerMm), 0, 0, seed)) {}
    double At(double x_mm, double y_mm) const {
        const double sx = scene.ox + (x_mm - kX0) * kPerMm, sy = scene.oy + (y_mm - kY0) * kPerMm;
        const int x0 = static_cast<int>(std::floor(sx)), y0 = static_cast<int>(std::floor(sy));
        if (x0 < 0 || y0 < 0 || x0 + 1 >= scene.width || y0 + 1 >= scene.height) return 232;
        const double fx = sx - x0, fy = sy - y0;
        const auto* t = scene.v.data() + static_cast<std::size_t>(y0) * scene.width + x0;
        const auto* b = t + scene.width;
        return (t[0] * (1 - fx) + t[1] * fx) * (1 - fy) + (b[0] * (1 - fx) + b[1] * fx) * fy;
    }
};

// The columns [u0, u1) of a raw frame, as the camera's own projection sees the drawing; the drawing is moved by (shift_x_mm, shift_y_mm) first
// (the drawing that camera B sees is not where the condition has it). The projection is read at the points of a grid of 8 pixels and
// interpolated between them, in four threads.
void FillDrawing(render::BgrImage& image, const render::CameraProjection& camera, unsigned u0, unsigned u1, const DrawingWorld& drawing, double shift_x_mm,
    double shift_y_mm) {
    constexpr unsigned step = 8;
    constexpr unsigned kHeightOfFrame = synthetic::kHeight;
    const unsigned gw = (u1 - u0 + step - 1) / step + 2, gh = (kHeightOfFrame + step - 1) / step + 2;
    std::vector<render::Point> grid(static_cast<std::size_t>(gw) * gh);
    for (unsigned gj = 0; gj < gh; ++gj)
        for (unsigned gi = 0; gi < gw; ++gi) {
            render::Point doc{};
            if (!m2::TryDocumentPointOfRawPixel(camera, {double(u0 + gi * step), double(gj * step)}, doc)) throw std::runtime_error("the profile has no document point for a pixel of the grid");
            grid[static_cast<std::size_t>(gj) * gw + gi] = doc;
        }
    const auto rows = [&](unsigned v0, unsigned v1) {
        for (unsigned v = v0; v < v1; ++v) {
            const unsigned gj = v / step;
            const double fy = (v % step) / double(step);
            auto* out = image.bgr.data() + (static_cast<std::size_t>(v) * synthetic::kWidth + u0) * 3;
            for (unsigned u = u0; u < u1; ++u, out += 3) {
                const unsigned gi = (u - u0) / step;
                const double fx = ((u - u0) % step) / double(step);
                const auto& p00 = grid[static_cast<std::size_t>(gj) * gw + gi];
                const auto& p10 = grid[static_cast<std::size_t>(gj) * gw + gi + 1];
                const auto& p01 = grid[static_cast<std::size_t>(gj + 1) * gw + gi];
                const auto& p11 = grid[static_cast<std::size_t>(gj + 1) * gw + gi + 1];
                similarity_scene::Put(out, drawing.At((p00.x * (1 - fx) + p10.x * fx) * (1 - fy) + (p01.x * (1 - fx) + p11.x * fx) * fy - shift_x_mm,
                    (p00.y * (1 - fx) + p10.y * fx) * (1 - fy) + (p01.y * (1 - fx) + p11.y * fx) * fy - shift_y_mm));
            }
        }
    };
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < 4; ++t) pool.emplace_back(rows, kHeightOfFrame * t / 4, kHeightOfFrame * (t + 1) / 4);
    for (auto& worker : pool) worker.join();
}

// The two originals of one drawing as the two bodies shoot them: camera A sees it where the condition has it, camera B sees it moved by the shift.
std::array<std::vector<unsigned char>, 2> MakeDrawingOriginals(const fs::path& folder, const m2::LoadedFixedCompositeConditionV3& loaded, const DrawingWorld& drawing,
    double shift_x_mm, double shift_y_mm) {
    fs::create_directories(folder);
    auto a = synthetic::Flat(128), b = synthetic::Flat(128);
    const auto& parameters = loaded.profile.parameters;
    FillDrawing(a, parameters.camera_a, 5560, synthetic::kWidth, drawing, 0.0, 0.0);
    FillDrawing(b, parameters.camera_b, 0, 1800, drawing, shift_x_mm, shift_y_mm);
    std::array<std::vector<unsigned char>, 2> bytes;
    for (std::uint32_t i = 0; i < 2; ++i) {
        const auto path = folder / (i == 0 ? "a.jpg" : "b.jpg");
        synthetic::WriteJpeg(path, i == 0 ? a : b);
        bytes[i] = synthetic::ReadBytes(path);
        Must(!bytes[i].empty(), "an original of a drawing was encoded");
    }
    Must(bytes[0] != bytes[1], "the two originals of a drawing can be told apart");
    return bytes;
}

// The photo scenes. Every capture goes through the chain of CaptureHere; the scenes that expect a correction are counted, and a capture that did not
// correct says so and why (DidNotCorrect), so that a scene that is quiet because the capture kept the position can never pass.
void PhotoCorrectedPositionAfterCapture() {
    const auto with_limit = MakeDrawingSettings("photo-with-limit", true);
    const auto without_limit = MakeDrawingSettings("photo-without-limit", false);
    const auto condition = ReadAgentCondition(with_limit, kHash);
    const auto plain = ReadAgentCondition(without_limit, kHash);
    Expect(condition.Read(), "photo: the condition with the lower limit is read");
    Expect(plain.Read(), "photo: the condition without the lower limit is read");
    if (condition.Read() && plain.Read()) {
        const auto& limit = condition.source.loaded_v3->condition.registration.photo_correction;
        Expect(limit.has_value() && limit->minimum_seam_difference_px == kMadeUpLowerLimitPx, "photo: the condition of the scenes carries the lower limit of the seam difference");
        Expect(!plain.source.loaded_v3->condition.registration.photo_correction.has_value(), "photo: the other condition carries none");
        Expect(condition.source.loaded_v3->condition.seam_gate.guard_band_px < condition.source.loaded_v3->condition.seam_gate.limit_px,
            "photo: the seam gate's guard band is below its line (the photo correction reads the lines as usable only so)");

        // The originals: two drawings, each seen by A in place and by B moved. The rig holds the first.
        const auto scratch = NewFolder("photo-originals");
        const DrawingWorld first_drawing(17), second_drawing(29);
        const auto first = MakeDrawingOriginals(scratch / "first", *condition.source.loaded_v3, first_drawing, kFirstShiftXMm, kFirstShiftYMm);
        const auto second = MakeDrawingOriginals(scratch / "second", *condition.source.loaded_v3, second_drawing, kSecondShiftXMm, kSecondShiftYMm);
        RemoveAll(scratch);
        StillRig rig(first);

        // 1. The drawing was swapped and P is the condition's own position. Corrected; the live C then draws the corrected mapping; a retake with the
        // same drawing keeps it; another drawing corrects it again (P is not by hand: after-capture).
        {
            Agent agent(Boundaries(with_limit));
            Expect(StartAndDrawOnThePipe(agent).has_value(), "photo: a picture of the condition's position");
            CaptureOptions swapped;
            swapped.corrected = true;
            swapped.level = m2::GeometryLevel::photo_corrected;
            swapped.control_given_position = true;
            const auto one = CaptureHere(agent, rig, "photo, swapped drawing", swapped);
            Expect(one.ok && one.given.source == LivePlacementSource::fixed_condition && !one.given.entered.has_value() && one.after.has_value(),
                "photo, swapped drawing: P was the condition's own position and the capture corrected it");
            if (one.ok && one.after) {
                CaptureOptions again;
                again.outcome = "kept-difference-within-band";
                const auto two = CaptureHere(agent, rig, "photo, the same drawing again", again);
                Expect(two.ok && two.given.source == LivePlacementSource::after_capture && two.given.serial == one.given.serial + 1 &&
                        SameMappingBits(two.given.mapping, one.after->mapping) && !two.given.entered.has_value(),
                    "photo, the same drawing again: the capture is given the corrected position (after-capture, the new serial)");
                Expect(two.ok && SameMappingValue(two.jpeg_mapping, one.jpeg_mapping), "photo, the same drawing again: the retake is made with the mapping of the first JPEG");
                std::cerr << "  photo, the same drawing again: the retake's JPEG is " << (two.ok && two.jpeg_sha256 == one.jpeg_sha256 ? "the same as" : "another than")
                          << " the corrected JPEG" << std::endl;

                rig.SetOriginals(second);
                CaptureOptions other;
                other.corrected = true;
                other.level = m2::GeometryLevel::photo_corrected;
                // This capture's Live is started late (#449): the corrected mapping waits while Live is stopped, and the first settled picture
                // after the start is baked with it and carries the serial one more (the checks of CaptureHere for a corrected scene).
                other.live_stays_stopped = true;
                const auto three = CaptureHere(agent, rig, "photo, another drawing", other);
                Expect(three.ok && three.given.source == LivePlacementSource::after_capture && SameMappingBits(three.given.mapping, one.after->mapping) &&
                        three.after.has_value() && three.after->source == LivePlacementSource::after_capture,
                    "photo, another drawing: P was the after-capture position and the capture corrected it again");
                Expect(three.ok && !SameMappingValue(three.jpeg_mapping, one.jpeg_mapping), "photo, another drawing: the mapping is another than the first drawing's");
            }
            StopAndWait(agent);
        }

        // 2. The same drawing as the first scene (the photos would correct it), P set by hand: not corrected, the hand position stays.
        {
            rig.SetOriginals(first);
            Agent agent(Boundaries(with_limit));
            Expect(StartAndDrawOnThePipe(agent).has_value(), "photo, hand: a picture of the condition's position");
            MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::Up, kFine}}, "photo, hand steps");
            CaptureOptions by_hand;
            by_hand.outcome = "kept-by-hand";
            const auto held = CaptureHere(agent, rig, "photo, hand position", by_hand);
            Expect(held.ok && held.given.source == LivePlacementSource::manual && held.given.entered.has_value(), "photo, hand position: P is a hand position and stays one");
            StopAndWait(agent);
        }

        // 3. The same drawing, a condition without the lower limit: not corrected, and the scene says it is the limit that is missing.
        {
            Agent agent(Boundaries(without_limit));
            Expect(StartAndDrawOnThePipe(agent).has_value(), "photo, no limit: a picture of the condition's position");
            CaptureOptions no_limit;
            no_limit.outcome = "kept-not-enabled";
            // P is the condition's own position: kept, it gives the level G4 (as the first half's position back at the condition's does).
            no_limit.level = m2::GeometryLevel::g4;
            const auto kept = CaptureHere(agent, rig, "photo, condition without the lower limit", no_limit);
            Expect(kept.ok && kept.given.source == LivePlacementSource::fixed_condition, "photo, condition without the lower limit: P is the condition's own position and stays");
            StopAndWait(agent);
        }

        // The count: every scene that expected a correction got one (and there were two of them).
        std::cerr << "  photo correction: " << scenes_that_corrected << " of " << scenes_expecting_a_correction << " scenes that expected a correction got one" << std::endl;
        Expect(scenes_expecting_a_correction == 2 && scenes_that_corrected == scenes_expecting_a_correction,
            "photo: both scenes that expect a correction ran, and the capture corrected the position in each");
    }
    for (const auto& folder : {with_limit, without_limit}) RemoveAll(folder);
}

// The photo correction after a position estimated from the Live View (#437): a condition of the photo scenes with the lower limit and registration.live,
// the scripted entrance, the first drawing. The estimate at the start (auto-start, the script's first call) is no hand position: the photos correct it,
// the next Live session draws the corrected mapping as after-capture with the serial one more, and nothing of it asks for an estimate. A hand step
// from there: the photos keep it ("kept-by-hand"), and P stays the hand position.
void PhotoCorrectionAfterAnEstimatedPosition() {
    const auto folder = MakeDrawingSettings("photo-live-with-limit", true, true);
    const auto condition = ReadAgentCondition(folder, kHash);
    Expect(condition.Read(), "photo, estimated: the condition with the lower limit and registration.live is read");
    if (condition.Read()) {
        const auto& loaded = *condition.source.loaded_v3;
        Expect(loaded.condition.registration.live.has_value() && loaded.condition.registration.photo_correction.has_value() &&
                loaded.condition.registration.photo_correction->minimum_seam_difference_px == kMadeUpLowerLimitPx,
            "photo, estimated: the condition has registration.live and the lower limit of the seam difference");
        const auto base = BasePoseOf(folder);
        const auto scratch = NewFolder("photo-live-originals");
        const auto first = MakeDrawingOriginals(scratch / "first", loaded, DrawingWorld(17), kFirstShiftXMm, kFirstShiftYMm);
        RemoveAll(scratch);
        StillRig rig(first);
        const int expected_before = scenes_expecting_a_correction, corrected_before = scenes_that_corrected;
        auto script = std::make_shared<ScriptedEstimate>();
        Agent agent(EstimateBoundaries(folder, script));
        Expect(StartAndDrawOnThePipe(agent).has_value(), "photo, estimated: a picture after the start");
        Expect(EstimateSettledOnThePipe(agent, WpdAgentV3PlacementSource::AutoStart, 2), "photo, estimated: the estimate at the start is drawn (auto-start, serial 2)");
        CaptureOptions estimated;
        estimated.corrected = true;
        estimated.level = m2::GeometryLevel::photo_corrected;
        estimated.control_given_position = true;
        const auto one = CaptureHere(agent, rig, "photo, the estimated position", estimated);
        Expect(one.ok && one.given.source == LivePlacementSource::auto_start && one.given.serial == 2 && !one.given.entered.has_value() &&
                SameMappingBits(one.given.mapping, ScriptedMapping(base, 1)),
            "photo, the estimated position: the capture is given the estimate at the start");
        Expect(one.ok && one.after.has_value() && one.after->source == LivePlacementSource::after_capture && one.after->serial == 3 &&
                !SameMappingBits(one.after->mapping, ScriptedMapping(base, 1)),
            "photo, the estimated position: the photos corrected it, and the next session made the corrected mapping P (after-capture, serial 3)");
        Expect(scenes_expecting_a_correction == expected_before + 1 && scenes_that_corrected == corrected_before + 1,
            "photo, the estimated position: the scene expected a correction and got it");
        Expect(CalledOnly(agent, *script, 1), "photo, estimated: the photo correction asks for no estimate of the Live View");
        // A press on the picture before the correction (the screen still showed serial 2): the photos changed P, no hand did, so the press is
        // taken, adds nothing and says that the picture is old. P stays as the photos made it, which is where the development preview leaves it
        // (it has no press that carries the serial of a picture).
        if (one.after.has_value()) {
            Expect(Step(agent, WpdAgentV2Direction::Right, 2, kCoarse) == "PressAccepted", "photo, estimated: a press on the picture before the correction is taken");
            const auto stale_noted = PumpUntil(agent, [&] { return !agent.session.HandBusy() && HandNotice(State(agent)) == LiveHandSeenSerialStaleText(); }, 10000);
            Expect(stale_noted, "photo, estimated: a press on the picture before the correction says that the picture is old");
            const auto runtime_after_stale = agent.session.PositionRuntime();
            Expect(runtime_after_stale != nullptr && SameSnapshot(SnapshotOf(*runtime_after_stale), *one.after),
                "photo, estimated: a press on the picture before the correction leaves P (after-capture, serial 3, no hand amounts) as the photos made it");
            Expect(CalledOnly(agent, *script, 1), "photo, estimated: the press on the old picture asks for no estimate");
        }
        // A hand step from the corrected position: the photos keep it.
        MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}}, "photo, estimated, a hand step");
        CaptureOptions by_hand;
        by_hand.outcome = "kept-by-hand";
        const auto held = CaptureHere(agent, rig, "photo, a hand position after the estimate and the correction", by_hand);
        Expect(held.ok && held.given.source == LivePlacementSource::manual && held.given.entered.has_value() && held.given.serial == 4,
            "photo, a hand position after the estimate and the correction: P is the hand position and stays one");
        Expect(CalledOnly(agent, *script, 1), "photo, estimated: no estimate ran after the start");
        Expect(!script->hold_expired, "photo, estimated: no hold of the entrance ran out");
        StopAndWait(agent);
    }
    RemoveAll(folder);
}

}  // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc != 3) throw std::invalid_argument("expected the repository root and the shared rig profile v2 fixture folder");
        const fs::path root = argv[1], fixtures = argv[2];
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        const auto step = [](const char* name) { std::cerr << "[" << name << "]" << std::endl; };
        const wpd_agent_still_capture_detail::CaptureApartment apartment;
        step("the window's conversion");
        WindowConversionIsStillTheCopy(root);
        AgentPassesItsDeclaration(root);
        const auto normal = MakeSettings("capture-normal", false, kRegion);
        const auto rotated = MakeSettings("capture-rotated", true, kRegion);
        {
            // The first half: originals that hold no scene (blocks of levels), a rig of its own that is gone before the photo scenes make theirs.
            const auto scratch = NewFolder("capture-originals");
            step("originals");
            StillRig rig(MakeOriginals(scratch));
            RemoveAll(scratch);
            step("hand positions, normal mount");
            HandPositionsInTheNormalMount(normal, rig);
            step("hand position, turned mount");
            HandPositionInTheTurnedMount(rotated, rig);
            step("the remake of a capture's composite");
            RemadeCompositeIsTheCaptureOfThatPosition(normal, rig);
            step("stale serials and a press on its way");
            StaleSerialsAndAPressOnItsWay(normal, rig);
            step("a position that the cover check refuses");
            APositionTheCoverCheckRefuses(normal, rig);
            step("a hand position with CAM-B at the left");
            HandPositionWithCamBAtTheLeft(rig);
            for (const auto& scene : kQuarterTurnScenes) {
                step(scene.label);
                HandPositionWithQuarterTurns(rig, scene);
            }
            step("positions estimated from the Live View");
            const auto unmoved = EstimatedPositions(rig);
            step("an estimate that runs when a pair capture begins");
            EstimateRunningWhenACaptureBegins(rig);
            step("hand steps from an estimated position and the way back");
            EstimatedPositionBackFromHand(rig);
            step("a control: another position of the script makes another JPEG");
            AnotherScriptedPoseMakesAnotherJpeg(rig, unmoved);
        }
        for (const auto& folder : {normal, rotated}) RemoveAll(folder);
        step("a position corrected from the photos");
        PhotoCorrectedPositionAfterCapture();
        step("the photo correction after a position estimated from the Live View");
        PhotoCorrectionAfterAnEstimatedPosition();
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << std::endl;
    }
    std::cout << checks << " checks, " << failures << " failures" << std::endl;
    return failures ? 1 : 0;
}
