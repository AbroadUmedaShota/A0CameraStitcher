// Pins the present output of the registration estimator, field by field and bit for bit, on synthetic scenes.
//
// Two paths are pinned:
//   - the capture path: content_registration::EstimateRegistration on two raw frames (pose only and with the paper surface);
//   - the live path: the entrance of the live estimate (EstimateLiveRegistration, reached through MakeLiveEstimator) on one
//     pair of live frames, which is what the live worker calls.
//
// The expected values (tests/estimator_pinning_expected.hpp) are what the code produced when this test was added. They are
// not values anyone judged right. A change that makes this test fail has changed the estimator's output; if the change is
// meant, regenerate the expected values with `m2_estimator_pinning_contracts --print` and say in the commit why they moved.
// No tolerance is applied: a double is compared by its 64 bits (one NaN pattern, since a NaN's sign and payload carry nothing).
//
// How a result is written down. A result becomes a list of "key=value" lines. Some lines are readable (the state, the reasons,
// the counts, the estimated pose as 16 hex digits per number). The rest of the fields are folded, group by group, into one
// FNV-1a hash per group, so that a mismatch names the group that moved. Every field of the result that a caller can read is in
// one of the lines.
//
// What the inputs depend on. The scenes come from tests/parallax_scene.hpp (a sheet of plane waves rendered through two
// cameras) and a linear congruential generator of its own: no <random>, no distribution of the standard library. Rendering
// uses the math library (cos, sin, pow, exp), so each scene also pins a hash of its input frames; a mismatch there means
// the frames changed (the generator or the math library), a mismatch only in the result means the estimator changed.
//
// The base pose. The estimator takes the pose p_b of the condition as the start, the prior centre and the origin of the ranges, and it
// has a separate way for a base pose of zero. Most scenes below have a base pose of zero; the ones with `base` in the name carry a
// base pose that is not zero, on the capture path (pose alone and with the paper), on the live path, and in a scene where a pose is
// outside the ranges seen from zero and inside them seen from p_b. Their lines carry the base pose, and the pose and the checks are
// also written in decimals, so that the lines can be read as they stand.
//
// No camera, window or file. Compiled with /fp:precise.
#include "a0/phase0/experimental/live_registration_runtime.hpp"
#include "a0/phase0/experimental/live_registration_estimate.hpp"
#include "estimator_pinning_expected.hpp"
#include "parallax_scene.hpp"
#include "synthetic_live_view_maps.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_MSC_VER) && defined(_M_X64)
#include <math.h>
#endif

using namespace a0::phase0::experimental;
namespace ex = a0::m2::experimental;
namespace render = a0::m2::render;
namespace gate = a0::m2::seam_gate;
namespace cr = a0::m2::experimental::content_registration;
namespace ps = parallax_scene;
using Pose = cr::PoseParameters;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const std::string& what) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAILED: " << what << '\n'; }
}

// ---- Writing a result down ----------------------------------------------------------------------------------------------
std::uint64_t BitsOf(double v) {
    if (std::isnan(v)) return 0x7ff8000000000000ull;
    std::uint64_t bits{};
    std::memcpy(&bits, &v, sizeof bits);
    return bits;
}
std::string Hex64(std::uint64_t v) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(v));
    return text;
}
std::string HexOf(double v) { return Hex64(BitsOf(v)); }

class Digest {
public:
    void Byte(unsigned char b) { state_ ^= b; state_ *= 1099511628211ull; }
    void U64(std::uint64_t v) { for (int i = 0; i < 8; ++i) Byte(static_cast<unsigned char>((v >> (8*i)) & 0xff)); }
    void Count(std::size_t n) { U64(static_cast<std::uint64_t>(n)); }
    void Bool(bool v) { U64(v ? 1 : 0); }
    template <class E> void Enum(E v) { U64(static_cast<std::uint64_t>(static_cast<long long>(v))); }
    void F64(double v) { U64(BitsOf(v)); }
    void Str(std::string_view s) { Count(s.size()); for (const char c : s) Byte(static_cast<unsigned char>(c)); }
    void Pt(const render::Point& p) { F64(p.x); F64(p.y); }
    void Pose6(const Pose& p) { F64(p.rx_deg); F64(p.ry_deg); F64(p.rz_deg); F64(p.tx_mm); F64(p.ty_mm); F64(p.tz_percent); }
    void Plane3(const ex::SurfacePlane& p) { F64(p.h0_mm); F64(p.slope_x); F64(p.slope_y); }
    template <class Array> void Numbers(const Array& values) { Count(values.size()); for (const double v : values) F64(v); }
    void Summary(const cr::ResidualSummary& s) { U64(s.count); F64(s.mean); F64(s.rms); F64(s.p95); F64(s.maximum); }
    void Image(const render::BgrImage& image) {
        U64(image.width); U64(image.height); Count(image.bgr.size());
        for (const auto b : image.bgr) Byte(b);
    }
    [[nodiscard]] std::uint64_t Value() const { return state_; }
private:
    std::uint64_t state_ = 1469598103934665603ull;
};

struct Lines {
    std::vector<std::string> values;
    void Add(const std::string& key, const std::string& value) { values.push_back(key + "=" + value); }
    void Add(const std::string& key, long long value) { Add(key, std::to_string(value)); }
    void Fold(const std::string& key, const Digest& digest) { Add(key, "#" + Hex64(digest.Value())); }
};
std::string Join(const std::vector<std::string>& codes) {
    std::string s;
    for (const auto& c : codes) s += (s.empty() ? "" : ",") + c;
    return s;
}
std::string HexPose(const Pose& p) {
    return HexOf(p.rx_deg) + " " + HexOf(p.ry_deg) + " " + HexOf(p.rz_deg) + " " + HexOf(p.tx_mm) + " " + HexOf(p.ty_mm) + " " + HexOf(p.tz_percent);
}
std::string HexPlane(const ex::SurfacePlane& p) { return HexOf(p.h0_mm) + " " + HexOf(p.slope_x) + " " + HexOf(p.slope_y); }
Pose Difference(const Pose& a, const Pose& b) {
    return Pose{a.rx_deg-b.rx_deg, a.ry_deg-b.ry_deg, a.rz_deg-b.rz_deg, a.tx_mm-b.tx_mm, a.ty_mm-b.ty_mm, a.tz_percent-b.tz_percent};
}
std::string DecimalPose(const Pose& p) {
    char text[200];
    std::snprintf(text, sizeof text, "%.4f %.4f %.4f %.4f %.4f %.4f", p.rx_deg, p.ry_deg, p.rz_deg, p.tx_mm, p.ty_mm, p.tz_percent);
    return text;
}

