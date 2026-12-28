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
// - The pose is kept as it is given: the record's base pose is `pose`, bit for bit, so the position that was seen is the position
//   that the live view and the next capture draw ({p_b, {}, nullopt} is the condition's fixed mapping). `entered` of the record is
//   what the pose does at the seam column's middle row relative to the parent's base pose, and its rotation about the axis.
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
    content_registration::PoseParameters pose;                // the pose of the target camera to keep
    SeamBlendSettings blend{kSeamBlendDesign};                // the design's blend width, as a hand step's cover check
    unsigned threads{1};                                      // of the cover check's scan (1..kSeamBlendMaxThreads)
    std::chrono::system_clock::time_point created;
};
struct HandRevisionOutcome {
    HandRevisionRefusal refusal{HandRevisionRefusal::record_refused};
    std::optional<FixedCompositeConditionV3> condition;       // the record, not written; set only when refusal is none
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
    if (!d::Finite(request.pose)) { out.refusal = HandRevisionRefusal::pose_not_finite; return out; }
    if (d::Same(request.pose, parent.base_pose)) { out.refusal = HandRevisionRefusal::nothing_to_keep; return out; }
    // A reader does not draw with a base pose outside the pose range (measured from 0, not from the parent's base pose as a hand step
    // is): such a record is not made. Asked first, because it is cheap and the cover check is not.
    {
        auto probe = parent;
        probe.base_pose = request.pose;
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
        const auto at = d::RelativeDisplacement(model, frame, parent.base_pose, request.pose, static_cast<double>(parent.seam.column), middle);
        out.entered = FixedCompositeRevisionChangeV3::Entered{at.x, at.y, request.pose.rz_deg - parent.base_pose.rz_deg};
        out.maximum_seam_displacement_px = d::MaximumSeamDisplacement(model, frame, parent.base_pose, request.pose, parent.seam.column,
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
    make.base_pose = request.pose;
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
