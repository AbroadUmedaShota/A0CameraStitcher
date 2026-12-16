// The live picture and the JPEG of a capture agree after a one-button recalibration, through the functions that the product Agent calls (no mapping,
// position or name is made again in this file). The stage 2 session runs as in agent_stage2_harness.hpp (fake cameras, 640 x 424 frames) on a settings
// folder that is the place the Agent's own sinks write to: <known folder>\phase0 of a record root in a temporary folder. The shots of the calibration are
// taken from the picture that is on the screen, as a pair capture is (FreezeStillView, the Live View closed, CaptureSetupFromFrozenView, then
// RunWpdAgentStillCapture on two fake bodies with the purpose of the shot). The desk of the calibration (wpd_agent_recalibration_desk.hpp) runs on the
// Agent's sinks with a stand-in for the estimate (the job's own steps after it are the real ones), the new revision is written into that settings
// folder, and the host starts Live again. This file is the second source of a0_agent_stage4_live_agreement_tests: the first source holds the main
// function and the scenes of the capture path; RunCalibratedLiveAgreementScenes below is called from it.
//
//  - After a calibration is used, with the position moved by hand before it (12 px to the right and 0.2 degrees clockwise, the coarse steps): the
//    next Live starts at the new revision's own position, the hand position is dropped (the session says so), the picture that is drawn is baked with
//    that position, and the JPEG of the next pair capture is made with the mapping that the picture was baked with. Then the same hand steps are made
//    on the new revision, and the JPEG follows the picture there too. Every pair capture here is compared with the JPEG of the development window's
//    assembly of the same originals and position, and the JPEGs before and after the calibration are told apart. The calibration is used once with a
//    result that is not checked ("use unchecked") and, when the stand-in gives a checked result on a rendered pair, once with "use".
//  - The composite that the desk makes after the decision (the stage 4 "decided" composite) is the JPEG of an ordinary pair capture of the same
//    originals: with the position the shot was taken at (a hand position) when the calibration is not used (quit, a revision that could not be
//    written, a drawing shot that only a deadline stopped), and with the new revision's own position when it is used. It is also the JPEG of
//    the development window's decided pair of the same originals (a copy of the window's assembly in this file, held to the window's text by
//    settings_root_source_tests.cmake): the same JPEG and the same position in the report, with the hand position of the shots when the
//    calibration is not used and with the new revision's own position when it is used. A drawing shot that only a deadline stopped is judged the
//    same way by the two screens (RecalibrationCaptureEndOf) and the window composes it through the same decided pair, so that way is compared
//    with the window too.
//  - The composite after a calibration that was used is made with the new revision's own position, what an ordinary capture right after the
//    condition changed is given: the report names the new revision, records that position, and its mapping is the one of the first picture of
//    Live at the new revision. The scenes also print, for the same originals, how far the sample of the result screen (made with no position) is
//    from it at the seam (a line that starts with NOTE).
//  - A shot that fails (a stop of the capture), a result whose sample cannot be read back, a sink that throws, a job that has no place for its record:
//    nothing is written to the settings folder (its bytes are the same after), and the flow goes where its table says.
//  - The mark of a calibration that is read through a junction in the place of its folder is "unknown", and the same folder as a plain folder is read.
//    A symbolic link needs a privilege to be made and is not made here.
// Everything is synthetic. No camera, no pipe, no window, and no real folder. Argument 2 of the program is the shared rig profile v2 fixture folder.
#include "agent_stage2_harness.hpp"

#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/phase0/experimental/live_capture_handoff.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/recalibration_confirm_core.hpp"
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/recalibration_mark_reader.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_desk.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/record_store/agent_settings.hpp"
#include "agent_recalibration_compose.hpp"
#include "record_root_test_seam.hpp"
#include "wpd_still_fake.hpp"

#include <winioctl.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace records = a0::phase0::record_store;
namespace render = a0::m2::render;
namespace synthetic = a0::phase0::experimental::pair_synthetic;
namespace product = a0::phase0::experimental::wpd_agent_product_still_detail;
namespace rc = a0::m2::experimental::recalibration;
namespace cr = a0::m2::experimental::content_registration;
namespace m2e = a0::m2::experimental;