// The checks of a result: the four pose components or the two surface ones.
void PutChecks(Digest& d, const std::vector<cr::ComponentCheck>& checks_of) {
    d.Count(checks_of.size());
    for (const auto& c : checks_of) { d.Str(cr::EnvelopeComponentCode(c.component)); d.F64(c.value); d.F64(c.limit); d.Bool(c.exceeded); }
}
void PutOutputFrame(Digest& d, const std::optional<ex::OutputFrameDisplay>& frame) {
    d.Bool(frame.has_value());
    if (!frame) return;
    d.Pt(frame->camera_motion_mm); d.Pt(frame->lens_direction); d.F64(frame->lens_tilt_deg); d.F64(frame->rotation_clockwise_deg);
    d.Pt(frame->surface_high_side); d.Pt(frame->baseline_equivalent_motion_mm);
}
void PutOrientation(Digest& d, const cr::CameraOrientation& o) {
    d.Pt(o.centre_mm); d.F64(o.height_mm); d.F64(o.tilt_deg); d.Pt(o.lens_direction); d.F64(o.rotation_clockwise_deg);
}
void PutPoints(Digest& d, const std::vector<gate::SeamPoint>& points) {
    d.Count(points.size());
    for (const auto& p : points) {
        d.U64(p.x); d.U64(p.y); d.U64(p.block_column); d.U64(p.block_row); d.Bool(p.content); d.Enum(p.status); d.Enum(p.kind);
        d.Pt(p.normal); d.Pt(p.displacement); d.F64(p.visible_px); d.F64(p.uncertainty_px); d.F64(p.round_trip_px); d.F64(p.correlation);
        d.U64(p.search_radius_px); d.Enum(p.confirmation);
        d.Count(p.remeasurements.size());
        for (const auto& r : p.remeasurements) {
            d.Enum(r.variant); d.Enum(r.status); d.Enum(r.kind); d.Pt(r.normal); d.Pt(r.displacement); d.F64(r.uncertainty_px); d.Bool(r.agrees);
        }
    }
}

