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
//    that the development window's assembly makes of the same originals and the same grant. That assembly calls ComposePairWithSelection with the
//    position that ConfirmedPositionOfGrant makes; the file of the window cannot be included, so a copy of that function is kept here, and the
//    window's source is read as a file to see that the copy is still the function (when the window no longer holds it, nothing is read).
//  - A capture given no position makes another JPEG than a hand position gives: the comparison sees the position.
//  - After the capture: the frozen runtime is free, P, its serial, its source and the amounts are as they were, the next StartLive carries P, and
//    the picture that is drawn then is baked with the mapping that the JPEG was made with.
//  - A freeze with a serial that is not the one of the picture on the screen (older or not yet reached) gives nothing and holds nothing. A press
//    that has not entered when the capture asks for the position is not in it: the position is the drawn one, the press is counted as not entered,
//    and what the check of that press finds afterwards does not move P.
//  - A position that the cheap cover check of the capture refuses (made here by moving the pose of the position that the frozen view gave, within
//    the envelope; the live view's own checks never let a hand step reach such a position) gives a composite of the condition's mapping at the
//    level G4, with the position kept in the report as given, the check saying it was not used, the reasons of the level in the result's warning,
//    and the window's assembly agrees. P in the live runtime is kept.
// Everything is synthetic. No camera, no pipe, no window. Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
#include "agent_stage2_harness.hpp"