namespace {

void Must(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// ---------------------------------------------------------------------------------------------------------------------
// Values. A report is written in text and read back, and a zero may come back with another sign; every other bit is compared.
// ---------------------------------------------------------------------------------------------------------------------
bool SameNumber(double a, double b) { return BitsOf(a) == BitsOf(b) || (a == 0 && b == 0); }
bool SamePoseValue(const cr::PoseParameters& a, const cr::PoseParameters& b) {
    return SameNumber(a.rx_deg, b.rx_deg) && SameNumber(a.ry_deg, b.ry_deg) && SameNumber(a.rz_deg, b.rz_deg) && SameNumber(a.tx_mm, b.tx_mm) &&
        SameNumber(a.ty_mm, b.ty_mm) && SameNumber(a.tz_percent, b.tz_percent);
}
bool SameSurfaceValue(const m2::SurfacePlane& a, const m2::SurfacePlane& b) {
    return SameNumber(a.h0_mm, b.h0_mm) && SameNumber(a.slope_x, b.slope_x) && SameNumber(a.slope_y, b.slope_y);
}
bool SameMappingValue(const m2::RegisteredMapping& a, const m2::RegisteredMapping& b) {
    return SamePoseValue(a.pose, b.pose) && SameSurfaceValue(a.surface, b.surface) && a.parallax.has_value() == b.parallax.has_value();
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

// Every path under a folder with the bytes of every file: two of these are equal when nothing was added, removed or changed.
std::map<std::string, std::string> FolderBytes(const fs::path& folder) {
    std::map<std::string, std::string> result;
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const std::string relative = it->path().lexically_relative(folder).generic_string();
        std::error_code type_error;
        result[relative] = it->is_directory(type_error) ? std::string("dir") : "file:" + ReadAll(it->path());
    }
    return result;
}

bool Exists(const fs::path& path) {
    std::error_code ignored;
    return fs::exists(fs::symlink_status(path, ignored));
}

// ---------------------------------------------------------------------------------------------------------------------
// Originals. Three kinds, all full size (7360 x 4912) as the profile's cameras fix it:
//  - blocks of 8 x 8 pixels with a level each (the JPEG's own block size), so that a position that differs by a fraction of a source pixel draws
//    other edges: the originals of the ordinary pair captures;
//  - flat pictures: the pair of a calibration whose result is not checked;
//  - a rendered paper that both cameras see (camera A moved 20 mm and camera B 50 mm): the pair on which the stand-in's result can be checked.
// ---------------------------------------------------------------------------------------------------------------------
using Originals = std::array<std::vector<unsigned char>, 2>;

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
Originals MakeBlockOriginals(const fs::path& folder) {
    fs::create_directories(folder);
    Originals bytes;
    for (std::uint32_t i = 0; i < 2; ++i) {
        const auto path = folder / (i == 0 ? "a.jpg" : "b.jpg");
        synthetic::WriteJpeg(path, BlockPattern(i + 1));
        bytes[i] = synthetic::ReadBytes(path);
        Must(!bytes[i].empty(), "a block original was encoded");
    }
    Must(bytes[0] != bytes[1], "the two block originals can be told apart");
    return bytes;
}
Originals MakeFlatOriginals(const fs::path& folder) {
    const auto frames = synthetic::WriteFrames(folder, synthetic::Flat(128), synthetic::Flat(131));
    Originals bytes{synthetic::ReadBytes(frames.a), synthetic::ReadBytes(frames.b)};
    Must(!bytes[0].empty() && !bytes[1].empty() && bytes[0] != bytes[1], "the two flat originals can be told apart");
    return bytes;
}

struct Texture {
    static constexpr double kLeft = -30, kTop = -30;
    struct Octave {
        double spacing, amplitude;
        int columns, rows;
        std::vector<float> nodes;
    };
    std::vector<Octave> octaves;
    explicit Texture(std::uint64_t seed) {
        const double widths[]{10.0, 4.0, 1.6};
        const double amplitudes[]{70.0, 55.0, 45.0};
        std::uint64_t state = seed;
        const auto next = [&] {
            state += 0x9e3779b97f4a7c15ull;
            std::uint64_t z = state;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
            z ^= z >> 31;
            return z;
        };
        for (int k = 0; k < 3; ++k) {
            Octave o{widths[k], amplitudes[k], static_cast<int>(1400 / widths[k]) + 3, static_cast<int>(560 / widths[k]) + 3, {}};
            o.nodes.resize(static_cast<std::size_t>(o.columns) * static_cast<std::size_t>(o.rows));
            for (auto& v : o.nodes) v = static_cast<float>(static_cast<double>(next() >> 11) / 9007199254740992.0 * 2.0 - 1.0);
            octaves.push_back(std::move(o));
        }
    }
    [[nodiscard]] double operator()(double x, double y) const {
        double value = 128;
        for (const auto& o : octaves) {
            const double gx = (x - kLeft) / o.spacing, gy = (y - kTop) / o.spacing;
            const int ix = std::clamp(static_cast<int>(std::floor(gx)), 0, o.columns - 2), iy = std::clamp(static_cast<int>(std::floor(gy)), 0, o.rows - 2);
            const double tx = std::clamp(gx - ix, 0.0, 1.0), ty = std::clamp(gy - iy, 0.0, 1.0);
            const double sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
            const auto node = [&](int cx, int cy) {
                return static_cast<double>(o.nodes[static_cast<std::size_t>(cy) * static_cast<std::size_t>(o.columns) + static_cast<std::size_t>(cx)]);
            };
            const double top = node(ix, iy) * (1 - sx) + node(ix + 1, iy) * sx, bottom = node(ix, iy + 1) * (1 - sx) + node(ix + 1, iy + 1) * sx;
            value += o.amplitude * (top * (1 - sy) + bottom * sy);
        }
        return value;
    }
};
render::BgrImage RenderFrame(const render::Matrix3& h, const Texture& paper) {
    render::BgrImage image{synthetic::kWidth, synthetic::kHeight, std::vector<std::uint8_t>(static_cast<std::size_t>(synthetic::kWidth) * synthetic::kHeight * 3)};
    const auto inverse = render::Invert(h);
    std::vector<std::thread> threads;
    for (unsigned w = 0; w < 2; ++w)
        threads.emplace_back([&, w] {
            for (unsigned v = w; v < synthetic::kHeight; v += 2)
                for (unsigned u = 0; u < synthetic::kWidth; ++u) {
                    render::Point sheet{};
                    const auto value = render::TryTransform(inverse, {static_cast<double>(u), static_cast<double>(v)}, sheet) ? paper(sheet.x, sheet.y) : 128.0;
                    auto* at = &image.bgr[(static_cast<std::size_t>(v) * synthetic::kWidth + u) * 3];
                    at[0] = at[1] = at[2] = static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
                }
        });
    for (auto& t : threads) t.join();
    return image;
}
render::Matrix3 MultiplyMatrices(const render::Matrix3& a, const render::Matrix3& b) {
    render::Matrix3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) r[static_cast<std::size_t>(3 * i + j)] += a[static_cast<std::size_t>(3 * i + k)] * b[static_cast<std::size_t>(3 * k + j)];
    return r;
}
Originals MakeRenderedOriginals(const fs::path& folder) {
    const Texture paper(7919317);
    const render::Matrix3 home_a{10, 0, 100, 0, 10, 100, 0, 0, 1}, home_b{10, 0, -5660, 0, 10, 100, 0, 0, 1};
    const auto moved = [](double mm) { return render::Matrix3{1, 0, -mm, 0, 1, 0, 0, 0, 1}; };
    const auto frames = synthetic::WriteFrames(folder, RenderFrame(MultiplyMatrices(home_a, moved(20)), paper), RenderFrame(MultiplyMatrices(home_b, moved(50)), paper));
    Originals bytes{synthetic::ReadBytes(frames.a), synthetic::ReadBytes(frames.b)};
    Must(!bytes[0].empty() && !bytes[1].empty() && bytes[0] != bytes[1], "the two rendered originals can be told apart");
    return bytes;
}

// ---------------------------------------------------------------------------------------------------------------------
// The settings: a rig of two cameras side by side, a condition v3 as revision 1 (the sample condition of the pair review scenes).
// ---------------------------------------------------------------------------------------------------------------------
std::string RigText() {
    using synthetic::detail::WithMatrix;
    return WithMatrix(WithMatrix(ReadAll(profile_path), 0, {10, 0, 100, 0, 10, 100}), 1, {10, 0, -5660, 0, 10, 100});
}
void MakeSettingsFolder(const fs::path& folder) {
    auto condition = synthetic::SampleCondition(folder, RigText(), m2::MountOrientation::normal, synthetic::Raster(560000, 100000, 740000, 260000, 254));
    condition.registration.envelope = {5, 1, 0.5, 2};
    condition.registration.surface_envelope = m2::SurfaceEnvelope{10, 2};
    condition.registration.limits.convergence_px = 0.05;
    condition.registration.limits.minimum_unique_blocks = 2;
    m2::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = folder / std::string(m2::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2::WriteFixedCompositeConditionV3(revisions, condition);
}
std::optional<m2::LoadedFixedCompositeConditionV3> ActiveRevision(const fs::path& settings) {
    return m2::LoadActiveFixedCompositeRevisionV3(settings / std::string(m2::kFixedCompositeRevisionFolderName), kHash);
}

// ---------------------------------------------------------------------------------------------------------------------
// The stand-in for the estimate: the real pieces after it (the candidate, its creation check, the sample composite, the gate) run on a proposal that
// says "verified", with camera B 30 mm from where the profile has it.
// ---------------------------------------------------------------------------------------------------------------------
constexpr const char* kRecord = "{\"schema\":\"test-record\"}";
render::Point Project(const render::Matrix3& h, render::Point x) {
    render::Point p{};
    if (!render::TryTransform(h, x, p)) throw std::runtime_error("projection failed");
    return p;
}
cr::PoseParameters PoseForShift(const render::CameraProjection& camera_b, double shift_mm) {
    const cr::PoseModel model(camera_b);
    const render::Point x0{934, 236};
    const auto target = Project(camera_b.document_to_image, {x0.x - shift_mm, x0.y});
    const auto at = [&](double tx) { return Project(model.CameraHomography(cr::PoseParameters{0, 0, 0, tx, 0, 0}), x0).x - target.x; };
    double a = 0, b = 1;
    for (int i = 0; i < 6; ++i) {
        const double fa = at(a), fb = at(b);
        if (fa == fb) break;
        const double c = b - fb * (b - a) / (fb - fa);
        a = b;
        b = c;
    }
    return cr::PoseParameters{0, 0, 0, b, 0, 0};
}
rc::Proposal ReadyProposal(const rc::Inputs& in) {
    if (in.progress)
        for (const auto stage : {rc::Stage::wide_search, rc::Stage::fine_fit}) in.progress(stage);
    const auto parent = a0::m2::RigProfileV2::Parse(in.profile_bytes).ValidateCalibrationForEvaluation(in.active.raster, render::Resampling::bilinear);
    const auto pose = PoseForShift(parent.camera_b, 30.0);
    const rc::ProfileFit fit{0.1, 0.3, 50};
    rc::Proposal p = rc::ProposeFromPose(in, pose, fit, kRecord);
    p.wide_performed = true;
    p.wide.determined = true;
    p.wide.tiles_agreed = 21;
    p.wide.correspondences = 14;
    p.wide.pose = cr::PoseParameters{0, 0, 0.8, 30.0, -1.7, 0};
    p.wide.residual_rms_mm = 1.25;
    p.wide.residual_max_mm = 3.5;
    p.fine_raster = in.active.raster;
    if (in.progress) in.progress(rc::Stage::verify);
    p.estimate.state = cr::RegistrationState::verified;
    p.estimate.has_estimate = true;
    p.verification.performed = true;
    p.verification.limit_px = in.active.registration.limits.convergence_px;
    p.verification.state = cr::RegistrationState::verified;
    p.verification.passed = true;
    p.ready = p.candidate.has_value() && p.refusals.empty();
    return p;
}
rc::MatGridReading ReadingOf(std::size_t camera) {
    const double d = static_cast<double>(camera) + 1.0;
    rc::MatGridReading r;
    r.measured = true;
    r.lattice_to_plane = {0.0101 * d, 0.00031 * d, -0.2127 * d, -0.00027 * d, 0.0099 * d, -0.1043 * d, 0.000001 * d, -0.0000007 * d, 1.0};
    r.tilt_deg_by_method = {1.25 * d, 1.3 * d, 1.21 * d};
    r.tilt_deg = 1.25 * d;
    r.method_spread_deg = 0.0937 * d;
    r.fit = rc::ProfileFit{0.41 * d, 1.73 * d, static_cast<unsigned>(2000 + camera)};
    r.visible_fraction = 0.35 * d;
    r.lines = {static_cast<unsigned>(21 + camera), static_cast<unsigned>(17 + camera)};
    r.settle_step_px = 0.0123 * d;
    for (int k = 0; k < 5 + static_cast<int>(camera); ++k)
        r.nodes.push_back(rc::mat::IntersectionNode{k - 2, 3 * k - 1, rc::mat::Point{0.01 * k * d - 0.07, -0.02 * k * d + 0.031}});
    return r;
}
RecalibrationComputation StandInComputation() {
    RecalibrationComputation c;
    c.propose = [](const rc::Inputs& in) { return ReadyProposal(in); };
    c.measure_grid = [](const render::BgrImage&, std::string_view alias, const render::CameraProjection&) { return ReadingOf(alias == "CAM-A" ? 0 : 1); };
    c.propose_from_mat = [](const rc::Inputs& in, const std::array<rc::MatGridReading, 2>&, const std::array<std::string, 2>&, std::int64_t) {
        return ReadyProposal(in);
    };
    return c;
}

// ---------------------------------------------------------------------------------------------------------------------
// Two fake bodies, a record root in a folder of the test whose settings folder is the one the Agent's sinks write to, and the capture of the product
// Agent (RunWpdAgentStillCapture) on them, for every purpose.
// ---------------------------------------------------------------------------------------------------------------------
struct CaptureTaken {
    WpdAgentStillCaptureCompletion completion;
    std::optional<m2::SavedFixedCompositeRegistration> verified;   // what the host is given when the review is verified
    std::optional<m2::SavedStillReview> saved;                     // the report of a composite, read back from its file
    std::string run_id;
    std::string log;                                               // the capture's own log lines in order, for the message of a check that fails
};
struct WindowMade {
    std::string jpeg_sha256;
    m2::SavedStillReview saved;
};
using AtShutter = std::function<void(WpdAgentStillCaptureControl&)>;

// What the development window keeps of the pair of a calibration's drawing for the composite that a decision makes of it (RecalibrationCaptureRecord,
// wpd_recalibration_ui.hpp): the two originals with their SHA-256, the id of the pair, and what the shot was asked for with: the geometry that every
// pair capture is given and the position that C was drawn with at that moment. This is a copy of what the window does with it; the source check
// settings_root_source_tests.cmake holds the copy to the window's own text.
struct WindowRecord {
    std::array<fs::path, 2> originals;
    std::array<std::string, 2> sha;
    std::string pair_id;
    std::optional<m2e::PreviewReviewGeometry> geometry;
    std::optional<m2e::ConfirmedPosition> position;
    // The condition that C was drawn with when the shot was asked for: the selection of the shot, which the Agent's shot names as its own
    // condition_sha256 (the window keeps it beside the position, but does not take it from the position: a pair shot with no position drawn has it too).
    std::string condition_sha256;
};

// The position that the window gives its decided pair: the one rule of DecidedPairPosition, which the Agent's desk uses too. The position of the shot,
// as long as the condition in force is the one the shot was taken under; a condition that was replaced meanwhile (a calibration that was used) drops
// it, a position set by hand with it, for the new condition's own position; "quit", a result that cannot be used and a confirmation that wrote
// nothing leave the condition as it was, so the position is given as it was.
std::optional<m2e::ConfirmedPosition> RecalibrationDecidedPosition(const WindowRecord& record, const m2e::FixedCompositeSelection& selection) {
    const auto* condition = selection.loaded ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded) : nullptr;
    return DecidedPairPosition(record.condition_sha256, record.position, condition);
}

class CaptureHouse {
public:
    explicit CaptureHouse(Originals originals)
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
        const auto first = Run(records::RunId::Check("run-100-1").value(), {}, WpdAgentCapturePurpose::pair, false, nullptr, {});
        Must(first.settings && first.settings->bodies[0] == first.settings->bodies[1], "both bodies gave their settings");
        const auto approval = WpdAgentCaptureApprovalRecord(digest_, first.settings->bodies[0]);
        records::WriteApprovedSettingsExclusive(root_, std::vector<unsigned char>(approval.begin(), approval.end()),
            WpdAgentStillClock::now() + std::chrono::seconds{5});
    }
    ~CaptureHouse() { RemoveAll(folder_); }
    CaptureHouse(const CaptureHouse&) = delete;
    CaptureHouse& operator=(const CaptureHouse&) = delete;

    [[nodiscard]] const fs::path& Folder() const { return folder_; }
    [[nodiscard]] fs::path Settings() const { return folder_ / "A0CameraStitcher" / "phase0"; }
    [[nodiscard]] const std::string& Digest() const { return digest_; }
    void SetOriginals(Originals originals) { originals_ = std::move(originals); }

    // One capture of the Agent, with the setup that is given, for the purpose that is given. `at_shutter` runs when a shutter reaches a body.
    CaptureTaken Capture(const WpdAgentStillCaptureSetup& setup, WpdAgentCapturePurpose purpose, AtShutter at_shutter = {}) {
        const auto id = records::RunId::Check("run-100-" + std::to_string(++run_serial_)).value();
        CaptureTaken taken;
        taken.run_id = id.Str();
        taken.completion = Run(id, setup, purpose, true, &taken.verified, std::move(at_shutter));
        {
            std::lock_guard<std::mutex> lock(log_mutex_);
            taken.log = std::move(capture_log_);
            capture_log_.clear();
        }
        if (purpose == WpdAgentCapturePurpose::pair && taken.completion.result.kind == WpdAgentV3ResultKind::Composite) {
            const auto report = root_.Path() / "pairs" / id.Str() / "review" / "uncalibrated-review.json";
            taken.saved = m2::LoadSavedStillReview(report);
        }
        return taken;
    }