// Every field of a RegistrationResult.
Lines Describe(const cr::RegistrationResult& r) {
    Lines out;
    out.Add("state", std::string(cr::RegistrationStateCode(r.state)));
    out.Add("reasons", Join(r.reasons));
    out.Add("has_estimate", r.has_estimate ? 1 : 0);
    std::vector<std::string> exceeded;
    for (const auto c : r.exceeded) exceeded.emplace_back(cr::EnvelopeComponentCode(c));
    out.Add("exceeded", Join(exceeded));
    out.Add("pose", HexPose(r.pose));
    out.Add("pose_sigma", HexPose(r.pose_sigma));
    out.Add("surface_state", std::string(cr::SurfaceStateCode(r.surface.state)));
    out.Add("surface_plane", HexPlane(r.surface.plane));
    out.Add("surface_sigma", HexPlane(r.surface.sigma));
    const auto& g = r.diagnostics;
    out.Add("counts", "coarse_blocks:" + std::to_string(g.coarse_blocks.size()) + " unique:" + std::to_string(g.unique_blocks) + " consistent:" +
        std::to_string(g.consistent_blocks) + " anchors:" + std::to_string(g.anchor_blocks) + " consistent_anchors:" + std::to_string(g.consistent_anchor_blocks) +
        " points:" + std::to_string(g.points) + " inliers:" + std::to_string(g.inliers) + " outer:" + std::to_string(g.outer_iterations) +
        " gate_points:" + std::to_string(g.gate_points) + " global_contradicted:" + std::to_string(g.global_contradicted) +
        " seam_rows:" + std::to_string(g.seam_rows_checked) + " converged:" + std::to_string(g.converged ? 1 : 0) +
        " observations:" + std::to_string(g.observations.size()) + " last_points:" + std::to_string(g.last_points.size()) +
        " second_start:" + std::string(cr::SecondStartCode(g.second_start)));
    out.Add("vote", "performed:" + std::to_string(g.coarse_vote.performed ? 1 : 0) + " decided:" + std::to_string(g.coarse_vote.decided ? 1 : 0) +
        " candidates:" + std::to_string(g.coarse_vote.candidates) + " hypotheses:" + std::to_string(g.coarse_vote.hypotheses) +
        " support:" + std::to_string(g.coarse_vote.support) + " rival:" + std::to_string(g.coarse_vote.rival_support) +
        " anchor_support:" + std::to_string(g.coarse_vote.anchor_support) + " rival_anchor:" + std::to_string(g.coarse_vote.rival_anchor_support) +
        " unique_supporters:" + std::to_string(g.coarse_vote.unique_supporters));

    { Digest d; PutChecks(d, r.components); PutChecks(d, r.surface_components); out.Fold("g.checks", d); }
    { Digest d; d.Numbers(r.covariance); out.Fold("g.covariance", d); }
    {
        Digest d;
        const auto& p = r.display;
        d.F64(p.position_mm); d.F64(p.tx_mm); d.F64(p.ty_mm); d.F64(p.rotation_deg); d.F64(p.tilt_deg); d.F64(p.rx_deg); d.F64(p.ry_deg);
        d.F64(p.height_percent); d.F64(p.height_mm); PutOutputFrame(d, p.output_frame);
        out.Fold("g.display", d);
    }
    {
        Digest d;
        const auto& s = r.surface;
        d.Enum(s.state); d.Plane3(s.plane); d.Plane3(s.sigma); d.Numbers(s.covariance);
        d.Pt(s.frame.reference_mm); d.Pt(s.frame.reference_px); d.Pt(s.frame.camera_a_mm); d.Pt(s.frame.camera_b_mm);
        d.F64(s.frame.camera_a_height_mm); d.F64(s.frame.camera_b_height_mm); d.Pt(s.frame.baseline); d.F64(s.frame.baseline_length_mm);
        d.F64(s.frame.parallax_px_per_mm);
        d.F64(s.display.height_mm); d.F64(s.display.baseline_equivalent_mm); d.F64(s.display.tilt_deg); d.F64(s.display.tilt_x_deg);
        d.F64(s.display.tilt_y_deg); d.F64(s.display.scale_factor); d.F64(s.display.scale_minimum); d.F64(s.display.scale_maximum);
        d.Enum(s.estimate.state); d.Plane3(s.estimate.plane); d.F64(s.estimate.tilt_deg); d.Numbers(s.estimate.covariance);
        d.F64(s.estimate.baseline_equivalent_mm); d.F64(s.estimate.scale.factor); d.F64(s.estimate.scale.minimum); d.F64(s.estimate.scale.maximum);
        d.Bool(s.estimate.exceeded.height); d.Bool(s.estimate.exceeded.tilt); d.Bool(s.estimate.applied);
        out.Fold("g.surface", d);
    }
    {
        Digest d;
        PutOrientation(d, r.orientation.camera_a); PutOrientation(d, r.orientation.camera_b);
        d.F64(r.orientation.b_from_a.rotation_clockwise_deg); d.F64(r.orientation.b_from_a.tilt_deg); d.Pt(r.orientation.b_from_a.tilt_direction);
        out.Fold("g.orientation", d);
    }
    { Digest d; d.Numbers(r.joint_covariance); d.Numbers(r.document_homography); out.Fold("g.joint_and_homography", d); }
    {
        Digest d;
        d.F64(g.coarse_radius_x_px); d.F64(g.coarse_radius_y_px);
        d.Bool(g.coarse_pose.has_value()); if (g.coarse_pose) d.Pose6(*g.coarse_pose);
        d.F64(g.robust_scale_px); d.Summary(g.residual); d.Summary(g.residual_across); d.Summary(g.residual_along);
        d.F64(g.maximum_bin_bias_across_px); d.F64(g.maximum_bin_bias_along_px); d.Bool(g.residual_along_exceeded); d.F64(g.maximum_bin_bias_px);
        d.F64(g.brown_lowe_threshold); d.F64(g.maximum_prediction_sigma_px); d.F64(g.last_change_px); d.Numbers(g.change_history_px);
        d.F64(g.second_start_difference_px); d.Pt(g.gauge_direction); d.F64(g.information_condition_number); d.F64(g.maximum_surface_pose_correlation);
        d.Numbers(g.last_placement); d.Bool(g.last_placement_calibrated);
        out.Fold("g.diagnostic_values", d);
    }
    {
        Digest d;
        d.Count(g.coarse_blocks.size());
        for (const auto& b : g.coarse_blocks) {
            d.U64(b.y0); d.U64(b.rows); d.Enum(b.status); d.Pt(b.at); d.Pt(b.displacement); d.F64(b.correlation); d.Bool(b.consistent);
            d.Count(b.peaks.size());
            for (const auto& p : b.peaks) { d.Pt(p.displacement); d.F64(p.correlation); d.F64(p.colour_score); }
            d.Bool(b.voted); d.U64(b.compared_peaks); d.F64(b.colour_score); d.F64(b.colour_margin);
        }
        out.Fold("g.coarse_blocks", d);
    }
    {
        Digest d;
        const auto& v = g.coarse_vote;
        d.Bool(v.performed); d.U64(v.candidates); d.U64(v.hypotheses); d.F64(v.gradient_limit); d.U64(v.support); d.U64(v.rival_support);
        d.U64(v.anchor_support); d.U64(v.rival_anchor_support); d.U64(v.unique_supporters); d.Bool(v.decided); d.Pt(v.offset); d.Pt(v.gradient);
        d.F64(v.reference_row);
        const auto& s = g.coarse_shift;
        d.Bool(s.determined); d.Pose6(s.pose); d.Plane3(s.surface); d.U64(s.blocks); d.F64(s.maximum_miss_px); d.F64(s.surface_height_mm);
        d.F64(s.orthogonal_translation_mm);
        out.Fold("g.vote_and_shift", d);
    }
    {
        Digest d;
        const auto& w = g.fit_window;
        d.Bool(w.grown); d.F64(w.left_px); d.F64(w.right_px); d.F64(w.left_available_px); d.F64(w.right_available_px); d.Bool(w.left_cut);
        d.Bool(w.right_cut); d.U64(w.core_points); d.U64(w.refused_points);
        out.Fold("g.fit_window", d);
    }
    {
        Digest d;
        d.Count(g.observations.size());
        for (const auto& o : g.observations) {
            d.F64(o.x); d.F64(o.y); d.Bool(o.one_directional); d.Pt(o.normal); d.Pt(o.displacement); d.F64(o.sigma_px); d.F64(o.residual_px); d.F64(o.weight);
        }
        out.Fold("g.observations", d);
    }
    { Digest d; PutPoints(d, g.last_points); out.Fold("g.last_points", d); }
    return out;
}

// Every field of what the live entrance returns.
Lines Describe(const LiveEstimateOutcome& o) {
    Lines out;
    out.Add("usable", o.usable ? 1 : 0);
    out.Add("pose", HexPose(o.pose));
    out.Add("surface", HexPlane(o.surface));
    out.Add("estimated_surface", HexPlane(o.estimated_surface));
    out.Add("beyond_envelope", o.beyond_envelope ? 1 : 0);
    out.Add("change_px", HexOf(o.change_px));
    out.Add("inlier_fraction", HexOf(o.inlier_fraction));
    out.Add("band_brightness", HexOf(o.band_brightness));
    out.Add("prediction_sigma_px", HexOf(o.prediction_sigma_px));
    out.Add("exceeded", Join(o.exceeded));
    out.Add("reasons", Join(o.reasons));
    out.Add("detail", o.detail);
    return out;
}

