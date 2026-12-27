#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_creation.hpp"
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/parallax_correction.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace a0::m2::experimental {
namespace {

ProvisionalOutcome Refused(ProvisionalRefusal refusal, std::string detail) {
    ProvisionalOutcome outcome;
    outcome.refusal = refusal;
    outcome.detail = std::move(detail);
    return outcome;
}

std::vector<unsigned char> Bytes(std::string_view text) { return std::vector<unsigned char>(text.begin(), text.end()); }

render::Matrix3 Multiply(const render::Matrix3& a, const render::Matrix3& b) {
    render::Matrix3 result{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            double sum = 0;
            for (int k = 0; k < 3; ++k) sum += a[3 * i + k] * b[3 * k + j];
            result[3 * i + j] = sum;
        }
    return result;
}

// K_new * inverse(K_old) for two pinhole intrinsics (upper triangular with the last row 0 0 1), written out so that no inverse is formed.
render::Matrix3 IntrinsicsStep(const render::CameraIntrinsics& from, const render::CameraIntrinsics& to) {
    const double sx = to.fx_pixels / from.fx_pixels, sy = to.fy_pixels / from.fy_pixels;
    return {sx, 0, to.cx_pixels - sx * from.cx_pixels,
            0, sy, to.cy_pixels - sy * from.cy_pixels,
            0, 0, 1};
}

// N's cameras carried to a placement: the profile bound again, and the two cameras of the placement (the left, the reference, is slot 0).
// `refused` is set when they cannot be carried; the other members are read only when it is not.
struct CarriedCameras {
    std::optional<FixedCompositeProfileBinding> n_profile;
    std::optional<std::array<render::CameraProjection, 2>> slots;
    std::optional<ProvisionalOutcome> refused;
};

CarriedCameras CarryRefused(ProvisionalRefusal refusal, std::string detail) {
    CarriedCameras carried;
    carried.refused = Refused(refusal, std::move(detail));
    return carried;
}

CarriedCameras CarryToPlacement(const FixedCompositeConditionV3& n, std::string_view in_force_profile_bytes,
    const RigPlacement& placement, const FixedCompositeSha256& hash) {
    const RigPlacement placed_in_n = PlacementOfCondition(n);

    // N's profile, bound again from the bytes the caller gives: what is carried over is what N's hash names.
    std::optional<FixedCompositeProfileBinding> n_profile;
    try {
        n_profile = BindFixedCompositeProfileV3(n, std::string(in_force_profile_bytes), hash);
    } catch (const std::invalid_argument&) {
        return CarryRefused(ProvisionalRefusal::invalid, "in-force-profile");
    }
    const render::DocumentRenderParameters& parent = n_profile->parameters;

    // Per side of the new placement: the lens of the body that is there now, and N's matrix on that side (the target's with N's base pose baked
    // in) carried to the new lens: H = K_new * inverse(K_old) * H_old, scaled so that h22 = 1. Then the body is turned about its principal
    // point by the difference of the side's count from N's (TurnCameraAboutPrincipalPoint, K_new * R(delta) * inverse(K_new)), which makes the
    // whole step K_new * R(delta) * inverse(K_old) * H_old. A side whose count did not change keeps the carried matrix bit for bit.
    const std::array<render::CameraProjection, 2> n_slots{parent.camera_a, parent.camera_b};
    const auto n_by_alias = AliasValuesOfSlots(placed_in_n, n_slots);
    std::array<render::Matrix3, 2> current;
    try {
        current = recalibration::CurrentMatricesOf(n, *n_profile);
    } catch (const std::invalid_argument&) {
        return CarryRefused(ProvisionalRefusal::invalid, "in-force-matrices");
    }
    std::array<render::Matrix3, 2> carried{};
    for (std::size_t slot = 0; slot < 2; ++slot) {
        const RigSide side = SideOfSlot(slot);
        const auto& lens = n_by_alias[RegisteredIndexAt(placement, side)].value;
        render::Matrix3 h = Multiply(IntrinsicsStep(n_slots[slot].intrinsics, lens.intrinsics), current[slot]);
        const double scale = h[8];
        if (!std::isfinite(scale) || scale == 0) return CarryRefused(ProvisionalRefusal::invalid, "carried-matrix");
        for (double& v : h) v /= scale;
        h[8] = 1.0;
        for (const double v : h)
            if (!std::isfinite(v)) return CarryRefused(ProvisionalRefusal::invalid, "carried-matrix");
        const QuarterTurns delta = TurnsAt(placement, side) - TurnsAt(placed_in_n, side);
        if (delta.Count() != 0) {
            try {
                h = TurnCameraAboutPrincipalPoint(render::CameraProjection(lens.intrinsics, lens.distortion, h), delta).document_to_image;
            } catch (const std::invalid_argument&) {
                return CarryRefused(ProvisionalRefusal::invalid, "turned-matrix");
            }
            for (const double v : h)
                if (!std::isfinite(v)) return CarryRefused(ProvisionalRefusal::invalid, "turned-matrix");
        }
        carried[slot] = h;
    }
    CarriedCameras result;
    result.slots = std::array<render::CameraProjection, 2>{
        render::CameraProjection(n_by_alias[RegisteredIndexAt(placement, RigSide::left)].value.intrinsics,
            n_by_alias[RegisteredIndexAt(placement, RigSide::left)].value.distortion, carried[0]),
        render::CameraProjection(n_by_alias[RegisteredIndexAt(placement, RigSide::right)].value.intrinsics,
            n_by_alias[RegisteredIndexAt(placement, RigSide::right)].value.distortion, carried[1])};
    result.n_profile = std::move(n_profile);
    return result;
}

// A provisional condition for two cameras (`slots`, the left one first) over `new_raster`, written out from `base`: the record that gives
// the seam and the rest. `in_force` gives the parent's hash, which is always the revision on disk, and the range that a raster not decided
// anew is held to. `range_anew`: the raster is one decided anew from what the cameras see (#470) and may reach beyond the sheet; every other
// raster that leaves the sheet (further than the revision on disk already does) is refused as before, with "profile-over-raster".
ProvisionalOutcome ProvisionalOverRaster(const LoadedFixedCompositeConditionV3& in_force, const FixedCompositeConditionV3& base,
    std::string_view in_force_profile_bytes, const RigPlacement& placement, const std::array<render::CameraProjection, 2>& slots,
    const render::OutputRaster& new_raster, recalibration::SeamPlacement seam, const FixedCompositeSha256& hash, bool range_anew = false) {
    if (!range_anew && !recalibration::RasterWithinSheetOrParent(new_raster, in_force.condition.raster, in_force_profile_bytes))
        return Refused(ProvisionalRefusal::invalid, "profile-over-raster");
    // The profile text: N's text with the two matrices under their aliases and the placement's order and version.
    std::string profile_text;
    try {
        profile_text = recalibration::ProvisionalProfileText(in_force_profile_bytes,
            ToRegistered(placement, std::array<render::Matrix3, 2>{slots[0].document_to_image, slots[1].document_to_image}), placement);
    } catch (const std::invalid_argument&) {
        return Refused(ProvisionalRefusal::invalid, "profile");
    }
    std::optional<render::DocumentRenderParameters> parameters;
    std::string fingerprint;
    try {
        const auto parsed = RigProfileV2::Parse(profile_text);
        fingerprint = parsed.FingerprintSha256();
        parameters = parsed.ValidateCalibrationForEvaluationInSides(new_raster, render::Resampling::bilinear);
    } catch (const std::invalid_argument&) {
        return Refused(ProvisionalRefusal::invalid, "profile-over-raster");
    }

    // The seam: the middle of the new overlap band, or N's column on the same place of the drawing.
    std::uint32_t seam_column = base.seam.column;
    FixedSeamOrigin seam_origin = base.seam.origin;
    if (seam == recalibration::SeamPlacement::keep_previous) {
        if (seam_column >= new_raster.width_pixels) return Refused(ProvisionalRefusal::uncovered, "seam-outside-raster");
    } else {
        try {
            seam_column = FixedCompositeProvisionalSeamColumn(*parameters);
        } catch (const std::invalid_argument&) {
            return Refused(ProvisionalRefusal::uncovered, "no-overlap-band");
        }
        seam_origin = FixedSeamOrigin::band_center_provisional;
    }

    // The record: N's own, with the profile, the raster, the seam, the base pose (zero: it is in the matrices) and the placement replaced.
    FixedCompositeConditionV3 condition = base;
    condition.source.profile_file_sha256 = hash(Bytes(profile_text));
    condition.source.profile_file = FixedCompositeProfileFileName(condition.source.profile_file_sha256);
    condition.source.profile_fingerprint_sha256 = fingerprint;
    condition.orientation = UniformMountOrientation(placement).value_or(MountOrientation::normal);
    condition.placement = IsMountOrientationPlacement(placement) ? std::nullopt : std::optional<RigPlacement>(placement);
    condition.raster = new_raster;
    condition.seam = {seam_column, seam_origin};
    condition.base_pose = content_registration::PoseParameters{};

    std::optional<FixedCompositeProfileBinding> binding;
    std::string text;
    try {
        text = FormatFixedCompositeConditionV3(condition) + "\n";
        binding = BindFixedCompositeProfileV3(condition, profile_text, hash);
    } catch (const std::invalid_argument&) {
        return Refused(ProvisionalRefusal::invalid, "record");
    }

    ProvisionalCondition result;
    result.provisional_sha256 = hash(Bytes(text));
    result.parent_sha256 = in_force.file_sha256;
    result.profile_bytes = std::move(profile_text);
    result.loaded = std::make_shared<const LoadedFixedCompositeConditionV3>(
        LoadedFixedCompositeConditionV3{std::move(condition), result.provisional_sha256, std::move(*binding)});
    ProvisionalOutcome outcome;
    outcome.condition = std::move(result);
    return outcome;
}

// A provisional condition for two cameras whose raster follows `base`'s with the calibration's own rules (ProposeRasterForCameras).
ProvisionalOutcome ProvisionalFromCameras(const LoadedFixedCompositeConditionV3& in_force, const FixedCompositeConditionV3& base,
    const FixedCompositeProfileBinding& n_profile, std::string_view in_force_profile_bytes, const RigPlacement& placement,
    const std::array<render::CameraProjection, 2>& slots, recalibration::RasterPlacement raster, recalibration::SeamPlacement seam,
    const FixedCompositeSha256& hash) {
    render::OutputRaster new_raster = base.raster;
    try {
        new_raster = recalibration::ProposeRasterForCameras(base, n_profile, slots[0], slots[1], raster, seam);
    } catch (const recalibration::RecalibrationRefused& refused) {
        // The code of a refusal that already names the raster (raster-too-large, raster-outside-sheet) is not prefixed again.
        std::string detail(recalibration::RefusalCode(refused.GetReason()));
        if (!detail.starts_with("raster-")) detail = "raster-" + detail;
        if (!refused.GetSubReason().empty()) detail += "-" + refused.GetSubReason();
        return Refused(ProvisionalRefusal::uncovered, detail);
    } catch (const std::invalid_argument&) {
        return Refused(ProvisionalRefusal::uncovered, "raster");
    }
    return ProvisionalOverRaster(in_force, base, in_force_profile_bytes, placement, slots, new_raster, seam, hash);
}

// A provisional condition for two cameras whose range is decided anew from what they see (#470), or nothing when that range cannot be
// decided or the record cannot be made over it. The seam is the middle of the new band (the rule is band_center when this is asked).
std::optional<ProvisionalOutcome> ProvisionalWithRangeAnew(const LoadedFixedCompositeConditionV3& in_force,
    const FixedCompositeConditionV3& base, const FixedCompositeProfileBinding& n_profile, std::string_view in_force_profile_bytes,
    const RigPlacement& placement, const std::array<render::CameraProjection, 2>& slots, const FixedCompositeSha256& hash) {
    // The design constants of layer 2's strain bound, as the calibration gives them to the creation check.
    const LayerTwoStrainDesignV3 layer_two{parallax_correction::kParallaxDesignDraft.weight_falloff_px,
        parallax_correction::kParallaxDesignDraft.maximum_strain};
    // From what the two cameras see; when that gives no condition, from the narrower base (the calibration tries the two in the same order).
    for (const auto base_of_range : {recalibration::AnewBase::cameras, recalibration::AnewBase::right_in_sheet}) {
        const auto anew = recalibration::ProposeRasterAnewForCameras(base, n_profile, in_force_profile_bytes, slots[0], slots[1],
            recalibration::kRasterAnewLeftMarginMm, layer_two, base_of_range);
        if (!anew) continue;
        auto outcome = ProvisionalOverRaster(in_force, base, in_force_profile_bytes, placement, slots, *anew,
            recalibration::SeamPlacement::band_center, hash, true);
        if (outcome.condition) return outcome;
    }
    return std::nullopt;
}

// ProvisionalFromCameras, and when the range that follows `base` leaves the sheet further than the revision on disk does (its refusal
// "profile-over-raster") under the calibration's own rules, the range decided anew instead. A revision whose range was decided anew reaches
// as far as its cameras saw; the cameras of another placement see a little further at one edge, and that is no reason to have no condition
// (#470). Every other refusal (the covers carried from N leave a gap, a profile that cannot be made) is given back as it is: the start made
// from the drawing answers those.
ProvisionalOutcome ProvisionalFromCamerasOrAnew(const LoadedFixedCompositeConditionV3& in_force, const FixedCompositeConditionV3& base,
    const FixedCompositeProfileBinding& n_profile, std::string_view in_force_profile_bytes, const RigPlacement& placement,
    const std::array<render::CameraProjection, 2>& slots, recalibration::RasterPlacement raster, recalibration::SeamPlacement seam,
    const FixedCompositeSha256& hash) {
    auto followed = ProvisionalFromCameras(in_force, base, n_profile, in_force_profile_bytes, placement, slots, raster, seam, hash);
    if (followed.condition || followed.detail != "profile-over-raster" || !recalibration::RasterMayBeDecidedAnew(raster, seam)) return followed;
    if (auto anew = ProvisionalWithRangeAnew(in_force, base, n_profile, in_force_profile_bytes, placement, slots, hash)) return *anew;
    return followed;
}

}  // namespace

ProvisionalOutcome MakeProvisionalCondition(const LoadedFixedCompositeConditionV3& in_force, std::string_view in_force_profile_bytes,
    const RigPlacement& placement, recalibration::RasterPlacement raster, recalibration::SeamPlacement seam, const FixedCompositeSha256& hash) {
    if (!hash) throw std::invalid_argument("provisional condition: no SHA-256 provider");
    if (!IsValidPlacement(placement)) throw std::invalid_argument("provisional condition: the placement names one camera on both sides");
    const FixedCompositeConditionV3& n = in_force.condition;
    const RigPlacement placed_in_n = PlacementOfCondition(n);
    if (placement == placed_in_n) throw std::invalid_argument("provisional condition: the placement is the one of the revision in force");

    const auto carried = CarryToPlacement(n, in_force_profile_bytes, placement, hash);
    if (carried.refused) return *carried.refused;
    return ProvisionalFromCamerasOrAnew(in_force, n, *carried.n_profile, in_force_profile_bytes, placement, *carried.slots, raster, seam, hash);
}

ProvisionalOutcome MakeProvisionalConditionForView(const LoadedFixedCompositeConditionV3& in_force, std::string_view in_force_profile_bytes,
    const RigPlacement& placement, recalibration::RasterPlacement raster, recalibration::SeamPlacement seam, const FixedCompositeSha256& hash) {
    if (!hash) throw std::invalid_argument("provisional condition: no SHA-256 provider");
    if (!IsValidPlacement(placement)) throw std::invalid_argument("provisional condition: the placement names one camera on both sides");
    const FixedCompositeConditionV3& n = in_force.condition;
    const RigPlacement placed_in_n = PlacementOfCondition(n);
    if (placement == placed_in_n) throw std::invalid_argument("provisional condition: the placement is the one of the revision in force");

    const auto carried = CarryToPlacement(n, in_force_profile_bytes, placement, hash);
    if (carried.refused) return *carried.refused;
    if (recalibration::RasterIsDecidedAnew(placement, placed_in_n, raster, seam)) {
        if (auto anew = ProvisionalWithRangeAnew(in_force, n, *carried.n_profile, in_force_profile_bytes, placement, *carried.slots, hash))
            return *anew;
    }
    return ProvisionalFromCamerasOrAnew(in_force, n, *carried.n_profile, in_force_profile_bytes, placement, *carried.slots, raster, seam, hash);
}

ProvisionalFromDrawing MakeProvisionalConditionFromDrawing(const LoadedFixedCompositeConditionV3& in_force,
    std::string_view in_force_profile_bytes, const RigPlacement& placement, const render::BgrImage& left_picture,
    const render::BgrImage& right_picture, recalibration::RasterPlacement raster, recalibration::SeamPlacement seam,
    const FixedCompositeSha256& hash) {
    if (!hash) throw std::invalid_argument("provisional condition: no SHA-256 provider");
    if (!IsValidPlacement(placement)) throw std::invalid_argument("provisional condition: the placement names one camera on both sides");
    const FixedCompositeConditionV3& n = in_force.condition;
    if (placement == PlacementOfCondition(n)) throw std::invalid_argument("provisional condition: the placement is the one of the revision in force");

    ProvisionalFromDrawing out;
    const auto carried = CarryToPlacement(n, in_force_profile_bytes, placement, hash);
    if (carried.refused) {
        out.outcome = *carried.refused;
        return out;
    }
    const auto& slots = *carried.slots;
    const auto fail = [&out](ProvisionalRefusal refusal, std::string detail) {
        out.outcome = Refused(refusal, std::move(detail));
        return out;
    };

    // The two pictures of the drawing, from the carried cameras as the first guess: the wide search finds how far the right one moved.
    recalibration::WideStart wide;
    try {
        wide = recalibration::EstimateWideStartOfCameras(left_picture, right_picture, placement, slots[0], slots[1]);
    } catch (const std::invalid_argument&) {
        return fail(ProvisionalRefusal::invalid, "wide-input");
    }
    out.wide_ran = true;
    out.wide_tiles = wide.tiles_agreed;
    if (!wide.determined) {
        out.wide_reason = wide.reason;
        return fail(ProvisionalRefusal::uncovered, "wide-" + wide.reason);
    }
    out.wide_determined = true;

    // The right camera, moved by what the search measured.
    const render::CameraProjection right = recalibration::CameraMovedBy(slots[1], wide.pose);
    for (const double v : right.document_to_image)
        if (!std::isfinite(v)) return fail(ProvisionalRefusal::invalid, "moved-matrix");

    // The raster: the left edge is pulled in until the left camera sees every row, and the seam's column moves with it, because the
    // column counts pixels of the raster.
    const auto seen = recalibration::RasterSeenFromTheLeftBy(n.raster, slots[0], kProvisionalLeftMarginMm);
    if (!seen || seen->removed_columns > n.seam.column) {
        // N's range cannot be pulled in for the left camera (a range made for cameras turned a quarter, for instance, is taller and narrower
        // than what they see now; a range decided anew reaches as far as the cameras of its own placement saw). Under the calibration's own
        // rules the start is made over the range decided anew (#470), in every placement.
        if (recalibration::RasterMayBeDecidedAnew(raster, seam)) {
            if (auto anew = ProvisionalWithRangeAnew(in_force, n, *carried.n_profile, in_force_profile_bytes, placement,
                    std::array<render::CameraProjection, 2>{slots[0], right}, hash)) {
                out.left_trim_mm = std::max(0.0,
                    static_cast<double>(anew->condition->loaded->condition.raster.region_um.left - n.raster.region_um.left) / 1000.0);
                out.outcome = std::move(*anew);
                return out;
            }
        }
        return fail(ProvisionalRefusal::uncovered, !seen ? "left-edge-unseen" : "left-edge-past-seam");
    }
    FixedCompositeConditionV3 base = n;
    base.raster = seen->raster;
    base.seam.column = n.seam.column - seen->removed_columns;

    out.outcome = ProvisionalFromCamerasOrAnew(in_force, base, *carried.n_profile, in_force_profile_bytes, placement,
        std::array<render::CameraProjection, 2>{slots[0], right}, raster, seam, hash);
    out.left_trim_mm = static_cast<double>(seen->raster.region_um.left - n.raster.region_um.left) / 1000.0;
    return out;
}

}  // namespace a0::m2::experimental
