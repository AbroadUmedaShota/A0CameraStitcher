#pragma once
#include "a0/m2/experimental/confirmed_position.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/m2/experimental/registration_mapping.hpp"
#include "a0/m2/experimental/registration_pose.hpp"
#include "a0/m2/experimental/seam_blend.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace a0::m2::experimental {
// The revision that keeps a position set by hand (#471): the next revision after the one in force, of kind manual-adjustment, whose
// base pose is the pose a person saw in the preview of the result's hand adjustment. Pure: it reads and writes no file. The caller
// reads the revision in force and its profile, calls this, and writes the record through its own entrance (the camera agent through
// the entrance of its calibration, which asks again at the write whether the parent is still in force).
//
// - A position without a paper surface is kept as it is given: the record's base pose is `pose`, bit for bit, so the position that was
//   seen is the position that the live view and the next capture draw ({p_b, {}, nullopt} is the condition's fixed mapping). `entered`
//   of the record is what the kept pose does at the seam column's middle row relative to the parent's base pose, and its rotation about
//   the axis.
// - A position with a paper surface (`surface`: the estimate from the live view or from the photos fitted the paper's height and slope)
//   cannot be kept as it is, because a record has a base pose and no surface. The estimator holds the translation along the baseline at
//   the base pose and lets the paper's height carry a uniform shift along it (content_registration.hpp: the gauge), so the pose alone
//   is not the position that was seen. The record's base pose is then the pose that draws, on the table plane, what the position drew
//   at the seam column's middle row (PoseOnTablePlane): the height of the paper goes into the translation whole. A slope of the paper
//   is not a pose; what it leaves along the seam is measured and returned (`seam_difference_px`), for the caller to say.
// - The rig's identity is the parent's: profile, raster, seam, orientation and placement (v4), and the ranges and lines.
// - Nothing to keep: a pose that is the parent's base pose makes no record.
// - The only bounds are the ones a reader applies: the base pose inside the parent's pose range measured from 0
//   (RequireFixedCompositeBasePoseInEnvelopeV3, which the capture and the live view apply to every record), and the cover of the output
//   at the kept pose (CheckRegisteredMappingCover, the one cover check of a position: a hand step, a live estimate and a capture's
//   candidate call it). The check over the whole pose range that a calibration runs when it makes a record is not run here: the
//   record keeps the parent's ranges, and a position away from the base pose is checked where it is used, as it is today.
// - The size of the change is never a refusal (the owner's decision 9 of ADR-0046); it is recorded.
enum class HandRevisionRefusal {
    none,
    nothing_to_keep,      // the pose is the parent's base pose
    pose_not_finite,
    outside_envelope,     // the base pose would be outside the pose range: a reader would not draw with the record
    not_covered,          // the two cameras do not cover the output or the seam at the pose
    record_refused,       // the profile is not the parent's, or the record does not validate (what says why; a programming or file error)
};
[[nodiscard]] constexpr std::string_view HandRevisionRefusalWord(HandRevisionRefusal refusal) noexcept {
    switch (refusal) {
    case HandRevisionRefusal::none: return "none";
    case HandRevisionRefusal::nothing_to_keep: return "nothing_to_keep";
    case HandRevisionRefusal::pose_not_finite: return "pose_not_finite";
    case HandRevisionRefusal::outside_envelope: return "outside_envelope";
    case HandRevisionRefusal::not_covered: return "not_covered";
    case HandRevisionRefusal::record_refused: return "record_refused";
    }
    return {};
}