// The checks of a result as they can be read: the value and the limit of each component, with `!` where the limit is exceeded. The value
// is the one the estimator compares with the range, which for a base pose that is not zero is seen from p_b.
std::string DecimalChecks(const cr::RegistrationResult& r) {
    std::string out;
    for (const auto* list : {&r.components, &r.surface_components})
        for (const auto& c : *list) {
            char text[96];
            std::snprintf(text, sizeof text, "%s:%.4f/%.4f%s", std::string(cr::EnvelopeComponentCode(c.component)).c_str(), c.value, c.limit, c.exceeded ? "!" : "");
            out += (out.empty() ? "" : " ") + std::string(text);
        }
    return out;
}
// Lines for a scene with a base pose that is not zero, put after the two input lines: the base pose (bits), whether it is zero (the
// estimator's own test), the estimated pose and its difference from p_b in decimals, and the checks in decimals when there are any.
void InsertBaseLines(std::vector<std::string>& values, const Pose& base, const Pose& estimated, const std::string& checks_text) {
    std::vector<std::string> added{"base_pose=" + HexPose(base), std::string("base_zero=") + (base.IsZero() ? "1" : "0"),
        "pose_decimal=" + DecimalPose(estimated), "pose_from_base_decimal=" + DecimalPose(Difference(estimated, base))};
    if (!checks_text.empty()) added.push_back("checks_decimal=" + checks_text);
    values.insert(values.begin() + 2, added.begin(), added.end());
}

// ---- Expected values and their comparison ------------------------------------------------------------------------------
struct Produced { std::string scene; std::vector<std::string> lines; };
std::vector<Produced>& AllProduced() { static std::vector<Produced> all; return all; }
bool print_mode = false;

const std::vector<std::string>* ExpectedFor(const std::string& scene) {
    for (const auto& e : estimator_pinning::ExpectedScenes()) if (scene == e.scene) return &e.lines;
    return nullptr;
}
// The lines of a scene: kept for --print, and compared with the expected ones otherwise. Returns whether they are the same.
bool Pin(const std::string& scene, const std::vector<std::string>& lines) {
    AllProduced().push_back({scene, lines});
    if (print_mode) return true;
    const auto* expected = ExpectedFor(scene);
    if (!expected) { Check(false, scene + ": no expected values"); return false; }
    bool same = expected->size() == lines.size();
    if (!same) std::cerr << scene << ": " << lines.size() << " lines, expected " << expected->size() << '\n';
    for (std::size_t i = 0; i < std::max(lines.size(), expected->size()); ++i) {
        const std::string* got = i < lines.size() ? &lines[i] : nullptr;
        const std::string* want = i < expected->size() ? &(*expected)[i] : nullptr;
        if (got && want && *got == *want) continue;
        same = false;
        std::cerr << scene << ": line " << i << "\n   expected " << (want ? *want : "(none)") << "\n   got      " << (got ? *got : "(none)") << '\n';
    }
    Check(same, scene + ": the output is the pinned one, bit for bit");
    return same;
}
bool SameLines(const std::vector<std::string>& a, const std::vector<std::string>& b) { return a == b; }

double Seconds(std::chrono::steady_clock::time_point since) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now()-since).count();
}
std::string InputLine(const render::BgrImage& image) { Digest d; d.Image(image); return "#" + Hex64(d.Value()); }

// ---- The generator of the inputs ---------------------------------------------------------------------------------------------
// Noise that is about Gaussian (the sum of four uniform draws), the same for the three channels of a pixel, from a seed.
void AddNoise(render::BgrImage& image, std::uint64_t seed, double sigma) {
    ps::Lcg r{seed*0x9E3779B97F4A7C15ull+1};
    for (std::size_t i = 0; i < image.bgr.size(); i += 3) {
        const double n = (r.Uniform()+r.Uniform()+r.Uniform()+r.Uniform()-2.0)*std::sqrt(3.0)*sigma;
        for (int c = 0; c < 3; ++c) image.bgr[i+c] = static_cast<std::uint8_t>(std::clamp(std::lround(image.bgr[i+c]+n), 0L, 255L));
    }
}

// The generator and the noise, apart from the estimator: the draws of the generator, and a flat frame with noise.
void GeneratorScene() {
    Lines out;
    ps::Lcg r{12345};
    std::string draws;
    for (int i = 0; i < 4; ++i) draws += (i ? " " : "") + HexOf(r.Uniform());
    out.Add("lcg_draws", draws);
    render::BgrImage flat{64, 48, std::vector<std::uint8_t>(static_cast<std::size_t>(64)*48*3, 120)};
    AddNoise(flat, 91, 6.0);
    out.Add("noise_frame", InputLine(flat));
    Pin("generator", out.values);
}

// ---- The capture path --------------------------------------------------------------------------------------------------------
// The settings of tests/content_registration_tests.cpp for the synthetic rig (a raster of 48 dpi, so lengths in pixels are small).
cr::RegistrationSettings CaptureSettings(unsigned seam_column, bool surface, const Pose& base_pose) {
    cr::RegistrationSettings s;
    s.base_pose = base_pose;
    s.geometry = {seam_column, 8, 4, 40, 400};
    s.envelope = {10.0, 2.0, 1.0, 1.0};
    s.limits.brown_lowe_alpha = 8; s.limits.brown_lowe_beta = 0.3; s.limits.minimum_unique_blocks = 2;
    s.limits.maximum_prediction_sigma_px = 1.0;
    s.limits.maximum_residual_rms_px = 0.5; s.limits.maximum_residual_p95_px = 1.0; s.limits.maximum_bin_bias_px = 0.5;
    s.limits.convergence_px = 0.02; s.limits.start_agreement_px = 0.3;
    s.design = cr::kRegistrationDesignDraft;
    s.design.coarse_block_rows = 256;
    s.design.coarse_maximum_radius_px = 256;
    s.design.fine_point_spacing_px = 32;
    s.design.fine_patch_px = 48;
    s.design.fine_search_radius_px = 16;
    s.design.second_start_search_radius_px = 16;
    s.design.fine_maximum_search_radius_px = 64;
    s.design.fine_global_search_radius_px = 36;
    if (surface) s.surface_envelope = cr::SurfaceEnvelope{10.0, 4.0};
    return s;
}

struct CaptureScene {
    const char* name;
    ps::PatternSpec pattern;
    bool paper_up;      // the paper is 5 mm above the table (a plane through the seam column)
    Pose b_pose;
    bool surface;       // the settings carry a surface envelope
    Pose base_pose{};   // p_b of the condition; B's pose is given against the calibrated pose, so it is p_b plus the move from p_b
    bool beyond_from_base{false};   // seen from p_b the pose is outside the range (rotation), and seen from zero it is inside
};