    // The development window's assembly of a composite from the same originals: ComposePairWithSelection with the position that the window makes of
    // its grant (given here), its own review folder, and a preview geometry of its own. The window declares that its live view takes a position
    // corrected from the photos.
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
        const auto composed = ComposePairWithSelection(setup.selection, request, std::nullopt, std::move(position), true, true);
        Expect(composed.review.has_value(), label + ": the window's assembly made a composite: " + composed.detail);
        if (!composed.review) return std::nullopt;
        WindowMade made;
        made.jpeg_sha256 = composed.review->sha256;
        made.saved = m2::LoadSavedStillReview(composed.review->report);
        Expect(made.saved.jpeg_sha256 == made.jpeg_sha256, label + ": the window's report names the JPEG it made");
        return made;
    }

    // The development window's decided pair of a calibration (ComposeDecidedRecalibrationPair), made of the originals and the geometry of the
    // drawing's shot, with the condition that the settings folder holds now and `position_at_shot`, the position that C was drawn with when that
    // shot was asked for: the window's one composing call (ComposeWindowPair) with its declaration that its live view takes a corrected position
    // and its merge policy (a condition v3 does not read it, so none is given here). The position reaches the composite only while the condition
    // in force is the one it belongs to (RecalibrationDecidedPosition).
    std::optional<WindowMade> ComposeAsTheWindowDecided(const WpdAgentCalibrationShot& shot, const std::optional<m2::ConfirmedPosition>& position_at_shot,
        const std::string& label) {
        WindowRecord record;
        record.originals = {shot.originals[0].path, shot.originals[1].path};
        record.sha = {shot.originals[0].sha256, shot.originals[1].sha256};
        record.pair_id = "window-decided-" + std::to_string(++window_serial_);
        record.geometry = shot.setup.geometry;
        record.position = position_at_shot;
        record.condition_sha256 = shot.condition_sha256;
        const auto review_directory = folder_ / record.pair_id / "review";
        fs::create_directories(review_directory);
        const auto selection = m2::SelectFixedComposite(Settings() / m2::kFixedCompositeConditionName, kHash);
        const bool survives_deadline = selection.loaded && std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded) != nullptr;
        m2::StillReviewRequest request;
        request.camera_a_original = record.originals[0];
        request.camera_b_original = record.originals[1];
        request.camera_a_sha256 = record.sha[0];
        request.camera_b_sha256 = record.sha[1];
        request.output_directory = review_directory;
        request.pair_id = record.pair_id;
        request.geometry = *record.geometry;
        request.deadline = WpdAgentStillClock::now() + kRecalibrationSampleWindow;
        const auto composed = ComposePairWithSelection(selection, request, std::nullopt, RecalibrationDecidedPosition(record, selection), survives_deadline, true);
        Expect(composed.review.has_value(), label + ": the window's decided pair made a composite: " + composed.detail);
        if (!composed.review) return std::nullopt;
        WindowMade made;
        made.jpeg_sha256 = composed.review->sha256;
        made.saved = m2::LoadSavedStillReview(composed.review->report);
        Expect(made.saved.jpeg_sha256 == made.jpeg_sha256, label + ": the window's report names the JPEG it made");
        return made;
    }

private:
    static fs::path PrepareFolder() {
        const auto path = NewFolder("calibrated");
        fs::create_directories(path / "A0CameraStitcher" / "phase0");
        records::test_seam::SetKnownFolderBase(path / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
        return path;
    }

    WpdAgentStillCaptureCompletion Run(const records::RunId& id, const WpdAgentStillCaptureSetup& setup, WpdAgentCapturePurpose purpose, bool approved,
        std::optional<m2::SavedFixedCompositeRegistration>* verified, AtShutter at_shutter) {
        {
            std::lock_guard<std::mutex> lock(log_mutex_);
            capture_log_.clear();
        }
        WpdAgentStillCaptureRequest request{id, {"CAM-A", "CAM-B"}, digest_, WpdAgentStillClock::now() + std::chrono::seconds{180}, setup, purpose};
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
            if (at_shutter) body[i].on_shutter = [&control, at_shutter] { at_shutter(control); };
        }
        WpdAgentStillCaptureBoundaries io;
        io.current_registration_digest = [this] { return digest_; };
        // #458: the approval no longer stops a capture. A run without one is the run that only reads the settings: a settings write hold
        // rises when its first preflight opens, so both bodies are read and no exposure session is opened.
        bool write_hold = false;
        io.settings_write_hold = [&write_hold] { return write_hold; };
        io.log = [this](std::string_view line) {
            std::lock_guard<std::mutex> lock(log_mutex_);
            capture_log_.append(line);
            capture_log_ += " | ";
        };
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
    Originals originals_;
    int run_serial_{1};
    int window_serial_{0};
    std::mutex log_mutex_;
    std::string capture_log_;
};

// ---------------------------------------------------------------------------------------------------------------------
// One shot from the picture that is on the screen, as the Agent takes it: the freeze, the Live View closed, the setup of the frozen view, the capture,
// and the answer given back to the frozen runtime (the verified review of a pair capture; the end of the capture for a calibration shot).
// ---------------------------------------------------------------------------------------------------------------------
struct LiveShot {
    bool ok{false};
    PositionSnapshot given;                    // P just before the freeze
    m2::RegisteredMapping drawn;               // the mapping that the picture on the screen was baked with
    WpdAgentStillCaptureSetup setup;
    CaptureTaken taken;
    unsigned view_width{}, view_height{};
    std::optional<LivePlacementGrant> grant;
};

LiveShot ShootFromLive(Agent& agent, CaptureHouse& house, WpdAgentCapturePurpose purpose, const std::string& label, const AtShutter& at_shutter = {}) {
    LiveShot shot;
    Expect(SettledNow(agent).has_value(), label + ": the picture on the screen is of P");
    const auto runtime = agent.session.PositionRuntime();
    const auto picture = agent.session.LastPicture();
    Expect(runtime != nullptr && picture.has_value() && picture->plan != nullptr && picture->plan->live != nullptr, label + ": there is a picture of P with its plan");
    if (!runtime || !picture || !picture->plan || !picture->plan->live) return shot;
    shot.given = SnapshotOf(*runtime);
    shot.drawn = picture->plan->live->baked;
    Expect(picture->placement_serial == shot.given.serial && SameMappingBits(shot.drawn, shot.given.mapping),
        label + ": the picture on the screen is baked with P and carries its serial");

    // The freeze, with the serial of the picture that is on the screen (the press of the host carries it).
    std::optional<Session::StillView> view;
    const auto seen = static_cast<std::uint32_t>(shot.given.serial);
    Expect(PumpUntil(agent, [&] { view = agent.session.FreezeStillView(seen); return view.has_value(); }, 20000), label + ": the picture on the screen can be frozen");
    if (!view) return shot;
    const auto release = [&] {
        agent.session.EndStillClose();
        if (view->runtime) view->runtime->EndCapture();
    };
    Expect(view->runtime == runtime && view->grant.has_value() && view->drawn != nullptr && view->drawn->live != nullptr,
        label + ": the view has the runtime, a grant and the drawn plan");
    if (!view->grant || !view->drawn || !view->drawn->live) {
        release();
        return shot;
    }
    shot.grant = view->grant;
    shot.view_width = view->drawn->view_width;
    shot.view_height = view->drawn->view_height;

    // The Live View is closed, as the host does before the shutter.
    Expect(agent.session.BeginStillClose(), label + ": the Live View is asked to stop for the capture");
    auto progress = Session::StillCloseProgress::waiting;
    (void)PumpUntil(agent, [&] { progress = agent.session.PollStillClose(); return progress != Session::StillCloseProgress::waiting; }, 30000);
    Expect(progress == Session::StillCloseProgress::closed, label + ": the Live View is closed");
    if (progress != Session::StillCloseProgress::closed) {
        release();
        return shot;
    }

    shot.setup = product::CaptureSetupFromFrozenView(view->condition, view->drawn.get(), view->grant);
    Expect(shot.setup.position.has_value() && SameMappingBits(shot.setup.position->mapping, shot.given.mapping) && shot.setup.position->serial == shot.given.serial &&
            shot.setup.position->manual_entered == shot.given.entered,
        label + ": the setup of the capture carries P");
    if (!shot.setup.position) {
        release();
        return shot;
    }
    shot.taken = house.Capture(shot.setup, purpose, at_shutter);

    // The answer goes back to the frozen runtime, as the Agent's job does it: the verified review of a pair capture, the end of the capture otherwise.
    agent.session.EndStillClose();
    if (purpose == WpdAgentCapturePurpose::pair && shot.taken.verified) {
        try {
            product::ApplyVerifiedReview(*view->runtime, *shot.taken.verified);
        } catch (const std::exception& error) {
            Expect(false, label + ": the verified review is applied: " + error.what());
            view->runtime->EndCapture();
        }
    } else {
        view->runtime->EndCapture();
    }
    shot.ok = true;
    return shot;
}

struct PairFacts {
    std::string jpeg_sha256;
    m2::RegisteredMapping jpeg_mapping;
    bool ok{false};
};

// A pair capture from the picture on the screen: the JPEG is made with the mapping that the picture was baked with, and it is the JPEG of the window's
// assembly of the same originals and position. `control`: a capture that is given no position makes another JPEG (the comparison sees the position).
PairFacts CheckPairShot(CaptureHouse& house, const LiveShot& shot, const std::string& label, bool control) {
    PairFacts facts;
    Expect(shot.ok, label + ": the shot was taken");
    if (!shot.ok) return facts;
    const auto& result = shot.taken.completion.result;
    const bool composed = result.kind == WpdAgentV3ResultKind::Composite && shot.taken.verified.has_value() && shot.taken.completion.may_restart &&
        shot.taken.saved.has_value();
    Expect(composed, label + ": the capture ended in a verified composite" +
        (composed ? std::string{} : " (result kind " + std::to_string(static_cast<int>(result.kind)) + ", camera side " + std::to_string(static_cast<int>(result.camera_side)) +
            ", past deadline " + (result.record.past_deadline ? "1" : "0") + ", capture log: " + shot.taken.log + ")"));
    if (!shot.taken.saved || !shot.taken.saved->fixed_composite_registration) return facts;
    const auto& saved = *shot.taken.saved;
    const auto& registration = saved.fixed_composite_registration->registration;
    Expect(registration.confirmed_position.has_value() && SameMappingValue(registration.confirmed_position->mapping, shot.drawn),
        label + ": the position in the report is the mapping that the live C was drawn with");
    Expect(SameMappingValue(registration.level.mapping, shot.drawn), label + ": the JPEG's mapping is the mapping that the live C was drawn with");
    Expect(!registration.composite_fallback.has_value() && !registration.refused_position.has_value(), label + ": the report has no last resort and no refused position");
    facts.jpeg_sha256 = saved.jpeg_sha256;
    facts.jpeg_mapping = registration.level.mapping;
    const auto window = house.ComposeAsTheWindow(shot.setup, shot.view_width, shot.view_height, saved, ConfirmedPositionOfGrant(*shot.grant), label);
    if (window) Expect(window->jpeg_sha256 == saved.jpeg_sha256, label + ": the capture's JPEG is the JPEG of the window's assembly of the same originals and position");
    if (control) {
        const auto without = house.ComposeAsTheWindow(shot.setup, shot.view_width, shot.view_height, saved, std::nullopt, label + " (no position)");
        Expect(without.has_value() && without->jpeg_sha256 != saved.jpeg_sha256, label + ": a capture that is given no position makes another JPEG");
    }
    facts.ok = true;
    return facts;
}

// ---------------------------------------------------------------------------------------------------------------------
// Hand steps.
// ---------------------------------------------------------------------------------------------------------------------
using HandMove = std::pair<WpdAgentV2Direction, WpdAgentV2StepSize>;
constexpr auto kCoarse = WpdAgentV2StepSize::Coarse;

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
// 12 px to the right and 0.2 degrees clockwise: the coarse steps of the buttons.
const std::vector<HandMove> kTwelvePixelsAndTwoTenthsOfADegree{{WpdAgentV2Direction::Right, kCoarse}, {WpdAgentV2Direction::RotateCw, kCoarse}};

// ---------------------------------------------------------------------------------------------------------------------
// The desk of the calibration on the Agent's sinks, driven as the host drives it.
// ---------------------------------------------------------------------------------------------------------------------
// A tick has no verified report: a calibration composite is never given to the live view (R0 5.2, ShouldApplyVerifiedReview), so there is
// nothing of it to keep.
struct Ticks {
    int resume_live = 0;
    std::optional<std::pair<WpdAgentV3Result, WpdAgentCapturePurpose>> composed;
    bool condition_written = false;
};
struct DeskSinks {
    std::function<std::unique_ptr<RecalibrationRecordSink>(const records::RecordRun&, std::function<void(std::string_view)>)> job;
    std::function<std::unique_ptr<RecalibrationConfirmSink>(const records::RecordRun&, const std::string&)> confirm;
};

std::unique_ptr<RecalibrationConfirmSink> AgentConfirmSink(const records::RecordRun& run, const std::string& profile) {
    const auto records_root = records::TrustedRecordRoot::ForKnownFolder();
    const auto candidate = records::ProfileSha256::Check(profile);
    Must(candidate.has_value(), "the candidate's profile has a SHA-256");
    return std::make_unique<WpdAgentRecalibrationConfirmSink>(records::TrustedSettingsRoot::ForSameKnownFolder(records_root), run, *candidate, kHash);
}