struct HandRevisionRequest {
    const LoadedFixedCompositeConditionV3* parent{};          // the revision in force (required)
    std::string_view profile_bytes;                           // the bytes of the parent's profile file
    content_registration::PoseParameters pose;                // the pose of the target camera of the position to keep
    SurfacePlane surface{};                                   // the paper surface of that position (all zero: the table plane)
    SeamBlendSettings blend{kSeamBlendDesign};                // the design's blend width, as a hand step's cover check
    unsigned threads{1};                                      // of the cover check's scan (1..kSeamBlendMaxThreads)
    std::chrono::system_clock::time_point created;
};
struct HandRevisionOutcome {
    HandRevisionRefusal refusal{HandRevisionRefusal::record_refused};
    std::optional<FixedCompositeConditionV3> condition;       // the record, not written; set only when refusal is none
    content_registration::PoseParameters pose{};              // the base pose of the record: `pose` given, or its pose on the table plane
    double seam_difference_px{};                              // SeamDifferencePx of the position given and the one kept (0 without a surface)
    FixedCompositeRevisionChangeV3::Entered entered{};        // filled once the profile was bound
    double maximum_seam_displacement_px{};
    bool cover_checked{};
    bool seam_covered{};
    bool output_covered{};
    std::string what;                                         // record_refused: the reader's or the maker's own words
};

namespace hand_revision_detail {
namespace cr = content_registration;
// The displacement at an output sample that going from pose `from` to pose `to` causes.
inline render::Point RelativeDisplacement(const cr::PoseModel& model, const cr::PlaneFrame& frame, const cr::PoseParameters& from,
    const cr::PoseParameters& to, double x, double y) {
    return hand_detail::Moved(hand_detail::Multiply(render::Invert(model.Homography(from)), model.Homography(to)), frame, x, y);
}
// The largest displacement along the seam column between two poses (rows every 32, the estimator's measure, and the last row).
inline double MaximumSeamDisplacement(const cr::PoseModel& model, const cr::PlaneFrame& frame, const cr::PoseParameters& from,
    const cr::PoseParameters& to, std::uint32_t seam_column, std::uint32_t height) {
    double worst = 0;
    const auto at = [&](std::uint32_t y) {
        const auto d = RelativeDisplacement(model, frame, from, to, static_cast<double>(seam_column), static_cast<double>(y));
        worst = std::max(worst, std::hypot(d.x, d.y));
    };
    for (std::uint32_t y = 0; y < height; y += 32) at(y);
    if (height > 0) at(height - 1);
    return worst;
}
inline bool Finite(const cr::PoseParameters& p) {
    for (const double v : {p.rx_deg, p.ry_deg, p.rz_deg, p.tx_mm, p.ty_mm, p.tz_percent})
        if (!std::isfinite(v)) return false;
    return true;
}
inline bool Same(const cr::PoseParameters& a, const cr::PoseParameters& b) {
    return a.rx_deg == b.rx_deg && a.ry_deg == b.ry_deg && a.rz_deg == b.rz_deg && a.tx_mm == b.tx_mm && a.ty_mm == b.ty_mm &&
        a.tz_percent == b.tz_percent;
}
struct NotCovered final : std::invalid_argument {
    using std::invalid_argument::invalid_argument;
};
// The pose that draws, on the table plane, what the position `seen` (a pose and a paper surface, no layer 2) draws at the output sample
// (x, y): the rotation, the tilt and the height of `seen`'s pose, and the translation that puts camera B's content at that sample where
// `seen` puts it. A level paper above the table makes the field of a translation along the baseline (design 11.3), so the paper's height
// goes into the pose whole; a slope does not. Newton on two unknowns with a finite-difference Jacobian, as SolveHandChange (the same step,
// tolerance and iteration count). Throws std::invalid_argument when it does not converge or the sample does not determine a translation.
inline cr::PoseParameters PoseOnTablePlane(const cr::PoseModel& model_b, const cr::CameraCentre& centre_a, render::Point origin_mm,
    const cr::PlaneFrame& frame, const RegisteredMapping& seen, double x, double y) {
    if (seen.parallax) throw std::invalid_argument("a kept position has no layer 2");
    const auto target = hand_detail::Moved(cr::RegisteredHomography(model_b, centre_a, origin_mm, seen.pose, seen.surface), frame, x, y);
    const auto at = [&](const cr::PoseParameters& p) { return hand_detail::Moved(model_b.Homography(p), frame, x, y); };
    auto pose = seen.pose;
    constexpr double kStepMm = 1e-3, kToleranceMm = 1e-12;
    for (int i = 0; i < 12; ++i) {
        const auto d = at(pose);
        const double ex = target.x - d.x, ey = target.y - d.y;
        if (std::hypot(ex, ey) < 1e-10) return pose;
        auto px = pose; px.tx_mm += kStepMm;
        auto py = pose; py.ty_mm += kStepMm;
        const auto dx = at(px), dy = at(py);
        const double a = (dx.x - d.x) / kStepMm, c = (dx.y - d.y) / kStepMm, b = (dy.x - d.x) / kStepMm, e = (dy.y - d.y) / kStepMm;
        const double det = a * e - b * c;
        if (!(std::abs(det) > kToleranceMm)) throw std::invalid_argument("the position at the seam does not determine a translation");
        pose.tx_mm += (ex * e - b * ey) / det;
        pose.ty_mm += (a * ey - c * ex) / det;
        if (!std::isfinite(pose.tx_mm) || !std::isfinite(pose.ty_mm)) throw std::invalid_argument("the position at the seam gives no pose");
    }
    const auto d = at(pose);
    if (std::hypot(target.x - d.x, target.y - d.y) > 1e-6) throw std::invalid_argument("the position could not be turned into a pose on the table plane");
    return pose;
}
}   // namespace hand_revision_detail