void CapturePath() {
    const ps::Rig rig = ps::StandardRig();
    const ps::SeamPlacement seam = ps::PlaceSeam(rig);
    const auto parameters = rig.Parameters();

    const ps::PatternSpec waves{};
    ps::PatternSpec cells;
    cells.kind = ps::PatternKind::periodic_grid;
    cells.period_mm = 14.0;
    ps::PatternSpec plain;
    plain.kind = ps::PatternKind::plain;

    // Five scenes with a base pose of zero: a pose that is found (six components), a pose and a paper that are found (eight), a sheet
    // with nothing to register on (undetermined), a pattern that repeats (undetermined, in the paper mode), and a pose beyond the range.
    // Four scenes with a base pose that is not zero: the first two are the first two above with the base pose added to B's pose, in
    // the third B's rotation is 2.5 degrees against a range of 2, which is outside the range seen from zero and inside it seen from
    // p_b (a rotation of 1.5 degrees), and in the fourth it is the other way round: B's rotation is -1.0 degrees, inside the range
    // seen from zero and outside it seen from p_b (-2.5 degrees), so the estimate is refused for the rotation.
    const Pose base_small{0.1, -0.1, 0.3, 1.0, -0.5, 0.2};
    const Pose base_turned{0.1, -0.1, 1.5, 1.0, -0.5, 0.2};
    const CaptureScene scenes[]{
        {"capture-pose-verified", waves, false, Pose{0.3, -0.2, 0.8, 3.0, -2.0, 0.5}, false},
        {"capture-surface-verified", waves, true, Pose{0.3, -0.2, 0.8, 3.0, -2.0, 0.5}, true},
        {"capture-undetermined-plain", plain, false, Pose{0.2, 0, 0, 2.0, 0, 0}, false},
        {"capture-undetermined-repeating", cells, false, Pose{0, 0, 0, 2.0, 0, 0}, true},
        {"capture-out-of-envelope", waves, false, Pose{0, 0, 3.5, 0, 0, 0}, false},
        {"capture-base-pose-verified", waves, false, Pose{0.4, -0.3, 1.1, 4.0, -2.5, 0.7}, false, base_small},
        {"capture-base-surface-verified", waves, true, Pose{0.4, -0.3, 1.1, 4.0, -2.5, 0.7}, true, base_small},
        {"capture-base-range-from-base", waves, false, Pose{0.3, -0.2, 2.5, 3.0, -2.0, 0.5}, false, base_turned},
        {"capture-base-range-beyond-base", waves, false, Pose{0.3, -0.2, -1.0, 3.0, -2.0, 0.5}, false, base_turned, true},
    };
    for (const auto& c : scenes) {
        const auto begin = std::chrono::steady_clock::now();
        ps::SceneSpec spec;
        spec.name = c.name;
        spec.pattern = c.pattern;
        spec.b_pose = c.b_pose;
        if (c.paper_up) spec.field.plane = ps::PlaneOver(seam, 5.0, 0, 0);
        const ps::SceneModel model(rig, seam, spec);
        const auto image_a = ps::RenderRaw(model, ps::Camera::a);
        const auto image_b = ps::RenderRaw(model, ps::Camera::b);
        const auto settings = CaptureSettings(seam.column, c.surface, c.base_pose);
        const auto rendered = Seconds(begin);
        const auto result = cr::EstimateRegistration(image_a, image_b, parameters, settings, 4);
        auto lines = Describe(result);
        lines.values.insert(lines.values.begin(), {"input_a=" + InputLine(image_a), "input_b=" + InputLine(image_b)});
        const bool based = !c.base_pose.IsZero();
        if (based) InsertBaseLines(lines.values, c.base_pose, result.pose, DecimalChecks(result));
        Pin(c.name, lines.values);
        std::cerr << "info " << c.name << ": " << cr::RegistrationStateCode(result.state) << " [" << Join(result.reasons) << "], frames " << rendered << " s, whole " << Seconds(begin) << " s\n";

        if (based) {
            // The scene is meant to take the way of a base pose that is not zero, and to be found.
            Check(!settings.base_pose.IsZero(), std::string(c.name) + ": the base pose is not zero");
            if (c.beyond_from_base) {
                Check(result.state == cr::RegistrationState::out_of_envelope, std::string(c.name) + ": the estimate is out of the range seen from p_b");
                Check(result.exceeded == std::vector<cr::EnvelopeComponent>{cr::EnvelopeComponent::rotation}, std::string(c.name) + ": only the rotation is out of the range");
            } else {
                Check(result.state == cr::RegistrationState::verified, std::string(c.name) + ": the estimate is verified");
            }
            // The pin sees a small change of the estimator's own constants on this way too.
            auto moved = settings;
            moved.design.tukey_constant += 0.001;
            const auto other = cr::EstimateRegistration(image_a, image_b, parameters, moved, 4);
            auto other_lines = Describe(other);
            other_lines.values.insert(other_lines.values.begin(), {"input_a=" + InputLine(image_a), "input_b=" + InputLine(image_b)});
            InsertBaseLines(other_lines.values, c.base_pose, other.pose, DecimalChecks(other));
            Check(!SameLines(other_lines.values, lines.values), std::string(c.name) + ": a design constant moved by a thousandth changes the written-down result");
        }
        if (std::string(c.name) == "capture-base-range-from-base") {
            // The same frames with a base pose of zero: B's rotation is outside the range seen from zero, so the result is another one.
            auto from_zero = settings;
            from_zero.base_pose = Pose{};
            const auto zero_result = cr::EstimateRegistration(image_a, image_b, parameters, from_zero, 4);
            Check(zero_result.state == cr::RegistrationState::out_of_envelope, std::string(c.name) + ": seen from a base pose of zero the estimate is out of the range");
            Check(zero_result.exceeded == std::vector<cr::EnvelopeComponent>{cr::EnvelopeComponent::rotation}, std::string(c.name) + ": seen from a base pose of zero only the rotation is out of the range");
            Check(zero_result.state != result.state || zero_result.reasons != result.reasons || zero_result.exceeded != result.exceeded,
                std::string(c.name) + ": the range is read from p_b, not from zero");
        }
        if (c.beyond_from_base) {
            // The same frames with a base pose of zero: B's rotation is inside the range seen from zero, so the estimate is verified.
            auto from_zero = settings;
            from_zero.base_pose = Pose{};
            const auto zero_result = cr::EstimateRegistration(image_a, image_b, parameters, from_zero, 4);
            Check(zero_result.state == cr::RegistrationState::verified, std::string(c.name) + ": seen from a base pose of zero the estimate is verified");
            Check(zero_result.exceeded.empty(), std::string(c.name) + ": seen from a base pose of zero nothing is out of the range");
        }
        // One thread gives the same bytes as four.
        if (std::string(c.name) == "capture-pose-verified") {
            const auto one = cr::EstimateRegistration(image_a, image_b, parameters, settings, 1);
            auto one_lines = Describe(one);
            one_lines.values.insert(one_lines.values.begin(), {"input_a=" + InputLine(image_a), "input_b=" + InputLine(image_b)});
            Check(SameLines(one_lines.values, lines.values), std::string(c.name) + ": one thread gives the same bytes as four");
            // The pin sees a small change of the estimator's own constants: one design constant moved by a thousandth.
            auto moved = settings;
            moved.design.tukey_constant += 0.001;
            const auto other = cr::EstimateRegistration(image_a, image_b, parameters, moved, 4);
            auto other_lines = Describe(other);
            other_lines.values.insert(other_lines.values.begin(), {"input_a=" + InputLine(image_a), "input_b=" + InputLine(image_b)});
            Check(!SameLines(other_lines.values, lines.values), std::string(c.name) + ": a design constant moved by a thousandth changes the written-down result");
        }
    }
}