constexpr const char* kMeasuredAt = "2000-01-01T00:00:00Z";

class DeskHost {
public:
    DeskHost(CaptureHouse& house, const std::string& condition_sha256, RecalibrationComputation computation, DeskSinks sinks = {}) : house_(house) {
        facts.flow.live_running = true;
        facts.flow.composite_ready = true;
        facts.flow.condition_available = true;
        facts.flow.condition_sha256 = condition_sha256;
        facts.flow.registration_sha256 = house.Digest();
        facts.sessions_closed = true;
        facts.sequence_in_force = 1;

        WpdAgentRecalibrationBoundaries b;
        b.job_sink = [this, sinks](const records::RecordRun& run) -> std::unique_ptr<RecalibrationRecordSink> {
            const auto log = [this](std::string_view line) { AddLog(line); };
            if (sinks.job) return sinks.job(run, log);
            return std::make_unique<WpdAgentRecalibrationRecordSink>(run, log);
        };
        b.confirm_sink = [sinks](const records::RecordRun& run, const std::string& profile) -> std::unique_ptr<RecalibrationConfirmSink> {
            if (sinks.confirm) return sinks.confirm(run, profile);
            return AgentConfirmSink(run, profile);
        };
        b.read_mark = [this] { return ReadRecalibrationMarkFromFolders(house_.Settings(), house_.Folder() / "earlier-records", kHash); };
        b.read_condition = [this] { return ActiveRevision(house_.Settings()); };
        b.compose_pair = a0::phase0::experimental::RecalibrationTestCompose();
        b.settings_read_folder = house.Settings();
        b.hash = kHash;
        b.computation = std::move(computation);
        b.lifetime_permits = [] { return true; };
        b.utc_now = [] { return std::string(kMeasuredAt); };
        b.seed = [n = std::uint64_t{41}]() mutable { return n += 2; };
        b.thread_count = 2;
        b.log = [this](std::string_view line) { AddLog(line); };
        desk = std::make_unique<WpdAgentRecalibrationDesk>(std::move(b));
        // What the boundary over the desk does when the session first gives a condition (WpdAgentRecalibrationOver::Facts): the mark is read for it.
        desk->RefreshMark(facts.flow.condition_sha256);
    }
    ~DeskHost() { desk.reset(); }
    DeskHost(const DeskHost&) = delete;
    DeskHost& operator=(const DeskHost&) = delete;

    [[nodiscard]] std::uint32_t Serial() const { return desk->StateOf(facts).flow_serial; }
    [[nodiscard]] std::uint32_t OutcomeId() const {
        const auto state = desk->StateOf(facts);
        return state.outcome ? state.outcome->outcome_id : 0;
    }
    bool Press(const RecalibrationFlowEvent& event) {
        const auto step = desk->Judge(event, facts);
        if (!step.accepted) return false;
        if (desk->Adopt(step, facts)) ++ticks.resume_live;
        return true;
    }
    bool PressOpen() { return Press(RecalibrationFlowEvent::Open()); }
    bool PressShoot(RecalibrationShot shot) { return Press(RecalibrationFlowEvent::Shoot(shot, Serial())); }
    bool PressDecide(RecalibrationDecision decision) { return Press(RecalibrationFlowEvent::Decide(decision, Serial(), OutcomeId())); }
    void EndShot(const WpdAgentCalibrationShot& shot) {
        if (desk->ShotEnded(shot, facts)) ++ticks.resume_live;
    }
    // Runs the desk's ticks until `done`; false when the time ran out.
    template <class Done>
    bool Pump(Done done, std::chrono::seconds limit) {
        const auto end = std::chrono::steady_clock::now() + limit;
        while (!done()) {
            if (std::chrono::steady_clock::now() > end) return false;
            auto tick = desk->Advance(facts);
            if (tick.resume_live) ++ticks.resume_live;
            if (tick.composed) ticks.composed = std::move(tick.composed);
            if (tick.condition_written) ticks.condition_written = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return true;
    }
    bool PumpTo(RecalibrationPhase phase) {
        return Pump([&] { return desk->Phase() == phase; }, std::chrono::seconds(900));
    }

    // The lines of this host's log that begin with "recalibration_" (the desk's own lines and those of the job, such as recalibration_sample_failure
    // and recalibration_crops_failure), joined with " | " the way the capture log is, for the message of a check. Empty when `wanted` is false, so that a
    // check that passed builds no text. The log is written from the worker threads of the desk, so it is read under the mutex that guards it. A host is
    // made for one scene, so these are the lines of that scene; past kMostLines they are counted and not shown.
    [[nodiscard]] std::string RecalibrationLog(bool wanted = true) {
        if (!wanted) return {};
        constexpr std::size_t kMostLines = 100;
        std::lock_guard<std::mutex> lock(log_mutex_);
        std::string text;
        std::size_t shown = 0;
        std::size_t omitted = 0;
        for (const auto& line : log_) {
            if (!line.starts_with("recalibration_")) continue;
            if (shown == kMostLines) {
                ++omitted;
                continue;
            }
            text += line;
            text += " | ";
            ++shown;
        }
        if (omitted != 0) text += "(" + std::to_string(omitted) + " more lines)";
        if (text.empty()) text = "no recalibration_ line";
        return text;
    }

    WpdAgentRecalibrationFacts facts;
    std::unique_ptr<WpdAgentRecalibrationDesk> desk;
    Ticks ticks;

private:
    void AddLog(std::string_view line) {
        std::lock_guard<std::mutex> lock(log_mutex_);
        log_.emplace_back(line);
    }
    CaptureHouse& house_;
    std::mutex log_mutex_;
    std::vector<std::string> log_;
};

bool OffersAction(const WpdAgentV3Calibration& state, WpdAgentV3RecalibrationAction action) {
    return std::ranges::any_of(state.choices, [&](const WpdAgentV3CalibrationChoice& choice) { return choice.action == action; });
}
bool HasRow(const std::vector<WpdAgentV3Row>& rows, RecalibrationRowKind kind, const std::string& text) {
    return std::ranges::any_of(rows, [&](const WpdAgentV3Row& row) { return row.kind == RecalibrationRowKindCode(kind) && row.text == text; });
}
// A failed shot is said by `warning` rows at the head of the calibration's rows: first the calibration's sentence that the shot could not be
// taken (the V3 document, calibration: after a failed shot), never by a notice.
void ExpectShotFailedRows(const std::vector<WpdAgentV3Row>& rows, const std::string& name) {
    Expect(!rows.empty() && rows.front().kind == RecalibrationRowKindCode(RecalibrationRowKind::warning) && rows.front().text == RecalibrationShotFailedText(),
        name + ": the first row is the warning that the shot could not be taken");
    Expect(!HasRow(rows, RecalibrationRowKind::notice, RecalibrationShotFailedText()), name + ": the failed shot is not said as a notice");
}
// The rows of a composite that the desk made after a decision, or of a drawing pair that only a deadline stopped (R0 5.2): it says once that
// it is unconfirmed, it has one `calibration` row in the sentence given, a `calibrationMark` row exactly when the mark at the composing was
// unchecked, lineNotMet or unknown, and the four kinds that the limit of the rows never drops come first, in the order result, unconfirmed,
// calibrationMark, calibration.
void ExpectDeskCompositeRows(const WpdAgentV3Result& result, const std::string& calibration_sentence, bool mark_expected, const std::string& name) {
    std::size_t unconfirmed = 0;
    std::size_t calibration = 0;
    std::size_t mark = 0;
    bool calibration_words = true;
    bool in_order = true;
    int last_rank = -1;
    for (const auto& row : result.rows) {
        if (row.kind == "unconfirmed") ++unconfirmed;
        if (row.kind == "calibrationMark") ++mark;
        if (row.kind == "calibration") {
            ++calibration;
            calibration_words = calibration_words && row.text == calibration_sentence;
        }
        const int rank = wpd_agent_recalibration_desk_detail::ResultRowRank(row.kind);
        in_order = in_order && rank >= last_rank;
        last_rank = rank;
    }
    Expect(!result.rows.empty() && result.rows.front().kind == "result", name + ": the result's own sentence is the first row");
    Expect(unconfirmed == 1, name + ": the composite says once that it is unconfirmed");
    Expect(calibration == 1 && calibration_words, name + ": one calibration row, in the sentence of the calibration's end");
    Expect(mark == (mark_expected ? 1U : 0U), name + (mark_expected ? ": the row of an unchecked calibration is there, once" : ": no row of an unchecked calibration"));
    Expect(in_order, name + ": the kept rows come first, in the order result, unconfirmed, calibrationMark, calibration");
}
std::string SampleJpegSha256(const records::RecordRun& run) {
    const auto report = run.Path() / "review" / "uncalibrated-review.json";
    if (!Exists(report)) return {};
    return m2::LoadSavedStillReview(report).jpeg_sha256;
}
std::optional<m2::SavedStillReview> SampleReview(const records::RecordRun& run) {
    const auto report = run.Path() / "review" / "uncalibrated-review.json";
    if (!Exists(report)) return std::nullopt;
    return m2::LoadSavedStillReview(report);
}

// What a composite's report says of the position it was given: the position as recorded, and whether the report names a position at all (a position
// that was used, or one that the writer refused).
std::optional<m2::ConfirmedPosition> RecordedPosition(const m2::SavedStillReview& saved) {
    if (!saved.fixed_composite_registration) return std::nullopt;
    return saved.fixed_composite_registration->registration.confirmed_position;
}
bool NamesAPosition(const m2::SavedStillReview& saved) {
    if (!saved.fixed_composite_registration) return false;
    const auto& registration = saved.fixed_composite_registration->registration;
    return registration.confirmed_position.has_value() || registration.refused_position.has_value();
}
bool SameRecordedPosition(const std::optional<m2::ConfirmedPosition>& a, const std::optional<m2::ConfirmedPosition>& b) {
    if (a.has_value() != b.has_value()) return false;
    if (!a) return true;
    return SameMappingValue(a->mapping, b->mapping) && a->source == b->source && a->serial == b->serial && a->condition_sha256 == b->condition_sha256 &&
        a->base_source == b->base_source && a->manual_entered == b->manual_entered;
}

// A position that is the condition's own: from the condition (fixed-condition), with no hand amounts, the base pose, no paper surface.
bool IsOwnPositionOf(const std::optional<m2::ConfirmedPosition>& position, const m2::LoadedFixedCompositeConditionV3& loaded) {
    return position.has_value() && position->source == m2::ConfirmedPositionSource::fixed_condition && position->condition_sha256 == loaded.file_sha256 &&
        !position->manual_entered.has_value() && !position->base_source.has_value() && m2::IsConditionPosition(*position, loaded.condition.base_pose);
}

// The composite that the desk made after a decision, against the window's decided pair of the same originals (CaptureHouse::ComposeAsTheWindowDecided):
// the same JPEG, and the same position in the report. `position_expected`: a position reached both composites (the position of the shot for a
// calibration that was not used; the new condition's own position when a calibration was used and replaced the condition the position belongs to);
// otherwise neither report names a position. `own_position`: the position that both were given is the condition in force's own.
void CheckDecidedAgainstTheWindow(CaptureHouse& house, const WpdAgentCalibrationShot& shot, const std::optional<m2::ConfirmedPosition>& position_at_shot,
    bool position_expected, const std::string& label, bool own_position = false) {
    std::optional<m2::SavedStillReview> agent;
    if (shot.run) agent = SampleReview(*shot.run);
    const auto window = house.ComposeAsTheWindowDecided(shot, position_at_shot, label + ", the window's decided pair");
    Expect(agent.has_value() && window.has_value(), label + ": both the desk and the window made a composite of the drawing's pair, with a report");
    if (!agent || !window) return;
    Expect(!agent->jpeg_sha256.empty() && agent->jpeg_sha256 == window->jpeg_sha256,
        label + ": the JPEG of the composite after the decision is the JPEG of the window's decided pair of the same originals");
    Expect(SameRecordedPosition(RecordedPosition(*agent), RecordedPosition(window->saved)), label + ": both reports record the same position (or none)");
    Expect(NamesAPosition(*agent) == position_expected && NamesAPosition(window->saved) == position_expected,
        label + (position_expected ? ": a position reached both composites" : ": no position reached either composite"));
    if (own_position) {
        const auto in_force = ReadAgentCondition(house.Settings(), kHash);
        Expect(in_force.Read() && in_force.source.loaded_v3.has_value() && IsOwnPositionOf(RecordedPosition(*agent), *in_force.source.loaded_v3) &&
                IsOwnPositionOf(RecordedPosition(window->saved), *in_force.source.loaded_v3),
            label + ": the position that both composites were given is the condition in force's own (the hand position of the shots was dropped with its condition)");
    }
}

// Not asserted: an observation. The sample of the result screen is made with no position; the composite after a calibration that was used, and an
// ordinary capture right after the condition changed, are given the position that the live view drew at the new condition, which is the condition's
// own position. This prints, for the same originals on the same revision, whether the two forms give the same JPEG, how far apart they are at the
// seam (the report of the pair that was given a position records the difference as confirmedPositionCheck.seamDifferencePx, in output pixels; the
// millimetres are at the raster's density) and, when the JPEGs differ, the levels and the largest differences of the mappings.
void ObserveTheTwoForms(const std::string& label, const std::optional<m2::SavedStillReview>& not_given, const std::optional<m2::SavedStillReview>& given) {
    const std::string head = "  NOTE the position given or not given to one pair, " + label + ": ";
    if (!not_given || !given || !not_given->fixed_composite_registration || !given->fixed_composite_registration) {
        std::cerr << head << "not compared (a report is missing)" << std::endl;
        return;
    }
    const auto& without = not_given->fixed_composite_registration->registration.level;
    const auto& with = given->fixed_composite_registration->registration.level;
    // The difference of the seam that the report of the pair with a position records (confirmedPositionCheck.seamDifferencePx), in output pixels
    // and in millimetres at the raster's density: how far the two forms are apart at the seam.
    std::string seam_difference = "no seam difference recorded";
    {
        const auto& registered = *given->fixed_composite_registration;
        if (registered.registration.confirmed_check && registered.registration.confirmed_check->seam_difference_px && registered.raster.dpi > 0) {
            const double px = *registered.registration.confirmed_check->seam_difference_px;
            seam_difference = "seam difference " + std::to_string(px) + " px = " + std::to_string(px * 25.4 / static_cast<double>(registered.raster.dpi)) + " mm";
        }
    }
    if (not_given->jpeg_sha256 == given->jpeg_sha256) {
        std::cerr << head << "the same JPEG (level " << m2::GeometryLevelCode(without.level) << " without a position, " << m2::GeometryLevelCode(with.level)
                  << " with the condition's own; " << seam_difference << ")" << std::endl;
        return;
    }
    const auto& p = without.mapping.pose;
    const auto& q = with.mapping.pose;
    const double pose_largest = std::max({std::abs(p.rx_deg - q.rx_deg), std::abs(p.ry_deg - q.ry_deg), std::abs(p.rz_deg - q.rz_deg), std::abs(p.tx_mm - q.tx_mm),
        std::abs(p.ty_mm - q.ty_mm), std::abs(p.tz_percent - q.tz_percent)});
    const auto& s = without.mapping.surface;
    const auto& t = with.mapping.surface;
    const double surface_largest = std::max({std::abs(s.h0_mm - t.h0_mm), std::abs(s.slope_x - t.slope_x), std::abs(s.slope_y - t.slope_y)});
    std::cerr << head << "different JPEG (level " << m2::GeometryLevelCode(without.level) << " without a position, " << m2::GeometryLevelCode(with.level)
              << " with the condition's own; largest pose difference " << pose_largest << ", largest surface difference " << surface_largest << "; "
              << seam_difference << ")" << std::endl;
}

// ---------------------------------------------------------------------------------------------------------------------
// A junction (a mount point) in the place of a folder: it needs no privilege, unlike a symbolic link. `link` is made as an empty folder and turned into
// a junction to `target`, which has to be there. RemoveJunction removes the junction only (never what it points to).
// ---------------------------------------------------------------------------------------------------------------------
bool MakeJunction(const fs::path& link, const fs::path& target) {
    std::error_code ec;
    fs::create_directory(link, ec);
    if (ec) return false;
    const HANDLE handle = CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        RemoveDirectoryW(link.c_str());
        return false;
    }
    const std::wstring print = target.wstring();
    const std::wstring substitute = L"\\??\\" + print;
    const WORD substitute_bytes = static_cast<WORD>(substitute.size() * sizeof(wchar_t));
    const WORD print_bytes = static_cast<WORD>(print.size() * sizeof(wchar_t));
    // The mount point's reparse data: the tag, the length of what follows the first eight bytes, two names with a terminating zero each.
    const WORD data_length = static_cast<WORD>(8 + substitute_bytes + sizeof(wchar_t) + print_bytes + sizeof(wchar_t));
    std::vector<unsigned char> buffer(static_cast<std::size_t>(8) + data_length, 0);
    const auto put16 = [&](std::size_t at, WORD value) { std::memcpy(buffer.data() + at, &value, sizeof value); };
    const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
    std::memcpy(buffer.data(), &tag, sizeof tag);
    put16(4, data_length);
    put16(8, 0);
    put16(10, substitute_bytes);
    put16(12, static_cast<WORD>(substitute_bytes + sizeof(wchar_t)));
    put16(14, print_bytes);
    std::memcpy(buffer.data() + 16, substitute.data(), substitute_bytes);
    std::memcpy(buffer.data() + 16 + substitute_bytes + sizeof(wchar_t), print.data(), print_bytes);
    DWORD returned = 0;
    const BOOL set = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, 0, &returned, nullptr);
    CloseHandle(handle);
    if (!set) {
        RemoveDirectoryW(link.c_str());
        return false;
    }
    return true;
}
void RemoveJunction(const fs::path& link) { RemoveDirectoryW(link.c_str()); }