#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "record_root_test_seam.hpp"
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
    const auto flat = WithoutSpaces(Source(root_of_repository, "src/phase0/experimental/live_placement_controls_ui.hpp"));
    const auto function = BodyOf(flat, WithoutSpaces("ConfirmedPositionOfGrant(const LivePlacementGrant& grant){"), "returnposition;}");
    if (function.empty()) {
        std::cerr << "[note] the development window no longer holds ConfirmedPositionOfGrant: the copy is not read against it" << std::endl;
        return;
    }
    const auto expected = WithoutSpaces(
        "ConfirmedPositionOfGrant(const LivePlacementGrant& grant){ namespace m2x=a0::m2::experimental; m2x::ConfirmedPosition position;"
        " position.mapping=grant.mapping; position.source=ConfirmedSourceOf(grant.source); position.serial=grant.serial;"
        " position.condition_sha256=grant.condition_sha256; if(grant.base_source)position.base_source=ConfirmedSourceOf(*grant.base_source);"
        " position.manual_entered=grant.hand_entered; return position;}");
    Expect(function == expected, "the window's ConfirmedPositionOfGrant is the function that this file copies");
    const auto source_of = BodyOf(flat, WithoutSpaces("ConfirmedSourceOf(LivePlacementSource source){"), "return*parsed;}");
    const auto expected_source = WithoutSpaces(
        "ConfirmedSourceOf(LivePlacementSource source){ const auto parsed=a0::m2::experimental::ParseConfirmedPositionSource(LivePlacementSourceCode(source));"
        " if(!parsed)throw std::logic_error(\"a position source that the report does not know\"); return *parsed;}");
    Expect(source_of == expected_source, "the window's ConfirmedSourceOf is the function that this file copies");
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

    // The development window's assembly of a composite from the same originals: ComposePairWithSelection with the position that the window
    // makes of its grant (given here), its own review folder, and a preview geometry of its own (the window's differ from the Agent's).
    std::optional<WindowMade> ComposeAsTheWindow(const WpdAgentStillCaptureSetup& setup, const unsigned view_width, const unsigned view_height,
        const m2::SavedStillReview& product_review, std::optional<m2::ConfirmedPosition> position, const std::string& label) {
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
        const auto composed = ComposePairWithSelection(setup.selection, request, std::nullopt, std::move(position), true);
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
        io.settings_write_hold = [] { return false; };
        if (verified) io.verified_review = [verified](const m2::SavedFixedCompositeRegistration& report) { verified->emplace(report); };
        io.open = [&](std::string_view alias, ProductCaptureSession phase) {
            Must(approved || phase == ProductCaptureSession::Preflight, "unapproved settings never open an exposure session");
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
// A position that the capture's cheap cover check refuses and that its entrance still lets through: within the condition's envelope (0.9 of each
// limit, the two-component limits shared), found with the check that the capture's decision calls (CheckRegisteredMappingCover; a check that throws
// refuses, as the decision treats it). The pose is moved on every component the envelope has, in every combination of the three signs.
// ---------------------------------------------------------------------------------------------------------------------
std::optional<m2::RegisteredMapping> FindMappingTheCoverCheckRefuses(const m2::LoadedFixedCompositeConditionV3& loaded) {
    const auto& envelope = loaded.condition.registration.envelope;
    const double position = 0.9 * envelope.position_mm / std::sqrt(2.0), rotation = 0.9 * envelope.rotation_deg;
    const double tilt = 0.9 * envelope.tilt_deg / std::sqrt(2.0), height = 0.9 * envelope.height_percent;
    for (int code = 0; code < 729; ++code) {
        std::array<int, 6> sign{};
        for (int rest = code, i = 0; i < 6; ++i, rest /= 3) sign[static_cast<std::size_t>(i)] = rest % 3 - 1;
        m2::RegisteredMapping mapping;
        mapping.pose = loaded.condition.base_pose;
        mapping.pose.tx_mm += sign[0] * position;
        mapping.pose.ty_mm += sign[1] * position;
        mapping.pose.rz_deg += sign[2] * rotation;
        mapping.pose.rx_deg += sign[3] * tilt;
        mapping.pose.ry_deg += sign[4] * tilt;
        mapping.pose.tz_percent += sign[5] * height;
        bool covered = false;
        try {
            const auto cover = m2::CheckRegisteredMappingCover(loaded.profile.parameters, mapping, loaded.condition.seam.column, m2::kSeamBlendDesign, 1);
            covered = cover.seam_covered && cover.output_covered;
        } catch (const std::invalid_argument&) {
            covered = false;
        }
        if (!covered) return mapping;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------------------------------
// One capture of the Agent from the picture that is on the screen, and everything that it has to agree with.
// ---------------------------------------------------------------------------------------------------------------------
struct CaptureOptions {
    m2::GeometryLevel level{m2::GeometryLevel::confirmed};
    bool settle{true};                        // wait for the hand lane to be quiet first (not when a press is held on purpose)
    bool control{false};                      // also assemble with no position, and see that it is another JPEG
    bool refuse{false};                       // give the capture a position that its cover check refuses
    std::function<void()> after_freeze;       // called right after the view is frozen
};
struct CaptureAgreement {
    bool ok{false};
    PositionSnapshot given;                   // P just before the freeze
    m2::RegisteredMapping drawn;              // the mapping that the picture on the screen was baked with
    std::string jpeg_sha256;
    unsigned unentered{};
};

const WpdAgentV3Warning* FindWarning(const WpdAgentV3Result& result, WpdAgentV3WarningCode code) {
    for (const auto& warning : result.warnings) if (warning.code == code) return &warning;
    return nullptr;
}

CaptureAgreement CaptureHere(Agent& agent, StillRig& rig, const std::string& label, const CaptureOptions& options) {
    CaptureAgreement agreement;
    if (options.settle) Expect(SettledNow(agent).has_value(), label + ": the picture on the screen is of P");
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

    // The Live View is closed, as the host does before the shutter.
    Expect(agent.session.BeginStillClose(), label + ": the Live View is asked to stop for the capture");
    auto progress = Session::StillCloseProgress::waiting;
    (void)PumpUntil(agent, [&] { progress = agent.session.PollStillClose(); return progress != Session::StillCloseProgress::waiting; }, 30000);
    Expect(progress == Session::StillCloseProgress::closed, label + ": the Live View is closed");
    if (progress != Session::StillCloseProgress::closed) { release(); return agreement; }

    auto setup = product::CaptureSetupFromFrozenView(view->condition, view->drawn.get(), view->grant);
    Expect(setup.position.has_value() && SameMappingBits(setup.position->mapping, agreement.given.mapping) && setup.position->serial == agreement.given.serial &&
            setup.position->manual_entered == agreement.given.entered,
        label + ": the setup of the capture carries P");
    if (!setup.position || !view->condition.source.loaded_v3) { release(); return agreement; }
    LivePlacementGrant window_grant = grant;
    if (options.refuse) {
        const auto refused = FindMappingTheCoverCheckRefuses(*view->condition.source.loaded_v3);
        Expect(refused.has_value(), label + ": a position within the envelope that the cover check refuses exists for this condition");
        if (!refused) { release(); return agreement; }
        setup.position->mapping = *refused;
        window_grant.mapping = *refused;
    }

    auto captured = rig.Capture(setup, label);
    if (!captured) { release(); return agreement; }
    const auto& record = *captured->saved.fixed_composite_registration;
    const auto& registration = record.registration;
    const auto level_name = [](m2::GeometryLevel level) { return std::string(m2::GeometryLevelCode(level)); };
    std::cerr << "  " << label << ": level " << level_name(registration.level.level) << ", serial " << agreement.given.serial << ", unentered presses "
              << agreement.unentered << std::endl;

    // The report: the position as given, the level it was made at, and the mapping of the JPEG.
    Expect(registration.confirmed_position.has_value() && SamePositionValue(*registration.confirmed_position, *setup.position),
        label + ": the report holds the position that the capture was given, as it was given");
    Expect(registration.level.level == options.level, label + ": the level is " + level_name(options.level) + ", not " + level_name(registration.level.level));
    Expect(!registration.composite_fallback.has_value() && !registration.refused_position.has_value(), label + ": the report has no last resort and no refused position");
    Expect(registration.confirmed_check.has_value() && registration.confirmed_check->used == (options.level == m2::GeometryLevel::confirmed),
        label + ": the check says the position was used exactly when the level is confirmed");
    Expect(!registration.level.mapping.parallax.has_value(), label + ": the JPEG's mapping has no layer 2");
    if (!options.refuse) {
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
                   warning->text.find("出力の端にどちらのカメラも写していない所が残るため") != std::string::npos),
            label + ": the result tells that the cover check refused the position");
    }

    // The development window's assembly of the same originals with the same grant.
    agreement.jpeg_sha256 = captured->saved.jpeg_sha256;
    const auto window = rig.ComposeAsTheWindow(setup, view->drawn->view_width, view->drawn->view_height, captured->saved, WindowConfirmedPositionOfGrant(window_grant), label);
    if (window) {
        const auto& other = window->saved.fixed_composite_registration->registration;
        Expect(window->jpeg_sha256 == captured->saved.jpeg_sha256, label + ": the capture's JPEG is the JPEG of the window's assembly of the same originals and grant");
        Expect(other.level.level == registration.level.level && SameMappingValue(other.level.mapping, registration.level.mapping) &&
                other.confirmed_position.has_value() && SamePositionValue(*other.confirmed_position, *registration.confirmed_position) &&
                SameCheckValue(other.confirmed_check, registration.confirmed_check) && other.composite_fallback == registration.composite_fallback,
            label + ": the window's report says what the capture's report says of the position and the level");
    }
    if (options.control) {
        const auto control = rig.ComposeAsTheWindow(setup, view->drawn->view_width, view->drawn->view_height, captured->saved, std::nullopt, label + " (no position)");
        Expect(control.has_value() && control->jpeg_sha256 != captured->saved.jpeg_sha256,
            label + ": a capture that is given no position makes another JPEG (the comparison sees the position)");
    }

    // The answer goes back to the frozen runtime, as the Agent's job does it; then Live starts again, as the host does.
    agent.session.EndStillClose();
    try {
        product::ApplyVerifiedReview(*view->runtime, *captured->verified);
    } catch (const std::exception& error) {
        Expect(false, label + ": the verified review is applied: " + error.what());
        view->runtime->EndCapture();
    }
    Expect(!runtime->Status().placement.capturing, label + ": P is free after the answer");
    Expect(SameSnapshot(SnapshotOf(*runtime), agreement.given), label + ": the answer leaves P, its serial, its source and its amounts as they were");
    Expect(StartAndDraw(agent).has_value(), label + ": Live starts again with a picture");
    Expect(SettledNow(agent).has_value(), label + ": the picture after the capture is of P");
    const auto carried_runtime = agent.session.PositionRuntime();
    const auto after = agent.session.LastPicture();
    Expect(carried_runtime != nullptr && carried_runtime != runtime && after.has_value() && after->plan != nullptr && after->plan->live != nullptr,
        label + ": the next session has a runtime of its own and a picture");
    if (carried_runtime && after && after->plan && after->plan->live) {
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
        const auto settled = SettledNow(agent);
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
    Expect(StartAndDraw(agent).has_value(), "normal: a picture of the condition's position");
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
    Expect(StartAndDraw(agent).has_value(), "rotated: a picture of the condition's position");
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::Up, kFine}, {WpdAgentV2Direction::RotateCw, kCoarse}}, "rotated, steps");
    CaptureOptions options;
    options.control = true;
    const auto captured = CaptureHere(agent, rig, "rotated, hand position", options);
    Expect(captured.ok && captured.given.source == LivePlacementSource::manual, "rotated, hand position: P is a hand position");
    StopAndWait(agent);
}