// ---- The live path -----------------------------------------------------------------------------------------------------------
constexpr unsigned kViewWidth = ps::kRawWidth/2, kViewHeight = ps::kRawHeight/2;
constexpr double kScale = 0.5;
constexpr double kNoiseSigma = 2.0;

// The raw frame reduced by 2 (kernel 1 2 1 in both directions), as the live view's frame.
render::BgrImage Reduce(const render::BgrImage& raw) {
    render::BgrImage out{raw.width/2, raw.height/2, std::vector<std::uint8_t>(static_cast<std::size_t>(raw.width/2)*(raw.height/2)*3)};
    const int w = static_cast<int>(raw.width), h = static_cast<int>(raw.height);
    constexpr int weight[3]{1, 2, 1};
    for (unsigned k = 0; k < out.height; ++k) for (unsigned j = 0; j < out.width; ++j) for (int c = 0; c < 3; ++c) {
        int sum = 0;
        for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) {
            const int x = std::clamp(static_cast<int>(2*j)+a, 0, w-1), y = std::clamp(static_cast<int>(2*k)+b, 0, h-1);
            sum += weight[a+1]*weight[b+1]*raw.bgr[(static_cast<std::size_t>(y)*raw.width+x)*3+c];
        }
        out.bgr[(static_cast<std::size_t>(k)*out.width+j)*3+c] = static_cast<std::uint8_t>((sum+8)/16);
    }
    return out;
}
render::BgrImage Noise(unsigned char mean, double sigma, std::uint64_t seed) {
    render::BgrImage image{kViewWidth, kViewHeight, std::vector<std::uint8_t>(static_cast<std::size_t>(kViewWidth)*kViewHeight*3, mean)};
    AddNoise(image, seed, sigma);
    return image;
}

cr::RegistrationLimits LiveLimits() {
    cr::RegistrationLimits l;
    l.brown_lowe_alpha = 8; l.brown_lowe_beta = 0.3; l.minimum_unique_blocks = 3;
    l.maximum_prediction_sigma_px = 0.25; l.maximum_residual_rms_px = 0.3; l.maximum_residual_p95_px = 0.6; l.maximum_bin_bias_px = 0.25;
    l.convergence_px = 0.05; l.start_agreement_px = 0.25;
    return l;
}
LiveRegistrationRanges Ranges(bool surface = true) {
    LiveRegistrationRanges r;
    r.envelope.position_mm = 10; r.envelope.rotation_deg = 2; r.envelope.tilt_deg = 1; r.envelope.height_percent = 1;
    if (surface) r.surface_envelope = ex::SurfaceEnvelope{40, 8};
    r.omega_margin_px = 4; r.guard_px = 14; r.band_half_width_px = 178;
    r.apply_beyond_envelope = true;
    return r;
}

// The rig of the live C: the plan of the live estimate on a synthetic rig, with the nominal map of the live view.
struct LiveRig {
    ps::Rig rig{ps::StandardRig()};
    ps::SeamPlacement seam{ps::PlaceSeam(rig)};
    Pose base_pose;     // p_b of the condition: the live job carries it, and the condition's fixed mapping is drawn with it
    std::shared_ptr<LiveRegistrationContext> context;
    FixedPreviewPlan plan;
    explicit LiveRig(const Pose& base = Pose{}) : base_pose(base) {
        const auto parameters = rig.Parameters();
        const auto grid = MakeFixedPreviewGrid(rig.raster, kScale);
        const ex::RegisteredMapping fixed{base_pose, {}, std::nullopt};
        const auto maps = synthetic_live_view_maps::NominalMaps({ps::kRawWidth, ps::kRawHeight}, {kViewWidth, kViewHeight});
        context = std::make_shared<LiveRegistrationContext>(parameters, rig.raster, seam.column, grid, maps.camera_b, kViewWidth, kViewHeight, false, fixed);
        context->live_limits = LiveLimits();
        context->table_a = BakeOutputToCamera(LiveViewOutputToCamera(parameters.camera_a, grid, maps.camera_a, kViewWidth, kViewHeight, false), grid.width, grid.height);
        context->table_b = BakeOutputToCamera(LiveViewRegisteredOutputToCamera(*context, fixed), grid.width, grid.height);
        plan.lens_aware = true; plan.view_width = kViewWidth; plan.view_height = kViewHeight; plan.scale_x = plan.scale_y = kScale; plan.view_maps = maps;
        plan.grid = grid; plan.output_width = grid.width; plan.output_height = grid.height;
        plan.capture_seam_column = seam.column;
        plan.scaled_seam_column = static_cast<std::uint32_t>(std::floor((seam.column+0.5)*kScale));
        plan.view.seam_column = plan.scaled_seam_column;
        plan.settings = ScaleSeamBlendSettings(ex::kSeamBlendDesign, 640.0/7360.0, 640.0/7360.0);
        plan.mapped = std::make_shared<const ex::MappedFixedSeamInput>(ex::MappedFixedSeamInput{grid.width, grid.height,
            TableOutputToCamera(context->table_a, grid.width, grid.height), TableOutputToCamera(context->table_b, grid.width, grid.height)});
        plan.live = context;
    }
};