// ---------------------------------------------------------------------------------------------------------------------
// The calibration after which the live picture and the JPEG are looked at. `rendered`: the pair of the calibration is a paper that both cameras see,
// on which the stand-in's result can be checked; otherwise a flat pair, on which it cannot be (the choice is then "use unchecked").
// ---------------------------------------------------------------------------------------------------------------------
struct Cases {
    Originals block, flat, rendered;
};

// Counts the scenes in which "use" (a checked calibration) was the decision, against the ones that could only take "use unchecked".
int scenes_that_used_a_checked_calibration = 0;

void TestAfterTheCalibration(const Cases& cases, bool rendered) {
    const std::string name = rendered ? "calibrated on a rendered pair" : "calibrated on a flat pair";
    CaptureHouse house(cases.block);
    MakeSettingsFolder(house.Settings());
    const auto before = ReadAgentCondition(house.Settings(), kHash);
    Expect(before.Read(), name + ": revision 1 is read");
    if (!before.Read()) return;
    Agent agent(Boundaries(house.Settings()));
    Expect(StartAndDraw(agent).has_value(), name + ": a picture of the condition's position");

    // 1. The position moved by hand, and a pair capture from it: the JPEG follows the picture.
    MoveBy(agent, kTwelvePixelsAndTwoTenthsOfADegree, name + ", hand steps before the calibration");
    const auto one_shot = ShootFromLive(agent, house, WpdAgentCapturePurpose::pair, name + ", before the calibration");
    Expect(one_shot.ok && one_shot.given.source == LivePlacementSource::manual && one_shot.given.entered.has_value(), name + ", before the calibration: P is a hand position");
    const auto one = CheckPairShot(house, one_shot, name + ", before the calibration", true);
    Expect(StartAndDraw(agent).has_value(), name + ": Live starts again after the capture");

    // 2. The calibration, with the hand position still in P: the two shots are taken from the picture on the screen.
    house.SetOriginals(rendered ? cases.rendered : cases.flat);
    DeskHost host(house, before.sha256, StandInComputation());
    Expect(host.PressOpen() && host.PressShoot(RecalibrationShot::mat), name + ": the first shot is asked for");
    const auto mat = ShootFromLive(agent, house, WpdAgentCapturePurpose::calibration_mat, name + ", the first shot");
    Expect(mat.ok && mat.taken.completion.calibration.has_value() && mat.taken.completion.calibration->end == WpdAgentCalibrationShotEnd::complete,
        name + ", the first shot: both originals are kept");
    Expect(mat.ok && mat.given.source == LivePlacementSource::manual, name + ", the first shot: it was taken at the hand position");
    if (!mat.taken.completion.calibration) return;
    host.EndShot(*mat.taken.completion.calibration);
    Expect(host.ticks.resume_live == 1 && host.desk->Phase() == RecalibrationPhase::awaiting_drawing, name + ": Live is asked for once after the first shot");
    Expect(StartAndDraw(agent).has_value(), name + ": Live starts again after the first shot");
    Expect(host.PressShoot(RecalibrationShot::drawing), name + ": the second shot is asked for");
    const auto drawing = ShootFromLive(agent, house, WpdAgentCapturePurpose::calibration_drawing, name + ", the second shot");
    Expect(drawing.ok && drawing.taken.completion.calibration.has_value() && drawing.taken.completion.calibration->end == WpdAgentCalibrationShotEnd::complete,
        name + ", the second shot: both originals are kept");
    if (!drawing.taken.completion.calibration) return;
    const auto drawing_run = drawing.taken.completion.calibration->run;
    Expect(drawing.given.source == LivePlacementSource::manual && drawing.grant.has_value(), name + ", the second shot: it was taken at the hand position");
    host.EndShot(*drawing.taken.completion.calibration);
    Expect(host.PumpTo(RecalibrationPhase::result), name + ": the job ends in a result");
    const auto state = host.desk->StateOf(host.facts);
    const bool use_offered = OffersAction(state, WpdAgentV3RecalibrationAction::Use);
    const bool unchecked_offered = OffersAction(state, WpdAgentV3RecalibrationAction::UseUnchecked);
    Expect(use_offered || unchecked_offered, name + ": the result offers a calibration to use");
    if (!rendered) Expect(unchecked_offered && !use_offered, name + ": a flat pair gives a result that is not checked, so only 'use unchecked' is offered");
    if (rendered && !use_offered)
        std::cerr << "  " << name << ": NOTE the stand-in gave a result that is not checked on the rendered pair; 'use' is not exercised in this scene" << std::endl;
    if (!use_offered && !unchecked_offered) return;
    const auto decision = use_offered ? RecalibrationDecision::use : RecalibrationDecision::use_unchecked;
    if (use_offered) ++scenes_that_used_a_checked_calibration;
    const auto settings_before_decision = FolderBytes(house.Settings());
    Expect(host.PressDecide(decision), name + ": the decision is taken");
    Expect(host.PumpTo(RecalibrationPhase::idle), name + ": the flow ends after the writing and the composite");
    Expect(host.ticks.condition_written && host.ticks.resume_live == 2, name + ": a revision was written, and Live is asked for once more after the composite");
    Expect(FolderBytes(house.Settings()) != settings_before_decision, name + ": the settings folder changed with the decision");

    // 3. The revision that was written, and what the desk says of it.
    const auto after = ReadAgentCondition(house.Settings(), kHash);
    Expect(after.Read() && after.sha256 != before.sha256 && after.source.loaded_v3->condition.revision.sequence == 2 &&
            after.source.loaded_v3->condition.revision.change.kind == m2::FixedCompositeRevisionKind::recalibrated,
        name + ": revision 2, of the kind recalibrated, is in force");
    if (!after.Read()) return;
    const auto after_pose = after.source.loaded_v3->condition.base_pose;
    // A recalibrated revision carries the moved camera in its profile (its own position is the profile's: the base pose stays where it was).
    Expect(after.source.loaded_v3->condition.source.profile_file_sha256 != before.source.loaded_v3->condition.source.profile_file_sha256 &&
            after.source.loaded_v3->profile.parameters.camera_b.document_to_image != before.source.loaded_v3->profile.parameters.camera_b.document_to_image,
        name + ": the new revision has another profile, with camera B where the calibration found it");
    const auto expected_mark = use_offered ? RecalibrationMarkState::checked : RecalibrationMarkState::unchecked;
    Expect(host.desk->MarkInForce() == expected_mark, name + ": the desk reads the mark of the new revision");
    Expect(ReadRecalibrationMarkFromFolders(house.Settings(), house.Folder() / "earlier-records", kHash) == expected_mark, name + ": the shared reader gives the same mark");
    // The composite after the decision (R0 5.2): its calibration row is the first line of the notice that the written revision left on the idle
    // screen, and the row of an unchecked calibration is there exactly when the new mark is on that side.
    Expect(host.ticks.composed.has_value() && host.ticks.composed->second == WpdAgentCapturePurpose::calibration_decided,
        name + ": the pair of the drawing is composed after the decision, for the purpose calibration_decided");
    if (host.ticks.composed) {
        const auto idle = host.desk->StateOf(host.facts);
        Expect(!idle.rows.empty() && idle.rows.front().kind == RecalibrationRowKindCode(RecalibrationRowKind::notice), name + ": the idle screen says that a revision was written");
        ExpectDeskCompositeRows(host.ticks.composed->first, idle.rows.empty() ? std::string{} : idle.rows.front().text, RecalibrationMarkIsUnchecked(expected_mark),
            name + ", the decided composite");
    }

    // 4. Live starts again, as the host does: the hand position is dropped and the picture is drawn at the new revision's own position.
    Expect(StartAndDraw(agent).has_value(), name + ": a picture is drawn at the new revision");
    Expect(SettledNow(agent).has_value(), name + ": the picture on the screen is of P (after the calibration)");
    const auto runtime = agent.session.PositionRuntime();
    Expect(runtime != nullptr, name + ": the new session has a position runtime");
    if (!runtime) return;
    const auto now = SnapshotOf(*runtime);
    const auto view = runtime->Status().placement;
    Expect(now.source == LivePlacementSource::fixed_condition && !now.entered.has_value(), name + ": P is the new revision's own position, with no hand amounts");
    Expect(SamePoseBits(now.mapping.pose, after_pose) && now.mapping.surface.IsZero() && !now.mapping.parallax.has_value(),
        name + ": P is the new revision's base pose, to the bit");
    Expect(view.hand_discarded_by_condition && view.condition_sha256 == after.sha256, name + ": the session says that the hand position was dropped for the new condition");
    Expect(!SamePoseBits(now.mapping.pose, one_shot.given.mapping.pose), name + ": P is not the hand position of before the calibration");
    Expect(State(agent).placement.source == WpdAgentV2PlacementSource::FixedCondition && static_cast<std::uint64_t>(State(agent).placement.serial) == now.serial,
        name + ": the pipe says the new P");
    const auto picture = agent.session.LastPicture();
    Expect(picture.has_value() && picture->plan != nullptr && picture->plan->live != nullptr && SameMappingBits(picture->plan->live->baked, now.mapping) &&
            picture->placement_serial == now.serial,
        name + ": the picture on the screen is baked with the new P and carries its serial");

    // 5. The next pair captures: the JPEG follows the picture at the new position, and it is not the JPEG of before the calibration.
    house.SetOriginals(cases.block);
    const auto two_shot = ShootFromLive(agent, house, WpdAgentCapturePurpose::pair, name + ", after the calibration");
    Expect(two_shot.ok && SameMappingBits(two_shot.drawn, now.mapping) && two_shot.given.source == LivePlacementSource::fixed_condition,
        name + ", after the calibration: the picture was the one of the new position");
    const auto two = CheckPairShot(house, two_shot, name + ", after the calibration", false);
    Expect(StartAndDraw(agent).has_value(), name + ": Live starts again after the capture (after the calibration)");
    Expect(one.ok && two.ok && !SameMappingValue(two.jpeg_mapping, one.jpeg_mapping) && two.jpeg_sha256 != one.jpeg_sha256,
        name + ": the JPEG after the calibration is not the JPEG of the hand position before it");
    // The calibration is in the JPEG: the old revision makes another JPEG of the same originals (the old condition and no position, as the window assembles).
    if (two_shot.ok && two_shot.taken.saved) {
        auto old_setup = two_shot.setup;
        old_setup.selection.loaded = *before.source.loaded_v3;
        const auto old_made = house.ComposeAsTheWindow(old_setup, two_shot.view_width, two_shot.view_height, *two_shot.taken.saved, std::nullopt,
            name + ", the old revision's composite of the same originals");
        Expect(old_made.has_value() && old_made->jpeg_sha256 != two.jpeg_sha256, name + ": the old revision makes another JPEG of the same originals than the new one");
    }

    // The composite that the desk made after the decision is the JPEG of an ordinary pair capture of the same originals at that position.
    house.SetOriginals(rendered ? cases.rendered : cases.flat);
    const auto drawing_pair_shot = ShootFromLive(agent, house, WpdAgentCapturePurpose::pair, name + ", the originals of the drawing's shot as a pair capture");
    const auto drawing_pair = CheckPairShot(house, drawing_pair_shot, name + ", the originals of the drawing's shot as a pair capture", false);
    Expect(StartAndDraw(agent).has_value(), name + ": Live starts again after the capture (the drawing's originals)");
    Expect(drawing_run.has_value(), name + ": the drawing's run is known");
    if (drawing_run) {
        const auto decided = SampleJpegSha256(*drawing_run);
        // Printed before the checks that follow: how far the sample of the result screen (made with no position) and the composite after the decision
        // (given the new revision's own position) are apart at the seam, in output pixels and millimetres.
        ObserveTheTwoForms(name, SampleReview(*drawing_run), drawing_pair_shot.taken.saved);
        Expect(!decided.empty() && decided == drawing_pair.jpeg_sha256,
            name + ": the composite after the decision is the JPEG of an ordinary pair capture of the same originals at the new revision's position");
        // The composite after the decision is given the new revision's own position, as the ordinary capture is: the same level, the position recorded
        // is the condition's own, and the report names the new revision.
        const auto decided_review = SampleReview(*drawing_run);
        const auto& ordinary_review = drawing_pair_shot.taken.saved;
        Expect(decided_review.has_value() && decided_review->fixed_composite_registration.has_value() && ordinary_review.has_value() &&
                ordinary_review->fixed_composite_registration.has_value(),
            name + ": both reports name their registration");
        if (decided_review && decided_review->fixed_composite_registration && ordinary_review && ordinary_review->fixed_composite_registration) {
            const auto& decided_registration = *decided_review->fixed_composite_registration;
            const auto& ordinary_registration = *ordinary_review->fixed_composite_registration;
            Expect(decided_registration.condition_sha256 == after.sha256 && decided_registration.condition_sequence == 2,
                name + ": the composite after the decision names the new revision");
            Expect(decided_registration.registration.level.level == ordinary_registration.registration.level.level &&
                    (decided_registration.registration.level.level == m2::GeometryLevel::g4 ||
                        decided_registration.registration.level.level == m2::GeometryLevel::photo_corrected),
                name + ": the composite after the decision has the level of the ordinary capture, made with a given position (G4, or the photo-corrected level of it)");
            Expect(IsOwnPositionOf(RecordedPosition(*decided_review), *after.source.loaded_v3),
                name + ": the position recorded in the composite after the decision is the new revision's own");
            // ADR-0046 requirement 2: the photo and the first picture of Live at the new revision are drawn with the same mapping.
            const auto recorded = RecordedPosition(*decided_review);
            Expect(recorded.has_value() && SameMappingValue(recorded->mapping, now.mapping),
                name + ": the mapping that the composite after the decision was made with is the mapping of the first picture of Live at the new revision");
        }
    }
    // The window's decided pair of the same originals, after a calibration that was used: the hand position of the shots is dropped with the condition
    // that it belonged to, and both composites are given the new revision's own position, so the JPEG is the desk's.
    if (drawing.taken.completion.calibration && drawing.grant)
        CheckDecidedAgainstTheWindow(house, *drawing.taken.completion.calibration, ConfirmedPositionOfGrant(*drawing.grant), true,
            name + ", after the calibration was used", true);

    // 6. The same hand steps on the new revision: the JPEG follows the picture there too, and it is not the JPEG of the hand position before.
    house.SetOriginals(cases.block);
    MoveBy(agent, kTwelvePixelsAndTwoTenthsOfADegree, name + ", hand steps after the calibration");
    const auto four_shot = ShootFromLive(agent, house, WpdAgentCapturePurpose::pair, name + ", the hand position after the calibration");
    Expect(four_shot.ok && four_shot.given.source == LivePlacementSource::manual && four_shot.given.entered.has_value() &&
            !SameMappingBits(four_shot.given.mapping, now.mapping),
        name + ", the hand position after the calibration: P is a hand position, moved from the new revision's");
    const auto four = CheckPairShot(house, four_shot, name + ", the hand position after the calibration", true);
    Expect(one.ok && two.ok && four.ok && !SameMappingValue(four.jpeg_mapping, two.jpeg_mapping) && four.jpeg_sha256 != two.jpeg_sha256 &&
            four.jpeg_sha256 != one.jpeg_sha256,
        name + ": the hand steps on the new revision make another mapping than the position itself, and another JPEG than the same steps made before the calibration");
    Expect(StartAndDraw(agent).has_value(), name + ": Live starts again after the last capture");
    StopAndWait(agent);

    // 7. The mark through a junction: the folder of the marks stands where it did and is a junction to the folder that holds the mark.
    const auto marks = house.Settings() / std::string(kRecalibrationMarkFolderName);
    const auto moved = house.Settings() / (std::string(kRecalibrationMarkFolderName) + "-moved");
    const auto read_mark = [&] { return ReadRecalibrationMarkFromFolders(house.Settings(), house.Folder() / "earlier-records", kHash); };
    Expect(Exists(marks) && read_mark() == expected_mark, name + ": the mark is read from the plain folder of the marks");
    std::error_code ec;
    fs::rename(marks, moved, ec);
    Expect(!ec, name + ": the folder of the marks is moved aside");
    if (!ec) {
        const bool made = MakeJunction(marks, moved);
        Expect(made, name + ": a junction is made where the folder of the marks was (no privilege is needed for it)");
        if (made) {
            Expect(read_mark() == RecalibrationMarkState::unknown, name + ": a mark behind a junction is not read: the state is unknown");
            RemoveJunction(marks);
        }
        std::error_code back;
        if (!Exists(marks)) fs::rename(moved, marks, back);
        Expect(!back && read_mark() == expected_mark, name + ": with the plain folder back, the mark is read again");
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Sinks that fail on purpose. Both stand in front of the Agent's own sink and hand everything else to it.
// ---------------------------------------------------------------------------------------------------------------------
// The job's record sink, which takes the sample's report away once the seam crops are kept: the sample was made, and cannot be read back.
class BreakingRecordSink final : public RecalibrationRecordSink {
public:
    BreakingRecordSink(const records::RecordRun& run, std::function<void(std::string_view)> log) : inner_(run, std::move(log)) {}
    bool CreateStaging() override { return inner_.CreateStaging(); }
    void WriteRecord(std::string_view name, const std::vector<std::uint8_t>& bytes) override {
        inner_.WriteRecord(name, bytes);
        if (name == kRecalibrationSeamCropsName && !review_folder_.empty()) {
            std::error_code ignored;
            fs::remove(review_folder_ / "uncalibrated-review.json", ignored);
        }
    }
    std::optional<RecalibrationSampleOriginals> SampleOriginals(const fs::path& original_a, const fs::path& original_b) override {
        return inner_.SampleOriginals(original_a, original_b);
    }
    fs::path SampleReviewFolder() override {
        review_folder_ = inner_.SampleReviewFolder();
        return review_folder_;
    }
    void Log(std::string line) override { inner_.Log(std::move(line)); }

private:
    WpdAgentRecalibrationRecordSink inner_;
    fs::path review_folder_;
};

// The confirmation's sink, which throws where it is told to: when the revision in force is read, or when the mark is placed (the first write).
class ThrowingConfirmSink final : public RecalibrationConfirmSink {
public:
    enum class At { read_active, mark };
    ThrowingConfirmSink(std::unique_ptr<RecalibrationConfirmSink> inner, At at) : inner_(std::move(inner)), at_(at) {}
    std::optional<m2::LoadedFixedCompositeConditionV3> ReadActiveRevision() override {
        if (at_ == At::read_active) throw std::runtime_error("the settings cannot be read");
        return inner_->ReadActiveRevision();
    }
    void PublishMark(std::string_view name, const std::vector<std::uint8_t>& bytes) override {
        if (at_ == At::mark) throw std::runtime_error("the mark cannot be placed");
        inner_->PublishMark(name, bytes);
    }
    std::string PublishProfile(const std::string& profile_bytes) override { return inner_->PublishProfile(profile_bytes); }
    void PublishRevision(const m2::FixedCompositeConditionV3& condition) override { inner_->PublishRevision(condition); }
    bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes) override { return inner_->WriteConfirmationRecord(bytes); }

private:
    std::unique_ptr<RecalibrationConfirmSink> inner_;
    At at_;
};

DeskSinks ConfirmThatThrows(ThrowingConfirmSink::At at) {
    DeskSinks sinks;
    sinks.confirm = [at](const records::RecordRun& run, const std::string& profile) -> std::unique_ptr<RecalibrationConfirmSink> {
        return std::make_unique<ThrowingConfirmSink>(AgentConfirmSink(run, profile), at);
    };
    return sinks;
}

// ---------------------------------------------------------------------------------------------------------------------
// A calibration that is not used, with the position moved by hand: the composite that the desk makes of the drawing's pair is made with the condition
// and the position that the shot was taken at, the way an ordinary pair capture is made, so it is the JPEG of an ordinary pair capture of the same
// originals at that position. Three ways to a composite without a new revision: the person quits, the revision cannot be written, and the drawing's
// shot is one that only a deadline stopped (the end of that shot is set here, the originals and the frozen view are the capture's own).
// ---------------------------------------------------------------------------------------------------------------------
void TestDecidedCompositeAtAHandPosition(const Cases& cases) {
    const std::string name = "decided composite at a hand position";
    // The rendered pair: its composite changes with the position (a flat one does not), so that a composite made at another position is seen.
    CaptureHouse house(cases.rendered);
    MakeSettingsFolder(house.Settings());
    const auto condition = ReadAgentCondition(house.Settings(), kHash);
    Expect(condition.Read(), name + ": revision 1 is read");
    if (!condition.Read()) return;
    const auto settings_at_start = FolderBytes(house.Settings());
    Agent agent(Boundaries(house.Settings()));
    Expect(StartAndDraw(agent).has_value(), name + ": a picture of the condition's position");
    MoveBy(agent, kTwelvePixelsAndTwoTenthsOfADegree, name + ", hand steps");

    enum class Way { quit, not_written, deadline };
    struct Round {
        const char* label;
        Way way;
    };
    for (const auto& round : {Round{"the person quits", Way::quit}, Round{"the revision cannot be written", Way::not_written},
             Round{"a deadline stopped the second shot", Way::deadline}}) {
        const std::string label = name + ", " + round.label;
        const DeskSinks sinks = round.way == Way::not_written ? ConfirmThatThrows(ThrowingConfirmSink::At::mark) : DeskSinks{};
        DeskHost host(house, condition.sha256, StandInComputation(), sinks);
        house.SetOriginals(cases.rendered);
        Expect(host.PressOpen() && host.PressShoot(RecalibrationShot::mat), label + ": the first shot is asked for");
        const auto mat = ShootFromLive(agent, house, WpdAgentCapturePurpose::calibration_mat, label + ", the first shot");
        Expect(mat.ok && mat.taken.completion.calibration.has_value(), label + ", the first shot: the end of the shot is given");
        if (!mat.taken.completion.calibration) break;
        host.EndShot(*mat.taken.completion.calibration);
        Expect(StartAndDraw(agent).has_value(), label + ": Live starts again after the first shot");
        Expect(host.PressShoot(RecalibrationShot::drawing), label + ": the second shot is asked for");
        const auto drawing = ShootFromLive(agent, house, WpdAgentCapturePurpose::calibration_drawing, label + ", the second shot");
        Expect(drawing.ok && drawing.taken.completion.calibration.has_value(), label + ", the second shot: the end of the shot is given");
        if (!drawing.taken.completion.calibration) break;
        Expect(SameSnapshot(mat.given, drawing.given) && drawing.given.source == LivePlacementSource::manual,
            label + ": both shots were taken at the same hand position");
        auto shot = *drawing.taken.completion.calibration;
        // The shot is the capture's own (a whole one, with its run and the SHA-256 of both originals); the end that the deadline round gives it
        // below is set on a copy of this one. When it is not whole, the message says how it ended.
        Expect(shot.end == WpdAgentCalibrationShotEnd::complete && shot.run.has_value() && !shot.originals[0].sha256.empty() && !shot.originals[1].sha256.empty(),
            label + ": the second shot ended whole, with its run and both originals (end " + std::to_string(static_cast<int>(shot.end)) + ", run kept " +
                (shot.run ? "1" : "0") + ", past deadline " + (shot.past_deadline ? "1" : "0") + ", hold up " + (shot.hold_up ? "1" : "0") + ", camera side " +
                std::to_string(static_cast<int>(drawing.taken.completion.result.camera_side)) + ", capture log: " + drawing.taken.log + ")");
        Expect(shot.setup.position.has_value() && SameMappingBits(shot.setup.position->mapping, drawing.given.mapping), label + ": the frozen view of the shot carries the hand position");
        if (round.way == Way::deadline) {
            shot.end = WpdAgentCalibrationShotEnd::stopped_after_originals;
            shot.past_deadline = true;
        }
        host.EndShot(shot);
        if (round.way == Way::deadline) {
            const bool composing = host.desk->Phase() == RecalibrationPhase::composing;
            Expect(composing, label + ": a drawing shot that a deadline stopped is composed, not calibrated (recalibration log: " + host.RecalibrationLog(!composing) + ")");
        } else {
            Expect(host.PumpTo(RecalibrationPhase::result), label + ": the job ends in a result");
            auto decision = RecalibrationDecision::quit;
            if (round.way == Way::not_written) {
                // The calibration is used: whichever of the two decisions the result offers (a checked one, or one that is not checked).
                const auto state = host.desk->StateOf(host.facts);
                const bool use = OffersAction(state, WpdAgentV3RecalibrationAction::Use);
                const bool use_unchecked = OffersAction(state, WpdAgentV3RecalibrationAction::UseUnchecked);
                Expect(use || use_unchecked, label + ": the result offers a calibration to use");
                if (!use && !use_unchecked) break;
                decision = use ? RecalibrationDecision::use : RecalibrationDecision::use_unchecked;
            }
            Expect(host.PressDecide(decision), label + ": the decision is taken");
        }
        Expect(host.PumpTo(RecalibrationPhase::idle), label + ": the flow ends after the composite");
        Expect(!host.ticks.condition_written && FolderBytes(house.Settings()) == settings_at_start, label + ": no revision was written, and the settings are as they were");
        Expect(host.ticks.resume_live == (round.way == Way::deadline ? 1 : 2), label + ": Live is asked for when the flow says so");
        const auto expected_purpose = round.way == Way::deadline ? WpdAgentCapturePurpose::calibration_drawing : WpdAgentCapturePurpose::calibration_decided;
        const bool composite_made = host.ticks.composed.has_value() && host.ticks.composed->second == expected_purpose &&
            host.ticks.composed->first.kind == WpdAgentV3ResultKind::Composite;
        Expect(composite_made, label + ": a composite was made of the drawing's pair (recalibration log: " + host.RecalibrationLog(!composite_made) + ")");
        // Its rows (R0 5.2): the calibration row is the first line of the notice that the end of the calibration left on the idle screen (the
        // quit, the reason that nothing was written, or that nothing was calibrated), and the mark of revision 1 (not calibrated) adds no row.
        {
            const auto idle = host.desk->StateOf(host.facts);
            const std::string notice = idle.rows.empty() ? std::string{} : idle.rows.front().text;
            Expect(!idle.rows.empty() && idle.rows.front().kind == RecalibrationRowKindCode(RecalibrationRowKind::notice), label + ": the idle screen says how the calibration ended");
            if (round.way == Way::quit) Expect(notice == RecalibrationQuitText(), label + ": the idle screen says that the calibration was quit");
            if (round.way == Way::deadline) Expect(notice == RecalibrationNotCalibratedText(false), label + ": the idle screen says that nothing was calibrated");
            Expect(!RecalibrationMarkIsUnchecked(host.desk->MarkInForce()), label + ": the mark in force is not on the side of unchecked");
            if (host.ticks.composed)
                ExpectDeskCompositeRows(host.ticks.composed->first, notice, RecalibrationMarkIsUnchecked(host.desk->MarkInForce()), label);
        }

        // The same originals as an ordinary pair capture, from the same position.
        const auto decided = shot.run ? SampleJpegSha256(*shot.run) : std::string{};
        Expect(StartAndDraw(agent).has_value(), label + ": Live starts again");
        const auto ordinary_shot = ShootFromLive(agent, house, WpdAgentCapturePurpose::pair, label + ", an ordinary pair capture of the same originals");
        Expect(ordinary_shot.ok && SameSnapshot(ordinary_shot.given, drawing.given), label + ": the ordinary capture is taken at the position of the shot");
        const auto ordinary = CheckPairShot(house, ordinary_shot, label + ", an ordinary pair capture of the same originals", round.way == Way::quit);
        Expect(StartAndDraw(agent).has_value(), label + ": Live starts again after the ordinary capture");
        Expect(!decided.empty() && decided == ordinary.jpeg_sha256,
            label + ": the composite after the decision is the JPEG of an ordinary pair capture of the same originals at the position of the shot");

        // The window's decided pair of the same originals: the position of the shot reaches it too, because the condition is the one it belongs to
        // (nothing was written). A drawing shot that only a deadline stopped is composed by the window through the same decided pair
        // (wpd_recalibration_ui.hpp, RecalibrationTakeCapture), so it is compared as well.
        Expect(drawing.grant.has_value(), label + ": the second shot has the grant of the position it was taken at");
        if (drawing.grant) CheckDecidedAgainstTheWindow(house, shot, ConfirmedPositionOfGrant(*drawing.grant), true, label);
    }
    StopAndWait(agent);
}

// ---------------------------------------------------------------------------------------------------------------------
// What does not end in a revision writes nothing. Each scene has a house of its own (a stop of a capture leaves a hold that the next scene must not
// meet), the desk on the Agent's sinks, and shots taken by the real capture on fake bodies (no Live View is needed for them: the setup is the
// condition's own position).
// ---------------------------------------------------------------------------------------------------------------------
struct QuietWorld {
    CaptureHouse house;
    WpdAgentStillCaptureSetup setup;
    std::string condition_sha256;
    std::map<std::string, std::string> settings_at_start;

    explicit QuietWorld(const Originals& originals) : house(originals) {
        MakeSettingsFolder(house.Settings());
        setup.selection = m2::SelectFixedComposite(house.Settings() / m2::kFixedCompositeConditionName, kHash);
        setup.geometry = m2::PreviewReviewGeometry{460, 307, 229, 3, 11, m2::MountOrientation::normal};
        Must(setup.selection.IsV3(), "the settings hold a condition v3");
        condition_sha256 = std::get<m2::LoadedFixedCompositeConditionV3>(*setup.selection.loaded).file_sha256;
        settings_at_start = FolderBytes(house.Settings());
    }
    [[nodiscard]] bool SettingsUntouched() const { return FolderBytes(house.Settings()) == settings_at_start; }

    // A shot of the desk: the press, the capture, and the end of the shot given to the desk.
    CaptureTaken Shoot(DeskHost& host, RecalibrationShot which, const AtShutter& at_shutter = {}) {
        Expect(host.PressShoot(which), "the shot is asked for");
        const auto purpose = which == RecalibrationShot::mat ? WpdAgentCapturePurpose::calibration_mat : WpdAgentCapturePurpose::calibration_drawing;
        auto taken = house.Capture(setup, purpose, at_shutter);
        Expect(taken.completion.calibration.has_value(), "the capture gave the end of the shot");
        if (taken.completion.calibration) host.EndShot(*taken.completion.calibration);
        return taken;
    }
    // The way to the result: the guide, the two shots, the job. The run of the drawing's pair is given back.
    bool ToResult(DeskHost& host, std::optional<records::RecordRun>* drawing_run = nullptr) {
        Expect(host.PressOpen(), "the guide is opened");
        (void)Shoot(host, RecalibrationShot::mat);
        const auto drawing = Shoot(host, RecalibrationShot::drawing);
        if (drawing_run && drawing.completion.calibration) *drawing_run = drawing.completion.calibration->run;
        return host.PumpTo(RecalibrationPhase::result);
    }
};

const AtShutter kStopAtTheShutter = [](WpdAgentStillCaptureControl& control) { control.stop_requested = true; };

void TestAStoppedFirstShot(const Cases& cases) {
    const std::string name = "a stopped first shot";
    QuietWorld world(cases.flat);
    DeskHost host(world.house, world.condition_sha256, StandInComputation());
    Expect(host.PressOpen(), name + ": the guide is opened");
    const auto taken = world.Shoot(host, RecalibrationShot::mat, kStopAtTheShutter);
    Expect(taken.completion.calibration.has_value() && taken.completion.calibration->end == WpdAgentCalibrationShotEnd::failed && !taken.completion.calibration->run.has_value(),
        name + ": a stop of the capture makes the shot a failure, and no originals are kept for the desk");
    Expect(host.desk->Phase() == RecalibrationPhase::idle, name + ": the flow is idle: a first shot that did not end whole is not a pair to calibrate from");
    ExpectShotFailedRows(host.desk->StateOf(host.facts).rows, name);
    Expect(world.SettingsUntouched(), name + ": the settings are as they were");
    Expect(host.desk->Judge(RecalibrationFlowEvent::Open(), host.facts).accepted, name + ": the way in is open again");
    Expect(!host.desk->Judge(RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, host.Serial()), host.facts).accepted, name + ": no pair on the mat is kept to shoot the drawing after");
}