// A serial that is not the one of the picture on the screen, and a press that is on its way when the capture asks.
void StaleSerialsAndAPressOnItsWay(const fs::path& folder, StillRig& rig) {
    Agent agent(Boundaries(folder));
    Expect(StartAndDraw(agent).has_value(), "stale: a picture of the condition's position");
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
    Expect(SettledNow(agent).has_value() && SameSnapshot(SnapshotOf(*agent.session.PositionRuntime()), on_screen), "on its way: the late result did not move P");
    StopAndWait(agent);
}

// A position that the cheap cover check of the capture refuses.
void APositionTheCoverCheckRefuses(const fs::path& folder, StillRig& rig) {
    Agent agent(Boundaries(folder));
    Expect(StartAndDraw(agent).has_value(), "refused: a picture of the condition's position");
    MoveBy(agent, {{WpdAgentV2Direction::Right, kCoarse}}, "refused, one step");
    CaptureOptions options;
    options.refuse = true;
    options.level = m2::GeometryLevel::g4;
    const auto captured = CaptureHere(agent, rig, "refused position", options);
    Expect(captured.ok && captured.given.source == LivePlacementSource::manual, "refused position: P of the live runtime is a hand position and stays one");
    StopAndWait(agent);
}

// A position that the photo correction moved is not in the product yet: the capture's compose call gives the declaration false and
// ApplyVerifiedReview refuses the level photo-corrected. This is where the case goes when the change that takes it is in, in the same chain as
// CaptureHere: a condition with the lower limit of the correction; the report's level photo-corrected with the corrected mapping; the frozen runtime
// takes that mapping; the picture that the next StartLive draws is baked with it; and the JPEG is the window's assembly with the declaration true.
// Nothing is checked here until then (no Expect: a case that checks nothing must not count as one).
void PhotoCorrectedPositionAfterCapture() {
    std::cerr << "  (not written yet: waits for the change that makes the live view take a position corrected from the photos)" << std::endl;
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
        const auto normal = MakeSettings("capture-normal", false, kRegion);
        const auto rotated = MakeSettings("capture-rotated", true, kRegion);
        const auto scratch = NewFolder("capture-originals");
        step("originals");
        StillRig rig(MakeOriginals(scratch));
        RemoveAll(scratch);
        step("hand positions, normal mount");
        HandPositionsInTheNormalMount(normal, rig);
        step("hand position, turned mount");
        HandPositionInTheTurnedMount(rotated, rig);
        step("stale serials and a press on its way");
        StaleSerialsAndAPressOnItsWay(normal, rig);
        step("a position that the cover check refuses");
        APositionTheCoverCheckRefuses(normal, rig);
        step("a position corrected from the photos");
        PhotoCorrectedPositionAfterCapture();
        for (const auto& folder : {normal, rotated}) RemoveAll(folder);
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << std::endl;
    }
    std::cout << checks << " checks, " << failures << " failures" << std::endl;
    return failures ? 1 : 0;
}