struct LiveFrames { render::BgrImage a, b; };
LiveFrames MakeLiveFrames(const LiveRig& live, const ps::PatternSpec& pattern, const ps::HeightField& field, const Pose& b_pose, std::uint64_t noise_seed) {
    ps::SceneSpec spec;
    spec.name = "live";
    spec.pattern = pattern;
    spec.field = field;
    spec.b_pose = b_pose;
    const ps::SceneModel model(live.rig, live.seam, spec);
    LiveFrames frames{Reduce(ps::RenderRaw(model, ps::Camera::a)), Reduce(ps::RenderRaw(model, ps::Camera::b))};
    AddNoise(frames.a, noise_seed*2+11, kNoiseSigma);
    AddNoise(frames.b, noise_seed*2+12, kNoiseSigma);
    return frames;
}

// The entrance of the live estimate as the live worker uses it: the estimator made by MakeLiveEstimator for the plan, called with
// one job and one pair of frames. `design` is the live estimate's design.
LiveEstimateOutcome RunLiveEstimate(const LiveRig& live, const LiveRegistrationRanges& ranges, const LiveEstimatorDesign& design,
    const render::BgrImage& a, const render::BgrImage& b) {
    const auto plan = std::make_shared<const FixedPreviewPlan>(live.plan);
    const auto estimator = MakeLiveEstimator([plan] { return plan; }, kLiveTrackerDesignDraft,
        [design](const LiveEstimatorInputs& in) { return EstimateLiveRegistration(in, design); }, ranges);
    LiveJob job;
    job.kind = LiveJobKind::full;
    job.base_pose = live.base_pose;
    job.start_pose = live.base_pose;
    return estimator(job, a, b);
}
Lines LiveLines(const LiveEstimateOutcome& outcome, const render::BgrImage& a, const render::BgrImage& b) {
    auto lines = Describe(outcome);
    lines.values.insert(lines.values.begin(), {"input_a=" + InputLine(a), "input_b=" + InputLine(b)});
    return lines;
}

void LivePath() {
    LiveRig live;
    const ps::PatternSpec waves{};
    const auto design = kLiveEstimatorDesignDraft;

    // The paper 5 mm up and B moved in every component: a full estimate with the paper surface (eight components).
    {
        const auto begin = std::chrono::steady_clock::now();
        ps::HeightField field;
        field.plane = ps::PlaneOver(live.seam, 5.0, 0, 0);
        const auto frames = MakeLiveFrames(live, waves, field, Pose{0.2, 0.1, -0.6, 3.0, -2.0, 0.4}, 107);
        const auto outcome = RunLiveEstimate(live, Ranges(), design, frames.a, frames.b);
        const auto lines = LiveLines(outcome, frames.a, frames.b);
        Pin("live-surface-usable", lines.values);
        std::cerr << "info live-surface-usable: usable " << outcome.usable << " [" << Join(outcome.reasons) << "], whole " << Seconds(begin) << " s\n";

        // The live estimate uses two threads; one thread gives the same bytes.
        auto single = design;
        single.thread_count = 1;
        const auto one = RunLiveEstimate(live, Ranges(), single, frames.a, frames.b);
        Check(SameLines(LiveLines(one, frames.a, frames.b).values, lines.values), "live-surface-usable: one thread gives the same bytes as two");
        // The pin sees a small change of the estimator's own constants: one design constant moved by a thousandth.
        auto moved = design;
        moved.grid.estimator.tukey_constant += 0.001;
        const auto other = RunLiveEstimate(live, Ranges(), moved, frames.a, frames.b);
        Check(!SameLines(LiveLines(other, frames.a, frames.b).values, lines.values),
            "live-surface-usable: a design constant moved by a thousandth changes the written-down outcome");
    }
    // A condition whose base pose is not zero: the job carries p_b and the fixed mapping is drawn with it. B is moved from p_b as in the
    // first scene, the paper is 5 mm up, and the estimate is a full one with the paper surface.
    {
        const auto begin = std::chrono::steady_clock::now();
        const Pose base{0.1, -0.1, 0.3, 1.0, -0.5, 0.2};
        const LiveRig based(base);
        ps::HeightField field;
        field.plane = ps::PlaneOver(based.seam, 5.0, 0, 0);
        const auto frames = MakeLiveFrames(based, waves, field, Pose{0.3, 0.0, -0.3, 4.0, -2.5, 0.6}, 811);
        const auto outcome = RunLiveEstimate(based, Ranges(), design, frames.a, frames.b);
        auto lines = LiveLines(outcome, frames.a, frames.b);
        InsertBaseLines(lines.values, base, outcome.pose, "");
        Pin("live-base-surface-usable", lines.values);
        std::cerr << "info live-base-surface-usable: usable " << outcome.usable << " [" << Join(outcome.reasons) << "], whole " << Seconds(begin) << " s\n";

        Check(!based.base_pose.IsZero(), "live-base-surface-usable: the base pose is not zero");
        Check(outcome.usable, "live-base-surface-usable: the estimate is usable");
        // The pin sees a small change of the estimator's own constants on this way too.
        auto moved = design;
        moved.grid.estimator.tukey_constant += 0.001;
        const auto other = RunLiveEstimate(based, Ranges(), moved, frames.a, frames.b);
        auto other_lines = LiveLines(other, frames.a, frames.b);
        InsertBaseLines(other_lines.values, base, other.pose, "");
        Check(!SameLines(other_lines.values, lines.values), "live-base-surface-usable: a design constant moved by a thousandth changes the written-down outcome");
    }
    // The pose alone (the condition has no surface envelope; six components).
    {
        const auto begin = std::chrono::steady_clock::now();
        const auto frames = MakeLiveFrames(live, waves, {}, Pose{0.1, -0.1, 0.6, -3.0, 2.0, 0}, 600);
        const auto outcome = RunLiveEstimate(live, Ranges(false), design, frames.a, frames.b);
        Pin("live-pose-only", LiveLines(outcome, frames.a, frames.b).values);
        std::cerr << "info live-pose-only: usable " << outcome.usable << " [" << Join(outcome.reasons) << "], whole " << Seconds(begin) << " s\n";

        // A band that does not reach past the guard on C's grid: refused with a reason, on the same frames.
        auto narrow = Ranges();
        narrow.band_half_width_px = 20;
        const auto refused = RunLiveEstimate(live, narrow, design, frames.a, frames.b);
        Pin("live-refused-band", LiveLines(refused, frames.a, frames.b).values);
    }
    // B beyond the condition's range (2.6 degrees, the range is 2): applied when the condition says so, and not otherwise.
    {
        const auto begin = std::chrono::steady_clock::now();
        const auto frames = MakeLiveFrames(live, waves, {}, Pose{0, 0, 2.6, 1.0, 0, 0}, 701);
        const auto applied = RunLiveEstimate(live, Ranges(), design, frames.a, frames.b);
        Pin("live-beyond-applied", LiveLines(applied, frames.a, frames.b).values);
        auto strict = Ranges();
        strict.apply_beyond_envelope = false;
        const auto kept = RunLiveEstimate(live, strict, design, frames.a, frames.b);
        Pin("live-beyond-not-applied", LiveLines(kept, frames.a, frames.b).values);
        std::cerr << "info live-beyond: applied " << applied.usable << " [" << Join(applied.reasons) << "], not applied " << kept.usable << " [" << Join(kept.reasons)
                  << "], whole " << Seconds(begin) << " s\n";
    }
    // A live view at night: black with noise (nothing is estimated).
    {
        const auto a = Noise(4, 3.0, 10), b = Noise(4, 3.0, 20);
        const auto outcome = RunLiveEstimate(live, Ranges(), design, a, b);
        Pin("live-dark", LiveLines(outcome, a, b).values);
        std::cerr << "info live-dark: usable " << outcome.usable << " [" << Join(outcome.reasons) << "]\n";
    }
}