void TestAStoppedSecondShot(const Cases& cases) {
    const std::string name = "a stopped second shot";
    QuietWorld world(cases.flat);
    DeskHost host(world.house, world.condition_sha256, StandInComputation());
    Expect(host.PressOpen(), name + ": the guide is opened");
    const auto mat = world.Shoot(host, RecalibrationShot::mat);
    Expect(mat.completion.calibration.has_value() && mat.completion.calibration->end == WpdAgentCalibrationShotEnd::complete && host.desk->Phase() == RecalibrationPhase::awaiting_drawing,
        name + ": the first shot ends whole and the flow waits for the drawing");
    const auto taken = world.Shoot(host, RecalibrationShot::drawing, kStopAtTheShutter);
    Expect(taken.completion.calibration.has_value() && taken.completion.calibration->end == WpdAgentCalibrationShotEnd::failed,
        name + ": a stop of the capture makes the second shot a failure (it is not a shot that only a deadline stopped)");
    Expect(host.desk->Phase() == RecalibrationPhase::idle, name + ": the flow is idle, with no composite and no job");
    Expect(!host.ticks.composed.has_value(), name + ": nothing was composed");
    ExpectShotFailedRows(host.desk->StateOf(host.facts).rows, name);
    Expect(world.SettingsUntouched(), name + ": the settings are as they were");
    Expect(host.desk->Judge(RecalibrationFlowEvent::Open(), host.facts).accepted, name + ": the way in is open again");
}