// Throws std::invalid_argument for input that is not a request (no parent, no hash, threads outside 1..kSeamBlendMaxThreads). Anything
// else that stops the record is a refusal of the outcome, never an exception.
[[nodiscard]] inline HandRevisionOutcome MakeHandRevision(const HandRevisionRequest& request, const FixedCompositeSha256& hash) {
    namespace d = hand_revision_detail;
    namespace cr = content_registration;
    if (!request.parent) throw std::invalid_argument("a hand revision needs the revision in force");
    if (!hash) throw std::invalid_argument("a hand revision needs the hash");
    if (request.threads < 1 || request.threads > kSeamBlendMaxThreads)
        throw std::invalid_argument("a hand revision's cover check takes 1..256 threads");
    const auto& parent = request.parent->condition;
    HandRevisionOutcome out;
    out.pose = request.pose;
    if (!d::Finite(request.pose) || !std::isfinite(request.surface.h0_mm) || !std::isfinite(request.surface.slope_x) ||
        !std::isfinite(request.surface.slope_y)) {
        out.refusal = HandRevisionRefusal::pose_not_finite;
        return out;
    }
    // A position with a paper surface: the pose that draws the same at the seam's middle on the table plane, and what is left along the seam.
    if (!request.surface.IsZero()) {
        try {
            const auto binding = BindFixedCompositeProfileV3(parent, request.profile_bytes, hash);
            const auto& raster = binding.parameters.raster;
            const cr::PoseModel model(binding.parameters.camera_b);
            const auto centre_a = cr::PoseModel(binding.parameters.camera_a).Centre({});
            const auto origin = cr::SurfaceOriginMm(raster, parent.seam.column);
            const auto frame = cr::FrameOfRaster(raster);
            const double middle = (static_cast<double>(raster.height_pixels) - 1) / 2;
            const RegisteredMapping seen{request.pose, request.surface, std::nullopt};
            out.pose = d::PoseOnTablePlane(model, centre_a, origin, frame, seen, static_cast<double>(parent.seam.column), middle);
            out.seam_difference_px = SeamDifferencePx(model, centre_a, origin, frame, seen, RegisteredMapping{out.pose, {}, std::nullopt},
                parent.seam.column, raster.height_pixels);
        } catch (const std::exception& e) {
            out.refusal = HandRevisionRefusal::record_refused;
            out.what = e.what();
            return out;
        }
        if (!d::Finite(out.pose) || !std::isfinite(out.seam_difference_px)) { out.refusal = HandRevisionRefusal::pose_not_finite; return out; }
    }
    const cr::PoseParameters pose = out.pose;
    if (d::Same(pose, parent.base_pose)) { out.refusal = HandRevisionRefusal::nothing_to_keep; return out; }
    // A reader does not draw with a base pose outside the pose range (measured from 0, not from the parent's base pose as a hand step
    // is): such a record is not made. Asked first, because it is cheap and the cover check is not.
    {
        auto probe = parent;
        probe.base_pose = pose;
        try {
            RequireFixedCompositeBasePoseInEnvelopeV3(probe);
        } catch (const FixedCompositePoseOutsideEnvelope&) {
            out.refusal = HandRevisionRefusal::outside_envelope;
            return out;
        } catch (const std::exception& e) {
            out.refusal = HandRevisionRefusal::record_refused;
            out.what = e.what();
            return out;
        }
    }

    FixedCompositeV3Request make;
    try {
        const auto binding = BindFixedCompositeProfileV3(parent, request.profile_bytes, hash);
        const cr::PoseModel model(binding.parameters.camera_b);
        const auto frame = cr::FrameOfRaster(binding.parameters.raster);
        const double middle = (static_cast<double>(binding.parameters.raster.height_pixels) - 1) / 2;
        const auto at = d::RelativeDisplacement(model, frame, parent.base_pose, pose, static_cast<double>(parent.seam.column), middle);
        out.entered = FixedCompositeRevisionChangeV3::Entered{at.x, at.y, pose.rz_deg - parent.base_pose.rz_deg};
        out.maximum_seam_displacement_px = d::MaximumSeamDisplacement(model, frame, parent.base_pose, pose, parent.seam.column,
            binding.parameters.raster.height_pixels);
        if (!std::isfinite(out.entered.seam_dx_px) || !std::isfinite(out.entered.seam_dy_px) || !std::isfinite(out.entered.rotation_deg) ||
            !std::isfinite(out.maximum_seam_displacement_px)) {
            out.refusal = HandRevisionRefusal::pose_not_finite;
            return out;
        }
    } catch (const std::exception& e) {
        out.refusal = HandRevisionRefusal::record_refused;
        out.what = e.what();
        return out;
    }

    make.profile_file = parent.source.profile_file;
    make.profile_bytes = std::string(request.profile_bytes);
    make.policy_sha256 = parent.source.policy_sha256;
    make.sequence = parent.revision.sequence + 1;
    make.parent_sha256 = request.parent->file_sha256;
    make.change.kind = FixedCompositeRevisionKind::manual_adjustment;
    make.change.entered = out.entered;
    make.change.maximum_seam_displacement_px = out.maximum_seam_displacement_px;
    make.orientation = parent.orientation;
    make.placement = parent.placement;
    make.raster = parent.raster;
    make.seam_column = parent.seam.column;
    make.seam_origin = parent.seam.origin;
    make.base_pose = pose;
    make.registration = parent.registration;
    make.seam_gate = parent.seam_gate;
    make.revision_rules = parent.revision_rules;

    // The check of this record: the cover at the kept pose, as a hand step is checked (a mapping that cannot be checked does not cover).
    const FixedCompositeCreationCheckV3 check = [&](const FixedCompositeConditionV3& made, const FixedCompositeProfileBinding& bound) {
        out.cover_checked = true;
        try {
            const auto cover = CheckRegisteredMappingCover(bound.parameters, RegisteredMapping{made.base_pose, {}, std::nullopt},
                made.seam.column, request.blend, request.threads);
            out.seam_covered = cover.seam_covered;
            out.output_covered = cover.output_covered;
        } catch (const std::invalid_argument&) {
            out.seam_covered = false;
            out.output_covered = false;
        }
        if (!out.seam_covered || !out.output_covered) throw d::NotCovered("the kept pose does not cover the output");
    };
    try {
        auto condition = MakeFixedCompositeConditionV3(make, request.created, hash, check);
        RequireFixedCompositeBasePoseInEnvelopeV3(condition);   // the record itself, as a reader asks it
        out.condition = std::move(condition);
        out.refusal = HandRevisionRefusal::none;
    } catch (const d::NotCovered&) {
        out.refusal = HandRevisionRefusal::not_covered;
    } catch (const std::exception& e) {
        out.refusal = HandRevisionRefusal::record_refused;
        out.what = e.what();
    }
    return out;
}
}   // namespace a0::m2::experimental