// The writing-down itself sees one bit.
void WritingDownSeesOneBit() {
    cr::RegistrationResult r;
    r.pose = Pose{0.1, 0.2, 0.3, 0.4, 0.5, 0.6};
    const auto base = Describe(r).values;
    auto moved = r;
    std::uint64_t bits{};
    std::memcpy(&bits, &moved.pose.rz_deg, sizeof bits);
    bits ^= 1;
    std::memcpy(&moved.pose.rz_deg, &bits, sizeof bits);
    Check(!SameLines(Describe(moved).values, base), "the last bit of a pose component changes the written-down result");
    auto observed = r;
    observed.diagnostics.observations.push_back({});
    Check(!SameLines(Describe(observed).values, base), "an observation changes the written-down result");
    auto nan_a = r, nan_b = r;
    nan_a.pose.rx_deg = std::numeric_limits<double>::quiet_NaN();
    nan_b.pose.rx_deg = -std::numeric_limits<double>::quiet_NaN();
    Check(SameLines(Describe(nan_a).values, Describe(nan_b).values), "two NaNs are written down alike");
    Check(Hex64(BitsOf(1.0)) == "3ff0000000000000" && Hex64(BitsOf(-0.0)) == "8000000000000000", "a double is written as its 64 bits");
}

// Every scene of the expected values was produced, once. A Pin call that is removed leaves its scene without a comparison; this finds it.
void CheckEveryExpectedSceneWasUsed() {
    for (const auto& e : estimator_pinning::ExpectedScenes()) {
        int produced = 0;
        for (const auto& p : AllProduced()) if (p.scene == e.scene) ++produced;
        Check(produced == 1, std::string(e.scene) + ": the expected scene was produced exactly once (" + std::to_string(produced) + " times)");
    }
}

void PrintExpected() {
    std::cout << "#pragma once\n// Expected output of the estimator on the scenes of tests/estimator_pinning_tests.cpp, as the code produced it when the test was added.\n"
                 "// Written by `m2_estimator_pinning_contracts --print`; regenerate only when a change of the estimator's output is meant.\n"
                 "#include <string>\n#include <vector>\n\nnamespace estimator_pinning {\nstruct ExpectedScene {\n    const char* scene;\n    std::vector<std::string> lines;\n};\n"
                 "inline const std::vector<ExpectedScene>& ExpectedScenes() {\n    static const std::vector<ExpectedScene> scenes{\n";
    const auto quote = [](const std::string& text) {
        std::string q = "\"";
        for (const char c : text) { if (c == '\\' || c == '"') q += '\\'; q += c; }
        return q + "\"";
    };
    for (const auto& p : AllProduced()) {
        std::cout << "        {" << quote(p.scene) << ", {\n";
        for (const auto& line : p.lines) std::cout << "            " << quote(line) << ",\n";
        std::cout << "        }},\n";
    }
    std::cout << "    };\n    return scenes;\n}\n}\n";
}
}  // namespace

int main(int argc, char** argv) {
    print_mode = argc > 1 && std::string(argv[1]) == "--print";
#if defined(_MSC_VER) && defined(_M_X64)
    // The runtime of MSVC on x64 takes FMA3 versions of cos, sin, exp and pow on a CPU that has FMA3, and they can differ from the others
    // in the last bit. The frames of the scenes and the estimator both call them, so they are switched off here: the expected values then
    // do not depend on the CPU that runs the test.
    const int fma3_after = _set_FMA3_enable(0);
    std::cerr << "info FMA3 of the runtime's math functions after the switch: " << fma3_after << '\n';
#endif
    const auto started = std::chrono::steady_clock::now();
    try {
        WritingDownSeesOneBit();
        GeneratorScene();
        CapturePath();
        LivePath();
        if (!print_mode) CheckEveryExpectedSceneWasUsed();
    } catch (const std::exception& error) {
        std::cerr << "FAILED: exception " << error.what() << '\n';
        ++failures;
    }
    std::cerr << "info whole run: " << Seconds(started) << " s\n";
    if (print_mode) { PrintExpected(); return failures ? 1 : 0; }
    std::cout << "estimator_pinning: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