// A result that cannot be used: the sample cannot be read back (the sink took its report away), or the job has no place for its record.
void TestAnUnusableResult(const Cases& cases, const std::string& name, DeskSinks sinks, bool the_sample_was_made) {
    QuietWorld world(cases.flat);
    DeskHost host(world.house, world.condition_sha256, StandInComputation(), sinks);
    std::optional<records::RecordRun> drawing_run;
    Expect(world.ToResult(host, &drawing_run), name + ": the flow reaches a result");
    const auto state = host.desk->StateOf(host.facts);
    Expect(state.outcome.has_value() && state.outcome->verdict == WpdAgentV3Verdict::Unusable, name + ": the result is a calibration that cannot be used");
    Expect(!OffersAction(state, WpdAgentV3RecalibrationAction::Use) && !OffersAction(state, WpdAgentV3RecalibrationAction::UseUnchecked) &&
            OffersAction(state, WpdAgentV3RecalibrationAction::Retake) && OffersAction(state, WpdAgentV3RecalibrationAction::Quit),
        name + ": only retake and quit are offered");
    const auto serial = host.Serial();
    const auto outcome = host.OutcomeId();
    Expect(!host.desk->Judge(RecalibrationFlowEvent::Decide(RecalibrationDecision::use, serial, outcome), host.facts).accepted &&
            !host.desk->Judge(RecalibrationFlowEvent::Decide(RecalibrationDecision::use_unchecked, serial, outcome), host.facts).accepted,
        name + ": neither use nor use unchecked is taken");
    if (the_sample_was_made && drawing_run) {
        const auto review = drawing_run->Path() / "recalibration" / "review";
        const bool jpeg_there = Exists(review / "uncalibrated-review.jpg");
        const bool report_there = Exists(review / "uncalibrated-review.json");
        const bool sample_as_expected = jpeg_there && !report_there;
        Expect(sample_as_expected, name + ": the sample was made, and its report cannot be read back (JPEG there " + (jpeg_there ? "1" : "0") +
            ", report there " + (report_there ? "1" : "0") + ", review folder there " + (Exists(review) ? "1" : "0") +
            ", recalibration log: " + host.RecalibrationLog(!sample_as_expected) + ")");
    }
    Expect(world.SettingsUntouched(), name + ": the settings are as they were at the result");
    Expect(host.PressDecide(RecalibrationDecision::quit), name + ": quit is taken");
    Expect(host.PumpTo(RecalibrationPhase::idle), name + ": the flow ends after the composite");
    Expect(!host.ticks.condition_written && world.SettingsUntouched(), name + ": no revision was written, and the settings are as they were");
}

// A decision to use a calibration that the confirmation cannot write: the flow goes on to the composite, the settings are as they were, and the notice
// says why.
void TestAConfirmationThatFails(const Cases& cases, const std::string& name, DeskSinks sinks, const char* reason) {
    QuietWorld world(cases.flat);
    DeskHost host(world.house, world.condition_sha256, StandInComputation(), sinks);
    Expect(world.ToResult(host), name + ": the flow reaches a result");
    Expect(OffersAction(host.desk->StateOf(host.facts), WpdAgentV3RecalibrationAction::UseUnchecked), name + ": 'use unchecked' is offered");
    Expect(host.PressDecide(RecalibrationDecision::use_unchecked), name + ": the decision is taken");
    Expect(host.PumpTo(RecalibrationPhase::idle), name + ": the flow ends after the composite");
    Expect(!host.ticks.condition_written, name + ": no revision was written");
    Expect(world.SettingsUntouched(), name + ": the settings are as they were, byte for byte");
    Expect(host.ticks.resume_live == 2, name + ": Live is asked for after the first shot and after the composite");
    Expect(host.ticks.composed.has_value() && host.ticks.composed->second == WpdAgentCapturePurpose::calibration_decided, name + ": the pair of the drawing is composed after the failure");
    Expect(HasRow(host.desk->StateOf(host.facts).rows, RecalibrationRowKind::notice, RecalibrationNotConfirmedText(reason)), name + ": the notice says that nothing was written, and why");
    Expect(host.desk->MarkInForce() == RecalibrationMarkState::not_calibrated, name + ": the mark in force is still 'not calibrated'");
}

}  // namespace

// The scenes of this file. Called from main of the first source of the program, with COM started on the calling thread. The counts are added to
// those of the first source.
int RunCalibratedLiveAgreementScenes(const std::filesystem::path& fixtures, int& checks_out, int& failures_out) {
    try {
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        const auto scratch = NewFolder("calibrated-originals");
        std::cerr << "[originals]" << std::endl;
        Cases cases;
        cases.block = MakeBlockOriginals(scratch / "block");
        cases.flat = MakeFlatOriginals(scratch / "flat");
        cases.rendered = MakeRenderedOriginals(scratch / "rendered");
        const auto run = [&](const char* name, const std::function<void()>& scene) {
            std::cerr << "[" << name << "]" << std::endl;
            try {
                scene();
            } catch (const std::exception& error) {
                ++failures;
                std::cerr << "FAIL: " << name << " stopped with an exception: " << error.what() << std::endl;
            }
        };
        run("after a calibration on a flat pair", [&] { TestAfterTheCalibration(cases, false); });
        run("after a calibration on a rendered pair", [&] { TestAfterTheCalibration(cases, true); });
        run("decided composite at a hand position", [&] { TestDecidedCompositeAtAHandPosition(cases); });
        run("a stopped first shot", [&] { TestAStoppedFirstShot(cases); });
        run("a stopped second shot", [&] { TestAStoppedSecondShot(cases); });
        run("a result whose sample cannot be read back", [&] {
            DeskSinks sinks;
            sinks.job = [](const records::RecordRun& record_run, std::function<void(std::string_view)> log) -> std::unique_ptr<RecalibrationRecordSink> {
                return std::make_unique<BreakingRecordSink>(record_run, std::move(log));
            };
            TestAnUnusableResult(cases, "a result whose sample cannot be read back", sinks, true);
        });
        run("a job with no place for its record", [&] {
            DeskSinks sinks;
            sinks.job = [](const records::RecordRun&, std::function<void(std::string_view)>) -> std::unique_ptr<RecalibrationRecordSink> {
                throw std::runtime_error("no place for the record");
            };
            TestAnUnusableResult(cases, "a job with no place for its record", sinks, false);
        });
        run("a confirmation that cannot be made", [&] {
            DeskSinks sinks;
            sinks.confirm = [](const records::RecordRun&, const std::string&) -> std::unique_ptr<RecalibrationConfirmSink> {
                throw std::runtime_error("no sink for the confirmation");
            };
            TestAConfirmationThatFails(cases, "a confirmation that cannot be made", sinks, "write-failed");
        });
        run("a confirmation that throws at the mark", [&] {
            TestAConfirmationThatFails(cases, "a confirmation that throws at the mark", ConfirmThatThrows(ThrowingConfirmSink::At::mark), "write-failed");
        });
        run("a confirmation that throws when it reads the revision in force", [&] {
            TestAConfirmationThatFails(cases, "a confirmation that throws when it reads the revision in force", ConfirmThatThrows(ThrowingConfirmSink::At::read_active),
                "condition-changed");
        });
        std::cerr << "  scenes in which the decision was 'use' (a checked calibration), of the 2 that used a calibration: " << scenes_that_used_a_checked_calibration << std::endl;
        RemoveAll(scratch);
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "unexpected exception in the calibrated scenes: " << error.what() << std::endl;
    }
    checks_out = checks;
    failures_out = failures;
    return failures == 0 ? 0 : 1;
}
