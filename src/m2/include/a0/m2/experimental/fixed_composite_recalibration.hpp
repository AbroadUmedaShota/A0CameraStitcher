#pragma once
#include "a0/m2/document_render.hpp"
#include "a0/m2/experimental/content_registration.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/quarter_turn.hpp"
#include "a0/m2/experimental/recalibration_mat.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::m2::experimental::recalibration {
// Recalibration of camera B from one pair (#434, docs/design/recalibration-from-pair.md). After the cameras were moved apart (or
// together), the lens and camera A are kept, and the mapping of camera B is taken again from the content of one pair of originals:
// the pose of B is estimated against the active revision's profile, baked into the document-to-image matrix of B in a new draft
// profile, and a new revision of the condition (kind `recalibrated`) is made that names the new profile, a new output raster and a
// new seam column. The previous revision and its profile are never touched.
//
// Pure computation: no camera, no clock (the time is a parameter), no file read or written, no hash of its own (the SHA-256
// provider is a parameter). The caller (the development entrance, the preview) writes what a ready proposal holds, in the order
// of the design: the profile copy first, then the revision.
//
//   R1 EstimateWideStart      the wide search: the pair is matched over the whole range of overlaps (10 to 90 percent of the
//                             width), the matched tiles are carried to the document through the calibrated mappings of A and
//                             B, and the rigid shift of the document plane (tx, ty, rz) between them is the start p0.
//   R2 (in ProposeRecalibration)  the estimator of #417 in six degrees of freedom (no paper surface), base pose p0, with the
//                             condition's ranges, limits and geometry. It has to be `verified`.
//   R3 ReanchoredProfileText  B's document-to-image matrix of the new draft profile is PoseModel(B).CameraHomography(p-hat).
//   R4 ProposeFromPose        the output raster, the seam column, the candidate revision and the creation check of
//                             fixed_composite_creation_v3.hpp.
//      VerifyCandidate        the estimator again on the new profile, the way the capture path runs it: the pose it finds has to
//                             be close to nothing (the line is registration.limits.convergencePx).
//   R5 SelectionOfCandidate   the candidate as the in-memory selection that the pair composite takes (a thin step; the composite
//                             itself is the existing one).
//
// There is no default in code for any range, line or limit: they come from the active revision's condition. The estimator's design
// constants (RegistrationDesign) are the caller's, as in the capture path.

inline constexpr std::string_view kEstimateRecordSchema="a0.pair-recalibration-estimate.v1";
// The roles of the two cameras in this recalibration (ADR-0045 decision 4): the mapping of the target is taken again against the
// reference, whose block of the profile is kept. Inputs::camera_a is the reference's original and camera_b the target's. The records
// name the cameras by these aliases; an object keyed by alias lists its keys in alias order.
inline constexpr std::string_view kReferenceCamera="CAM-A";
inline constexpr std::string_view kTargetCamera="CAM-B";
static_assert(kReferenceCamera<kTargetCamera,"the records write the reference's key first, which must be the alias order");
// What the new profile's calibration says made it. `method` stays the planar chart's (the lens and A are the chart's); the tool
// tells the difference (docs/design/rig-profile-v2.md, notes of section 7).
inline constexpr std::string_view kToolId="a0-pair-reanchor";
inline constexpr std::string_view kToolVersion="1.0.0";

// Where the seam goes in the new revision (the owner's decision Q1; both are supported).
//  band_center    the middle of the new overlap band of the new profile (origin band-center-provisional). The default.
//  keep_previous  the column of the active revision, the same place on the drawing (origin operator).
enum class SeamPlacement {band_center,keep_previous};
// How big the composite's raster is (the owner's decision Q2).
//  follow_camera_b  the left and DPI of the active revision; the right edge moves by the amount that the right edge of B's cover moved,
//                   and the top and the bottom edges move inwards over the rows that B no longer sees, by no more than B's ends on the
//                   seam column moved (never outwards). The default.
//  keep             the active revision's raster.
enum class RasterPlacement {follow_camera_b,keep};
// What a range decided anew (#470) is cut out of.
//  cameras         what the two cameras can see of the document plane, on the sheet or beyond any of its edges. The first choice.
//  right_in_sheet  the same, not beyond the sheet's right edge and without the guard around the sensor (a smaller box to search). Tried when
//                  the first leaves no candidate, so that what is gained above and below the sheet is not lost to a right edge too far out
//                  or to a box of too many pixels.
enum class AnewBase {cameras,right_in_sheet};
// What the three lines of the mat path (mat::kRecalibrationStopLines: a camera's tilt against the mat, the cut from the bottom of the drawing, the
// right edge's mismatch) do with a calibration that is past them. The owner, 2026-12-27: past a line the calibration is offered with a warning
// instead of being stopped. The values of the lines are not changed by this.
//  stop        a run of the path that is past a line ends there (mat_refused), as it always did. The default of the computation.
//  offer_tilt  the tilt does not end a run: it is listed in MatReport::over_line and the path goes on. The bottom cut and the right edge end it.
//  offer       none of the three ends a run of ProposeFromMat: each is listed in MatReport::over_line and the candidate is made when the rest
//              of the path holds. ProposeRecalibrationFromMat searches as with offer_tilt, and only when that search leaves no candidate does
//              it run the runs that ended on the bottom cut or the right edge once more with the lines offered: a candidate past one of those
//              two lines is the answer only when there is no other.
enum class MatLinePolicy {stop,offer_tilt,offer};
// The top of the first row and the bottom of the last row, in millimetres of the document plane, on which the two cameras' covers share a
// band wide enough for the seam at the calibration.
struct RangeAnewSeen {double top_mm{},bottom_mm{};};
// A camera sees a point, for a range decided anew, when its pixel lies this far inside every side of the sensor (raw pixels; two pixels of
// the live view). The live view is drawn from a reduced picture that is turned with the camera: a range that ends on the sensor's very edge
// has output pixels that fall half a pixel outside the turned live frame, and the joined live view is then not drawn at all.
inline constexpr double kRasterAnewSensorEdgePx=24.0;

// Why a proposal is not ready. More than one can be set.
enum class Refusal {
    no_overlap,              // R1 found no overlap (the reason of the wide search is in Proposal::refusal_reason)
    band_uncovered,          // the target camera does not see every row of the raster (the pose moved it up or down, or turned it)
    range_collapsed,         // the raster that follows the target camera's cover would have no width
    estimate_failed,         // the estimator refused its settings or threw
    estimate_not_verified,   // R2 is not `verified` (the reasons are in the estimate)
    tilt_exceeded,           // |(rx, ry)| of the estimate is over registration.envelope.tiltDeg: the camera was turned, not moved
    height_exceeded,         // |tz| of the estimate is over registration.envelope.heightPercent: the height, focus or zoom changed
    profile_invalid,         // the new profile or the new record does not pass the readers
    raster_too_large,        // the new raster is over the render limits
    raster_outside_sheet,    // the new raster goes beyond the sheet that the profile describes
    creation_check_failed,   // the creation check of fixed_composite_creation_v3.hpp refused (the sentence is in `detail`)
    reestimate_not_verified, // the estimator on the new profile is not `verified`
    reestimate_displacement, // the estimator on the new profile still moves the seam by more than registration.limits.convergencePx
    stopped,                 // the caller's stop was asked for
    mat_refused,             // the path of the mat stopped (ProposeFromMat); the lower-level reason is the code of the mat stage's refusal ("mat-...")
};
[[nodiscard]] std::string_view RefusalCode(Refusal refusal);

// Thrown by the pieces that make part of a proposal (ProposeRaster, ProposeFromPose's helpers); the reason is the refusal that
// the proposal gets, and `sub_reason` the lower-level reason that goes with it (a code of the closed sets of Proposal::refusal_reason,
// or empty). A std::invalid_argument, so a caller that does not tell the reasons apart treats it as any other bad input.
class RecalibrationRefused : public std::invalid_argument {
public:
    RecalibrationRefused(Refusal reason,const std::string& what,std::string sub_reason={}):std::invalid_argument(what),reason_(reason),sub_reason_(std::move(sub_reason)){}
    [[nodiscard]] Refusal GetReason() const noexcept {return reason_;}
    [[nodiscard]] const std::string& GetSubReason() const noexcept {return sub_reason_;}
private:
    Refusal reason_;
    std::string sub_reason_;
};

enum class Stage {wide_search,fine_fit,bake,check,verify};
[[nodiscard]] std::string_view StageCode(Stage stage);

struct Inputs {
    // The two originals in the stored pixel order that the profile's mappings are defined on. Needed by R1, R2 and VerifyCandidate;
    // ProposeFromPose and the pieces that take a pose do not read them.
    const render::BgrImage* camera_a{};
    const render::BgrImage* camera_b{};
    // The revision in force, its SHA-256 (the parent of the new revision) and the bytes of the profile file it names. The profile
    // is verified against the revision before anything is estimated.
    FixedCompositeConditionV3 active;
    std::string active_sha256;
    std::string profile_bytes;
    SeamPlacement seam{SeamPlacement::band_center};
    RasterPlacement raster{RasterPlacement::follow_camera_b};
    // The mat path decides the candidate's range anew from what the two cameras see (ProposeRasterAnewForCameras) instead of following the
    // active revision's rows (#470). The caller sets it with RasterMayBeDecidedAnew (in every placement). Only ProposeFromMat and ProposeRecalibrationFromMat read it;
    // ProposeRecalibrationFromMat runs the path again when it leaves no candidate: first with the narrower base (`raster_anew_base`), and only
    // then without it.
    bool raster_anew{};
    // What the range decided anew is cut out of (read only with `raster_anew`).
    AnewBase raster_anew_base{AnewBase::cameras};
    // Read only with `raster_anew`: the range decided anew is held against the range that follows the active revision (the range of every
    // calibration of this placement until now), so that deciding it anew never costs what following would have kept. The path measures how
    // far the anew range's edges lie inside the following range's, within the active revision's range (MatReport::range_anew_gives_up_mm), and
    // ProposeRecalibrationFromMat asks the following run as well when that is over kRangeAnewGivesUpToleranceMm (see there). The caller sets
    // it for a placement without an odd quarter turn; a camera turned a quarter has no following range worth keeping, and runs as before.
    bool raster_anew_keeps_rows{};
    // What a line of the mat path does with a calibration past it. Only ProposeFromMat and ProposeRecalibrationFromMat read it.
    MatLinePolicy mat_line_policy{MatLinePolicy::stop};
    // The share (0 < share <= 1) of the registration's ranges (the envelope of the right camera's pose and the range of the paper's surface)
    // that the range of the output and the creation check are held to on the mat path. 1: the ranges whole. The candidate's own record
    // keeps the ranges whole either way. ProposeRecalibrationFromMat lowers it by itself (kNarrowedAlignmentShares); callers leave it at 1.
    double alignment_range_share{1.0};
    // The design constants of the strain bound of layer 2, as MakeFixedCompositeCreationCheckV3 takes them (required when the
    // condition enables layer 2).
    std::optional<LayerTwoStrainDesignV3> layer_two;
    // The pair: its identity (pair-...), the SHA-256 of the two originals, and the time of the shot (UTC, YYYY-MM-DDTHH:MM:SSZ).
    std::string pair_id,original_a_sha256,original_b_sha256,measured_at_utc;
    FixedCompositeSha256 hash;
    // The estimator's design constants (the capture path passes content_registration::kRegistrationDesignDraft) and the threads of
    // its measurer (1..256; the result does not depend on it).
    content_registration::RegistrationDesign design{};
    unsigned thread_count{1};
    // Asked often by the estimator and between the stages; true ends the work (Refusal::stopped). It is not asked inside the wide search or
    // inside the creation check: a stop is seen when they end, so it is late by at most the length of that stage.
    content_registration::RegistrationControl control;
    // The time of the new revision (the caller's clock).
    std::chrono::system_clock::time_point now{};
    // Called when a stage begins (the screen shows its name and the seconds since the call).
    std::function<void(Stage)> progress;
};

// Two windows of one size in two upright pictures of different sizes, for the overlap estimator, which matches pictures of one size.
// The origins are in the upright pictures (after each side's turn); `prior_x` and `prior_y` are the prior between the windows: a window
// point = a point of the other window + prior, in the estimator's sense.
struct CommonShapeWindows {
    unsigned width{},height{};   // the size of both windows
    unsigned a_x{},a_y{};        // the origin of the window in the left (reference) picture
    unsigned b_x{},b_y{};        // the origin of the window in the right (target) picture
    int prior_x{},prior_y{};
};
// The lead of the right window inside the left one when the geometry leaves a choice. It is larger than the estimator's search radius
// (at most 200 pixels, a design constant of overlap_similarity.cpp that this header cannot check), so that the true shift between the
// windows does not fall to zero or below, where the estimator finds no overlap.
inline constexpr int kCommonShapeLeadPixels=512;
// The windows that hold the overlap of two upright pictures of the sizes `a` (left) and `b` (right) whose prior is (prior_x, prior_y), or
// nullopt when no window can hold the overlap with the prior inside it (prior_x <= 0 or >= the window width, |prior_y| >= the window
// height). Both windows are min(width) x min(height); the horizontal lead is kCommonShapeLeadPixels and the vertical shift 0 where the
// geometry allows them, and the nearest value where it does not. Pictures of one size give the identity: the origins 0 and the prior
// unchanged.
[[nodiscard]] std::optional<CommonShapeWindows> CommonShapeWindowsOf(QuarterTurnSize a,QuarterTurnSize b,int prior_x,int prior_y);

// R1. `determined` false: no start. `reason` is the overlap estimator's reason code (no-tiles, insufficient-tiles, outside-image,
// tied-starts) or `no-correspondence` / `fit-failed` / `prior-rejected`. Two pictures of different shapes (one side turned by an odd
// count of quarter turns and the other by an even one) are searched over windows of one size (CommonShapeWindowsOf); when no window can
// hold the overlap the reason is `prior-rejected`.
struct WideStart {
    bool determined{};
    std::string reason;
    unsigned tiles_agreed{};
    unsigned correspondences{};      // tiles whose two points both have a document point
    // p0: only tx, ty and rz are set. Against the active revision's profile (pose 0), like the estimator's pose.
    content_registration::PoseParameters pose;
    // The fit of the document points of B to those of A, mm.
    double residual_rms_mm{},residual_max_mm{};
};
// Throws std::invalid_argument for a programming error (missing images, different sizes, a profile the revision does not name).
[[nodiscard]] WideStart EstimateWideStart(const Inputs& inputs);

// What a pose estimate fitted, in the pixels of camera B (the calibration's fitResidualPixels): the residual of each point that
// the fit kept, carried from output pixels to camera B's pixels by the local scale of the new mapping. A measured value, never a
// line.
struct ProfileFit {
    double rms_px{},max_px{};
    unsigned points{};
};
[[nodiscard]] ProfileFit FitInCameraPixels(const content_registration::RegistrationResult& estimate,const render::OutputRaster& raster,
    const render::CameraProjection& camera_b_after);

// What the new profile's calibration block records.
struct Provenance {
    std::string provenance_id;         // identifier (the record of the estimate is what it points at)
    std::string measured_at_utc;
    std::string input_sha256_camera_b; // the pair's original of camera B
    ProfileFit fit;                    // camera B's pixels
};
// R3. The new draft profile as text. Every value that is not named below is the parent's, byte for byte (A's whole block, the lens
// of B, the conventions, the sheet): camera B's documentToImage is PoseModel(B).CameraHomography(p_hat); status stays draft and
// profileId is null (a changed profile is a new profile, and the parent's approval is not carried); calibration.method and chartId
// are the parent's, toolId is kToolId, inputSha256 and fitResidualPixels of CAM-B are the pair's, those of CAM-A the parent's, and
// baselineMm, overlapMm and cameraToDocumentMm of CAM-B are null (they were measured by hand and B moved). Throws
// std::invalid_argument when the parent is not a calibrated draft or the result does not pass RigProfileV2::Parse.
[[nodiscard]] std::string ReanchoredProfileText(std::string_view parent_profile_bytes,const content_registration::PoseParameters& p_hat,
    const Provenance& provenance);

// ---- The path of the mat (the one-button recalibration, #434) ----
// The grid of the mat gives the new document-to-image matrix of both cameras (mat::Build); this path turns them into a candidate the way the path above
// does from a pose of B: the new draft profile with both matrices, the raster, the seam, the candidate revision and the creation check. It reads no image.
// The path above is not touched, and nothing is shared with it but the parts that take a mapping.

// The tool version that a profile of the mat path names (the tool id is kToolId); a provisional value.
inline constexpr std::string_view kMatToolVersion="2.0.0";

// The matrices that the active revision draws with, "before" for the mat path: A's as the profile holds it, B's as the revision places it (the profile's
// B moved by the revision's reference pose). The stage, the raster and the screen all read these two and no others.
[[nodiscard]] std::array<render::Matrix3,2> CurrentMatricesOf(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent);

// What the new profile's calibration block records of a profile made from the mat.
struct MatProvenance {
    std::string provenance_id;                  // identifier (the record of the estimate is what it points at)
    std::string measured_at_utc;
    std::array<std::string,2> input_sha256;     // the pair's originals: CAM-A, CAM-B
    std::array<ProfileFit,2> fit;               // the grid fit's residual in each camera's pixels
};
// The new draft profile as text. The two documentToImage are the matrices given (normalised: [2][2] is exactly 1, else it throws); status stays draft, profileId
// is null, calibration.tool is kToolId and kMatToolVersion, provenanceId and measuredAt are the provenance's, inputSha256 and fitResidualPixels are the
// pair's for both cameras, and baselineMm, overlapMm and cameraToDocumentMm of both cameras are null (they were measured by hand). Every other value (the
// intrinsics, the lens, the conventions, the sheet, calibration.method and chartId) is the parent's, byte for byte. Throws std::invalid_argument when the
// parent is not a calibrated draft or the result does not pass RigProfileV2::Parse.
// #463: `document_to_image`, `provenance.input_sha256` and `provenance.fit` are in slots (the reference first, the target second) and each is written under
// the alias of the body that `placement` puts in that slot; for the default placement (A on the left) that is CAM-A, CAM-B as before. The profile's
// cameraOrder and schemaVersion are set to the placement's (2.0.0 / CAM-A-left-CAM-B-right, 2.1.0 / CAM-B-left-CAM-A-right) when the parent's order names the
// other body on the left; a top/bottom order is kept.
[[nodiscard]] std::string MatProfileText(std::string_view parent_profile_bytes,const std::array<render::Matrix3,2>& document_to_image,const MatProvenance& provenance,
    const RigPlacement& placement=RigPlacement{});

// The profile of a provisional condition (rig_placement.hpp, MakeProvisionalCondition): the parent's text with the two documentToImage matrices (in alias
// order: [0] CAM-A, [1] CAM-B) and the order and the version of the placement, and nothing else changed (no provenance, no tool, no profileId). Deterministic.
// Throws std::invalid_argument when the parent is not a calibrated draft, a matrix is not finite or not normalised, or the result does not pass RigProfileV2::Parse.
[[nodiscard]] std::string ProvisionalProfileText(std::string_view parent_profile_bytes,const std::array<render::Matrix3,2>& document_to_image_by_alias,
    const RigPlacement& placement);

// The shift that the paper's content gives camera B on the drawing, measured with the estimator that the capture path runs (see MeasurePaperShift).
//  measured      the estimator's uniform shift was determined: `pose` holds its two translations (tx_mm, ty_mm; the other parameters are 0).
//  not_measured  it was not determined, and every one of the estimate's reasons is a lack of marks: nothing is known of the shift, and none is applied.
//  doubtful      it was not determined and not for want of marks alone: the path refuses.
enum class PaperShiftState {measured,not_measured,doubtful};
struct PaperShift {
    PaperShiftState state{PaperShiftState::not_measured};
    content_registration::PoseParameters pose;
    std::string reason;   // not_measured: the estimate's first reason code; doubtful: the reason that is not a lack of marks
};
// The state of a shift from an estimate (a pure function of the estimate's coarse shift, its reasons and its counts; the lack of marks is told by AssessEvidenceShortage).
[[nodiscard]] PaperShift PaperShiftOf(const content_registration::RegistrationResult& estimate,const content_registration::RegistrationLimits& limits);
// The shift of the paper's content against the mat path's own two matrices (`matrices`, the stage's): the estimator of R2's settings (six degrees, no paper surface,
// base pose 0, the active revision's ranges, limits, geometry and seam column) is run once on the pair of originals over the active revision's range drawn with
// those two matrices, and its coarse shift is read. Needs both originals. Reads nothing else and writes nothing.
[[nodiscard]] PaperShift MeasurePaperShift(const Inputs& inputs,const std::array<render::Matrix3,2>& matrices);

// What the mat path measured and how far it went. A step that was not reached is "not looked at": its flag is false and its numbers are 0.
struct MatReport {
    mat::Result stage;                          // the stage's whole result (its numbers are there also when it refused)
    std::array<render::Matrix3,2> before;       // CurrentMatricesOf
    std::vector<mat::Finding> findings;         // every refusal of the mat path, with its camera: the stage's, then the bottom cut's, then the right edge's
    // What was past a line and did not end the run (Inputs::mat_line_policy): the tilt's findings with their camera (tilt_exceeded, tilt_boundary),
    // then bottom_cut_exceeded, then right_edge_exceeded. The numbers are where they always are (the stage, bottom_cut_mm, right_edge). The job
    // offers a candidate of such a run with one warning for each. Empty under MatLinePolicy::stop.
    std::vector<mat::Finding> over_line;
    bool range_looked{},bottom_cut_looked{},profile_looked{},creation_looked{},right_edge_looked{};
    // The bottom edge of the root revision's raster less that of the new raster, mm (what is given up at the bottom since the first calibration); 0 when
    // the new raster ends below the root's.
    double bottom_cut_mm{};
    std::int64_t root_bottom_um{};
    // How many rows the move of each camera's end on the seam column allowed to give up (A, B), and how many were given up. Diagnostics: no line reads them.
    bool has_allowed_rows{};
    std::array<long long,2> allowed_top{},allowed_bottom{};
    long long given_up_top{},given_up_bottom{};
    // The range was asked to be decided anew from what the two cameras see (Inputs::raster_anew), whether or not that gave one (#470).
    bool range_anew{};
    // What that range was cut out of (Inputs::raster_anew_base of the run). Read with range_anew only.
    AnewBase range_anew_base{AnewBase::cameras};
    // With a range decided anew: the rows that both cameras see at the calibration, for the log (how much of them the range leaves out at the
    // top and at the bottom is told from these and the candidate's raster). No line reads them.
    std::optional<RangeAnewSeen> range_anew_seen;
    // With Inputs::raster_anew_keeps_rows and a range decided anew: EdgesGivenUpMm of that range against the range that follows the active
    // revision, within the active revision's range. 0 when the following range cannot be made, and when the flag is not set.
    double range_anew_gives_up_mm{};
    mat::RightEdgeResult right_edge;
    std::optional<PaperShift> paper_shift;      // what ProposeFromMat was given (the paper's shift of camera 1), and with it what was done
    // The paper's shift was past its line or doubtful (the mat stage's code of it): it was left out of camera 1's matrix, which stays the one that the
    // grid of the mat gave, and the candidate is made all the same (#470). The job offers such a candidate with a warning. Empty: the shift was
    // inside its line and applied, was not measured, or was not given.
    std::optional<mat::Refusal> paper_shift_left_out;
    // Set by ProposeRecalibrationFromMat when the paper's shift measured against the numbering that R1's pose gave was whole cells of the grid (the
    // grid repeats every cell, so a numbering that is whole cells off shows there and nowhere else): the cells, along the grid's two axes, that the
    // numbering was moved by, after which the paper's shift was measured again and was under half a cell on both axes (#470). The job offers the
    // candidate with a warning. Empty: the numbering is the one that R1's pose gave.
    std::optional<std::array<int,2>> numbering_moved_cells;
};

// What the screen is told about one line. The first value is the default, so that a line that nothing filled says nothing about the measurement.
// `not_looked`: the step that measures the line did not run (an earlier step refused), so the line is neither inside nor over. `unmeasurable`: the step
// ran and could not give a value (too few nodes, or a measurement error over its own line). The other three are the comparison with the line.
enum class MatLineShown { not_looked, unmeasurable, inside, boundary, exceeded };

// What the screen shows of the stop lines of the mat path: the values of the lines come from mat::kRecalibrationStopLines, and what was measured against each.
// The numbers of a line that was not looked at are 0.
struct MatLines {
    mat::StopLines lines{};
    std::array<double,2> tilt_deg{},tilt_uncertainty_deg{};
    std::array<MatLineShown,2> tilt_state{};
    double bottom_cut_mm{};
    MatLineShown bottom_cut_state{};
    double right_edge_mm{},right_edge_error_mm{};
    MatLineShown right_edge_state{};
};

// The new output raster: the active revision's, with the right edge moved by the amount that B's cover moved (follow_camera_b), or
// the same (keep). With follow_camera_b the top and the bottom edges move inwards, never outwards, past the rows in which B no longer
// covers the columns that the seam can reach over the creation check's range (B moved up or down), and by no more than B's upper and lower
// ends on the seam column moved; the right edge then follows B's right side over the rows that are kept (B's turned upper or lower side
// does not decide it). When the creation check's own conditions hold on the raster with the right edge moved alone, that raster is
// returned as it is. `seam` says where the seam column of the new raster is taken to be; it has no default, so that every caller names
// the seam placement it uses for the rows it gives up. `parent` is the active revision's binding.
// Throws RecalibrationRefused (raster_too_large, range_collapsed, band_uncovered) as documented at Refusal.
[[nodiscard]] render::OutputRaster ProposeRaster(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,
    const content_registration::PoseParameters& p_hat,RasterPlacement placement,SeamPlacement seam);

// A candidate revision that passed the creation check, with the new profile it names. Nothing here is written anywhere.
struct Candidate {
    std::string profile_bytes,profile_name;
    FixedCompositeConditionV3 condition;
    std::string text,sha256;                    // the revision file as it would be written (Format + newline) and its SHA-256
    FixedCompositeProfileBinding binding;       // the new profile, bound to the candidate
    CreationCheckDetailsV3 check;
};

// What the screen shows (the drawing's frame; sizes in mm and degrees). Filled as far as it can be, also for a refusal.
struct Display {
    // B's move against the active revision's placement (p-hat - the active base pose), as the drawing shows it (right, left, up, down).
    bool has_motion{};
    OutputFrameDisplay motion;
    content_registration::PoseDisplay pose;
    // The same for the start pose of the wide search (R1), which says nothing about the tilt or the height. Filled as soon as R1 has
    // found a pose, so that a refusal after it can still show where the wide search saw B.
    bool has_start_motion{};
    OutputFrameDisplay start_motion;
    // True when the active revision's hand adjustment is beyond the envelope (pose_outside_envelope): the raster and the motion above are
    // measured from the profile's own placement (pose 0), not from that base pose.
    bool previous_outside_envelope{};
    // The narrowest overlap of A and B over the rows of the new raster (mm), and where.
    bool has_overlap{};
    double narrowest_overlap_mm{};
    std::uint32_t narrowest_overlap_row{};
    // The seam: column and place on the drawing (the middle of the column, document x in mm), before and after.
    std::uint32_t seam_column_previous{},seam_column_new{};
    double seam_x_previous_mm{},seam_x_new_mm{};
    // The raster, before and after: width and height in pixels, and the region's left and right edge in mm.
    // `has_new` is true when the whole "after" side (seam, raster) is filled. A refusal can leave it half filled (the width and the right
    // edge are known before the sheet check); the "after" values must not be shown then.
    bool has_new{};
    std::uint32_t width_previous_px{},height_previous_px{},width_new_px{},height_new_px{};
    double right_previous_mm{},right_new_mm{};
    // How much of the raster that follows the cameras was given up to keep it inside the sheet of the profile, at the right and at the bottom
    // edge (mm; zero when nothing was). Filled as soon as the raster is decided, like the width and the right edge.
    double sheet_cut_right_mm{},sheet_cut_bottom_mm{};
    // The top and bottom edge of the raster on the drawing, before and after (mm).
    double top_previous_mm{},bottom_previous_mm{},top_new_mm{},bottom_new_mm{};
    // How near the seam is to the edges of the photographs (the nearest over the rows), in camera pixels and as a share of the
    // width: A's right edge and B's left edge. A seam near an edge is where the calibrated lens model is least known.
    bool has_edge_distance{};
    double edge_distance_a_px{},edge_distance_b_px{};
    double edge_share_a{},edge_share_b{};
    // Set when the target camera does not see every row of the raster (Refusal::band_uncovered): the rows at the top and at the bottom of
    // the raster in which A and B do not both have a sample, counted from the edge inwards until the first row that has one. `all_rows`
    // when no row has one. `at_estimate` is false for the start pose of the wide search, true for the estimate of the fine stage.
    struct TargetCoverShortfall {
        bool present{},at_estimate{},all_rows{};
        std::uint32_t rows_top{},rows_bottom{};
        double top_mm{},bottom_mm{};
    };
    TargetCoverShortfall target_cover_shortfall;
    // The mat path: the numbers of each camera (mat::CameraNumbers) and the stop lines with what was measured against them. `has_mat` is false for the path of one camera.
    bool has_mat{};
    std::array<mat::CameraNumbers,2> mat_camera;
    MatLines mat_lines;
};

// The estimator on the new profile (the capture path's settings from the candidate), and where it leaves the seam.
struct Verification {
    bool performed{};
    content_registration::RegistrationState state{content_registration::RegistrationState::undetermined};
    std::vector<std::string> reasons;
    // The counted points of the last fit and the inliers among them (the estimate's diagnostics). Only the report's writer reads these two
    // fields; the classification (content_registration::AssessEvidenceShortage, with the reasons, to tell "too few marks" from "does not
    // fit") reads the same two counts in `evidence` below. 0 when no fit ran.
    std::uint32_t inliers{},points{};
    // The same two counts and the other counts AssessEvidenceShortage reads, copied from the estimate's diagnostics. When no estimate
    // ran they keep the defaults of EvidenceCounts, which mean "not carried" and are read as a doubt.
    content_registration::EvidenceCounts evidence;
    content_registration::PoseParameters pose;       // p-hat' (pose 0 is a perfect profile)
    content_registration::SurfacePlane surface;
    // The largest displacement over the rows of the seam column that the estimate (pose and, when estimated, the paper plane)
    // would apply on top of the new profile, and the same for the pose alone. Output pixels.
    double seam_displacement_px{},seam_displacement_pose_only_px{};
    double limit_px{};                               // registration.limits.convergencePx of the candidate
    bool passed{};
    // The estimator's account of how the check's estimate ended, copied from its diagnostics (the defaults when no estimate ran). They explain
    // a check that did not verify; no decision reads them and they are not part of a candidate. The number of outer iterations is in `evidence`.
    bool converged{};
    double last_change_px{};                         // the change of the pose's displacement along the seam column in the last outer iteration
    std::vector<double> change_history_px;           // the same for every outer iteration (one shorter than the iterations when the fit stopped early)
    content_registration::RegistrationDiagnostics::SecondStart second_start{content_registration::RegistrationDiagnostics::SecondStart::not_run};
    double second_start_difference_px{};             // how far apart the two starts ended
    content_registration::FitWindow fit_window;
};

struct Proposal {
    bool ready{};                           // every check passed; only then may anything be written
    std::vector<Refusal> refusals;
    // The lower-level reason of a refusal, when it has one (a code, never a sentence or a path): no_overlap the reason of the wide search
    // (WideStart::reason); band_uncovered top, bottom, top-and-bottom, all-rows or no-common-column; range_collapsed no-width. The first
    // reason given for a refusal stays.
    std::map<Refusal,std::string> refusal_reason;
    std::string detail;                     // English, for the log; no path
    bool wide_performed{};                  // R1 ran (`wide` says what it found)
    WideStart wide;
    // The raster that the fine stage (R2) ran on; set only when the fine stage was started.
    std::optional<render::OutputRaster> fine_raster;
    content_registration::RegistrationResult estimate;   // R2
    bool has_pose{};
    content_registration::PoseParameters pose;           // p-hat of R2 against the active revision's profile
    ProfileFit fit;
    std::string estimate_record_text,estimate_record_sha256;   // a0.pair-recalibration-estimate.v1; the revision's reportSha256
    std::optional<Candidate> candidate;     // set only when the creation check passed
    Verification verification;
    Display display;
    std::optional<MatReport> mat;           // set by ProposeFromMat only
    // Set by ProposeRecalibrationFromMat when a run of the path with the range decided anew left no candidate and this proposal is the one of
    // a later run (the range decided anew from the narrower base, AnewBase::right_in_sheet, or the active revision's range): the code of the
    // refusal that ended each run before it, joined by '|' (no sentence, no path). Empty otherwise.
    // The other way round as well: when the range that follows the revision before could not be made and the range was then decided anew as
    // the last stage, it begins with "follow:" and the code of the refusal that ended the run with the revision's range.
    // "rows": the range decided anew gave a candidate, and the run that follows the revision answers because the anew range gave up more of the
    // revision's range than the tolerance (Inputs::raster_anew_keeps_rows).
    // And when the search left no candidate and this proposal is one of a run past the bottom cut or the right edge line that was run once more
    // with the lines offered (MatLinePolicy::offer): "lines:" and the code of the refusal that the search ended on.
    std::string range_anew_fallback;
    // Below 1 when ProposeRecalibrationFromMat had to hold the registration's ranges to that share of themselves for the range of the output
    // and the creation check to hold (Inputs::alignment_range_share): the covers of the two cameras overlap by too little for the seam to stay
    // inside the overlap wherever the right camera may be in its whole range. The job offers such a candidate with a warning.
    double alignment_range_share{1.0};
    // Set by JudgeMatCheck: the candidate is kept although the check of the new profile did not pass in a way that used to drop it (the check
    // was doubtful or found the pose out of range, or it could not be made for want of marks while the paper's shift confirms nothing
    // either). ProposeRecalibrationFromMat takes a candidate without this mark from a later run of the path before one with it (#470), so that a
    // calibration that gave a checked candidate from a later run still gives that one.
    bool kept_despite_check{};
};
// How many cells of the grid the numbering may be moved by on the paper's word (MatReport::numbering_moved_cells), on each axis.
inline constexpr int kMatNumberingMoveMostCells=12;
// The spread between the three ways of getting the tilt from the grid of the mat (MatGridReading::method_spread_deg): up to the first the reading
// is as usual (the line of the tilt display); up to the second the calibration still takes the reading (ReadMatGrid), and the job offers its
// candidate with a warning.
inline constexpr double kMatGridMethodSpreadUsualDeg=0.3;
inline constexpr double kMatGridMethodSpreadLimitDeg=1.0;
// The rms distance of the grid's points to the fitted lattice lines, in the camera's pixels (MatGridReading::fit.rms_px), in the same two steps:
// as usual up to the first, still read for a calibration up to the second (below what the reading's final gate lets through), with a warning.
inline constexpr double kMatGridFitRmsUsualPx=0.8;
inline constexpr double kMatGridFitRmsLimitPx=1.2;
// The shares that ProposeRecalibrationFromMat tries, in this order, when the ranges whole leave no candidate for the range or the creation check.
inline constexpr std::array<double,5> kNarrowedAlignmentShares{0.7,0.5,0.35,0.25,0.15};
// A candidate of a narrowed share whose range holds at least this part of the rows that both cameras see is taken without trying a smaller share.
inline constexpr double kNarrowedShareRowsEnough=0.9;

// The choice among the shares of the registration's ranges on the mat path, apart from the path itself (ProposeRecalibrationFromMat gives it
// its own runs; a test gives it runs that are told what to answer). `asked_share` is Inputs::alignment_range_share: below 1 it is the only
// share tried. With 1 the ranges whole are tried, and when that ends on the range of the output or on the creation check, the shares of
// kNarrowedAlignmentShares in turn; the candidate of such a share carries the share (Proposal::alignment_range_share). The answer of a share
// that the caller asked for is given as the run gave it (the share is not written into it).
struct ShareRuns {
    // The path at a share of the ranges (1: whole).
    std::function<Proposal(double share)> run;
    // Whether a run inside the last call of `run` ended on the range of the output or on the creation check.
    std::function<bool()> ended_on_the_ranges;
    // Whether the numbering has been moved by the paper's content so far (FindNumberingByPaper).
    std::function<bool()> numbering_moved;
    // Whether a stop was asked for.
    std::function<bool()> stop_asked;
};
[[nodiscard]] Proposal ChooseAmongShares(const ShareRuns& runs,double asked_share);

// The runs of the mat path for one share of the registration's ranges, as ChooseAmongRanges asks for them.
struct RangeRuns {
    // The rest of the path with the range decided as `run` says (raster_anew, raster_anew_base); everything else of `run` is the caller's.
    std::function<Proposal(const Inputs& run)> run;
    // Whether a stop was asked for.
    std::function<bool()> stop_asked;
};
// How the range of the output is decided for one share (`held`: the caller's inputs with that share).
//  - Not asked anew (`held.raster_anew` false): the range that follows the revision. When that run ends on the range itself and the rules are the
//    calibration's own, the range is decided anew as the last stage, from the two bases in turn (range_anew_fallback begins with "follow:").
//  - Asked anew: from `held.raster_anew_base`; when that leaves no checked candidate, from the narrower base (only after AnewBase::cameras),
//    and then the range that follows the revision. A checked candidate answers at once; one that is held back after its check
//    (Proposal::kept_despite_check) answers only when no later run gives a checked one.
//  - Asked anew with `held.raster_anew_keeps_rows`: a checked candidate of a range decided anew whose MatReport::range_anew_gives_up_mm is over
//    kRangeAnewGivesUpToleranceMm does not answer at once: the run that follows the revision is asked, and answers ("rows") when it is checked
//    and the anew candidate's range gives up more than the tolerance against its range (EdgesGivenUpMm within `held.active`'s range). Two
//    candidates that are both held back are compared the same way. Without the flag the runs are those of the two cases above.
[[nodiscard]] Proposal ChooseAmongRanges(const RangeRuns& runs,const Inputs& held);

// A run of the mat path inside ProposeRecalibrationFromMat's search that ended on the bottom cut or on the right edge line while those lines
// still ended a run: the share of the registration's ranges, how the range was decided, and its base (read with `raster_anew` only).
struct LineRun {
    double share{1.0};
    bool raster_anew{};
    AnewBase base{AnewBase::cameras};
};
struct LineRuns {
    // The run once more, with the lines offered (MatLinePolicy::offer).
    std::function<Proposal(const LineRun&)> run;
    // Whether a stop was asked for.
    std::function<bool()> stop_asked;
};
// The choice among the runs that ended on a line, made only when the search left no candidate (MatLinePolicy::offer): each is run once more,
// the largest share first and, within a share, in the order given. Within one share a checked candidate goes before one that is held back
// after its check (Proposal::kept_despite_check); the first share that gives a candidate answers, and no smaller share is run after it. A
// run that was stopped is the answer at once. Empty: no run gave a candidate. The answer carries its share (Proposal::alignment_range_share).
[[nodiscard]] std::optional<Proposal> ChooseAmongLineRuns(std::vector<LineRun> ended,const LineRuns& runs);

// The lower-level reason of a refusal (see Proposal::refusal_reason), or empty.
[[nodiscard]] inline std::string RefusalReasonOf(const Proposal& proposal,Refusal refusal){
    const auto found=proposal.refusal_reason.find(refusal);
    return found==proposal.refusal_reason.end()?std::string{}:found->second;
}

// R1 to R4 and the verification. Reads no file and writes none; the images are not modified. Throws std::invalid_argument for a
// programming error (missing images or hash, an invalid pair identity, a profile that the active revision does not name) and
// passes std::bad_alloc on; every other failure is a refusal in the proposal (`ready` false). `stop` of the control ends the work
// early with Refusal::stopped. It is asked between the stages and inside the estimator, not inside the wide search or the creation check
// (a stop is seen when they end, so it is late by at most the length of that stage); the path of the mat and the path from one pair both
// take it so.
[[nodiscard]] Proposal ProposeRecalibration(const Inputs& inputs);

// R3 and R4 for a pose that is already known (the pieces after the estimate; no images, no estimator): the new profile from
// p_hat, the raster and the seam, the candidate revision and the creation check, and the Display. `estimate_record_text` is the
// record that the revision's reportSha256 is the hash of. On a refusal the proposal has the reason and the Display as far as it was
// made, and no candidate.
[[nodiscard]] Proposal ProposeFromPose(const Inputs& inputs,const content_registration::PoseParameters& p_hat,const ProfileFit& fit,
    std::string estimate_record_text);

// The estimator on the candidate's profile the way a capture runs it (six degrees, or eight with the condition's paper range, base
// pose 0, the condition's ranges, limits, geometry and the caller's design), and the displacement it would still apply at the seam.
[[nodiscard]] Verification VerifyCandidate(const Inputs& inputs,const Candidate& candidate);

// R5, the thin step: the candidate as the in-memory selection that the pair composite takes (the same value
// SelectFixedComposite returns for a revision read from the settings folder), so that a sample can be composed before anything is
// written.
[[nodiscard]] FixedCompositeSelection SelectionOfCandidate(const Candidate& candidate);

// The raster for two cameras that both have a new matrix (the mat path), the same decisions as ProposeRaster takes for camera B alone: the left edge and the DPI
// of the active revision are kept, the right edge follows the right side of B's cover, and the top and the bottom edges move inwards, never outwards, past
// the rows that B or A no longer sees, by no more than the larger of what A's and what B's end on the seam column moved. `camera_a_after` and `camera_b_after` are
// the profile's cameras with the new matrices; "before" is CurrentMatricesOf. When A does not see the left edge on every row that is kept it throws
// RecalibrationRefused (creation_check_failed, sub reason "left-edge-uncovered") and nothing is given up for it. Otherwise it throws as ProposeRaster does.
[[nodiscard]] render::OutputRaster ProposeRasterForCameras(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,
    const render::CameraProjection& camera_a_after,const render::CameraProjection& camera_b_after,RasterPlacement placement,SeamPlacement seam);

// How far a range decided anew may end inside the range that follows the active revision, at any edge and within the active revision's range,
// before the following run is asked as well (Inputs::raster_anew_keeps_rows). A provisional value.
inline constexpr double kRangeAnewGivesUpToleranceMm=5.0;
// How much of `within` the range `range` gives up against the range `than`: the largest, over the four edges, of how far `range`'s edge lies
// inside `than`'s edge, both held to `within` first (mm; 0 when no edge of `range` lies inside). What either range holds outside `within` does
// not count: the question is what a calibration loses of the range that it had.
[[nodiscard]] double EdgesGivenUpMm(const render::DocumentRegionUm& range,const render::DocumentRegionUm& than,const render::DocumentRegionUm& within);
// The placement rules under which a range can be decided anew at all: the calibration's own (follow_camera_b, band_center).
[[nodiscard]] inline bool RasterMayBeDecidedAnew(RasterPlacement raster,SeamPlacement seam){
    return raster==RasterPlacement::follow_camera_b && seam==SeamPlacement::band_center;
}
// Whether the range is decided anew from what the two cameras see instead of following the revision's rows (#470): the calibration's own
// placement rules (follow_camera_b, band_center) and a camera that is turned by an odd number of quarter turns, in `placement` or against the
// revision on disk (`of_revision`). A turned camera sees a range of another shape, which the rows of the revision before cannot follow: they only
// give rows up. In every other placement the calibration decides the range anew as well, held against the range that follows the revision
// (Inputs::raster_anew_keeps_rows); the rules keep and keep_previous keep today's range.
[[nodiscard]] inline bool RasterIsDecidedAnew(const RigPlacement& placement,const RigPlacement& of_revision,RasterPlacement raster,SeamPlacement seam){
    if(!RasterMayBeDecidedAnew(raster,seam))return false;
    for(const RigSide side:{RigSide::left,RigSide::right})
        if(TurnsAt(placement,side).Odd() || (TurnsAt(placement,side)-TurnsAt(of_revision,side)).Odd())return true;
    return false;
}
// How far inside the left camera's first seen column the left edge of a range decided anew is put. A provisional value (the same as
// kProvisionalLeftMarginMm of rig_placement.hpp).
inline constexpr double kRasterAnewLeftMarginMm=5.0;
// The range decided anew for two cameras (the left one, the reference, first): the largest rectangle of what the two cameras see of the
// document plane (on the sheet or beyond its edges, by one sheet at most; with AnewBase::right_in_sheet not beyond the sheet's right edge), at
// the active revision's DPI, that both cameras cover the way the creation check asks. A camera "sees" a point when its pixel lies
// kRasterAnewSensorEdgePx inside every side of the sensor. The rows are those over which the two covers share a band wide
// enough for the seam; the left edge is where the left camera's cover begins on its worst row plus `left_margin_mm` (the edge of the base
// itself only where the base was cut at one sheet beyond the sheet); the right edge is where the right camera's cover ends over its pose range; the top and the bottom are the rows on
// which the seam columns and the last column stay covered over the range. The result is returned only when the creation check itself
// (MakeFixedCompositeCreationCheckV3 with `layer_two`) holds for it with the two cameras, the middle of its band as the seam and a zero base pose;
// otherwise nullopt, and so for every failure on the way (no overlap, a mapping that cannot be made, a raster that is not valid, a base of
// more pixels than one image may hold). The range may begin above the sheet's top edge or left of its left edge: its region then has negative
// coordinates. `active` gives the DPI, the ranges and the registration; its seam is not read, and its raster only for the lift's cap.
// `seen`, when given, is set whenever the two covers share a band on some row (also when no range is returned). Does not throw for bad input.
[[nodiscard]] std::optional<render::OutputRaster> ProposeRasterAnewForCameras(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent,
    std::string_view profile_bytes,const render::CameraProjection& camera_a,const render::CameraProjection& camera_b,double left_margin_mm,
    const std::optional<LayerTwoStrainDesignV3>& layer_two,AnewBase base=AnewBase::cameras,RangeAnewSeen* seen=nullptr);
// Whether `raster` stays inside the sheet of the profile, or inside `parent` at an edge where that one already lies beyond the sheet (a
// revision whose range was decided anew). The range of a condition that is not decided anew is held to this (#470): such a range was never
// beyond the sheet before, and is not now. False also for a profile that cannot be read.
[[nodiscard]] bool RasterWithinSheetOrParent(const render::OutputRaster& raster,const render::OutputRaster& parent,std::string_view profile_bytes);

// R1 for two cameras given by themselves (the left one, the reference, first), without a condition: the pictures are stored in each body's
// own order, turned upright by the placement's counts, matched over the whole range of overlaps, and the pose is the rigid shift of the right
// camera that carries its document points onto the left camera's. Only MakeProvisionalConditionFromDrawing calls it: it makes a provisional
// condition again from the photographs of the drawing when the cameras carried from the revision in force leave a gap between their covers.
// The prior is the middle of the two cameras' document points of the pictures' centres, projected into each camera, turned upright and
// differenced, then moved to the nearest prior the estimator takes. Two covers that are far apart still give a prior; the real overlap is found
// by the search over the whole range of overlaps (overlap_similarity.cpp), and a search that finds none ends with its own reason.
// Throws std::invalid_argument for a programming error (an empty or incomplete picture, two sizes).
[[nodiscard]] WideStart EstimateWideStartOfCameras(const render::BgrImage& left,const render::BgrImage& right,const RigPlacement& placement,
    const render::CameraProjection& left_camera,const render::CameraProjection& right_camera);

// The camera moved by the pose, the matrix made as the stages make it (PoseModel::CameraHomography, not normalised).
[[nodiscard]] render::CameraProjection CameraMovedBy(const render::CameraProjection& camera,const content_registration::PoseParameters& pose);

// The raster with its left edge pulled in until `camera_a` sees every row from the first column on, or the raster itself when it already
// does (removed_columns 0, no margin added). A pull-in adds margin_mm to the column where the camera's cover begins on its worst row, rounded
// up to a whole pixel. The right edge, the top, the bottom and the DPI stay: the raster is only narrowed. nullopt when a row has no cover at all,
// when nothing would be left, or when the narrowed raster is not a valid raster.
struct LeftEdgeSeen {
    render::OutputRaster raster;
    std::uint32_t removed_columns{};
};
[[nodiscard]] std::optional<LeftEdgeSeen> RasterSeenFromTheLeftBy(const render::OutputRaster& raster,const render::CameraProjection& camera_a,double margin_mm);

// One camera's reading of the mat photograph, in plain numbers, as the caller's grid measurement reports it. This header does not include the grid
// measurement parts and they do not include this one: whoever measures fills this in. `measured` false: the measurement refused, `refusal` is its own code
// (ASCII) and no other number is meant. A reading that was refused is never turned into stage inputs.
struct MatGridReading {
    bool measured{};
    std::string refusal;                          // empty when measured
    mat::Mat3 lattice_to_plane{};                 // grid cells (the integer lattice, one cell per step) to the undistorted normalised plane, row-major
    std::array<double,3> tilt_deg_by_method{};    // the lattice fit, the line intersections, the vanishing points
    double tilt_deg{};                            // the reported tilt (the lattice fit's)
    double method_spread_deg{};                   // the largest vector distance between the three
    ProfileFit fit;                               // the used points' distance to their lattice lines, in this camera's pixels (rms, largest, count)
    double visible_fraction{};                    // the share of the picture that holds grid points
    std::array<unsigned,2> lines{};               // lines with enough points, per family
    double settle_step_px{};                      // how far the last step of the lattice fit moved the lines
    std::vector<mat::IntersectionNode> nodes;     // the intersections the second method used (own indices, undistorted normalised point)
};

// What the mat path needs besides the active revision.
struct MatCandidateInputs {
    // The stage's input. The intrinsics, the picture's size and `current_document_to_image` of both cameras are written by ProposeFromMat from the active
    // revision's profile and CurrentMatricesOf, so that the stage, the raster and the screen read the same "before"; the grid reading, the band, the samples,
    // the nominal cell and the numbering (when it is given) are the caller's.
    mat::Inputs stage;
    // The bottom edge (micrometres) of the raster of the root of the revision chain, the revision that has no parent. The caller walks the chain.
    std::int64_t root_bottom_um{};
    // The grid intersections of the two photographs that the right edge is measured on, as the grid measurement reports them (the camera's own indices and the
    // undistorted normalised point). Without enough of them the right edge cannot be measured and the path refuses.
    std::array<std::vector<mat::IntersectionNode>,2> intersections;
    // The grid fit's residual in each camera's pixels.
    std::array<ProfileFit,2> fit;
    // `stage.choice` was taken from the paper's content (PaperNumberingOf): the stage then also judges its turn against the current calibration's own search
    // (mat::JudgePaperTurn), and refuses with mat-turn-undecided or mat-turn-differs. A choice that is given without this is taken as it is (the stage's tests do).
    bool choice_from_paper{};
    // The SHA-256 of the two photographs on the mat alone (CAM-A, CAM-B) that the grid was read from: the new profile names them as its inputs. Both empty: the
    // pair's own (Inputs::original_a_sha256 and original_b_sha256).
    std::array<std::string,2> original_sha256;
    // The paper's shift of camera B. Absent: the matrices are the stage's. Measured: it is judged against its line (mat-paper-shift-over-line), and B's matrix is
    // PoseModel(the stage's B).CameraHomography(its translations) before anything reads the matrices (the range, the profile, the right edge). Not measured: nothing
    // is applied (and the candidate needs a verified check of the new profile). Doubtful: the path refuses (mat-paper-shift-doubtful).
    std::optional<PaperShift> paper_shift;
};
// The inputs that the two readings decide: each camera's `lattice_to_plane` and `method_spread_deg` (of `stage`), the intersections and the fit. Everything
// else (the rest of the stage's inputs, `root_bottom_um`) is left at its default for the caller to fill. Throws std::invalid_argument when a reading was
// refused (a reading that was not measured carries no number to use).
[[nodiscard]] MatCandidateInputs MatInputsFromReadings(const std::array<MatGridReading,2>& readings);
// The candidate of the mat path. The steps, in this order, stop at the first that refuses (the later ones are "not looked at" in `Proposal::mat`): the mat stage,
// the raster, the bottom cut against its line, the new profile, the seam and the creation check, and the right edge against its line. A refusal of the mat stage,
// the bottom cut or the right edge is Refusal::mat_refused with the code of the mat stage's refusal as its lower-level reason; no candidate is made unless all
// of them pass. Like ProposeFromPose it does not run the estimator on the new profile, so `ready` stays false; `estimate_record_text` is the record that the
// revision's reportSha256 is the hash of. Throws std::invalid_argument for a programming error (a profile the revision does not name, an invalid pair identity).
// With Inputs::raster_anew the range of step 2 is ProposeRasterAnewForCameras's (a range that cannot be decided is creation_check_failed with the reason
// "range-anew"), and the bottom cut is never below 0: a root raster that ends above the new range gives nothing up.
[[nodiscard]] Proposal ProposeFromMat(const Inputs& inputs,const MatCandidateInputs& mat_inputs,std::string estimate_record_text);

// The samples that the mat stage reads from the active revision's range: the band of the drawing over which both cameras see the mat (5 x 5 points, 10 mm apart,
// centred on the middle of the seam column, SurfaceOriginMm), which decides the numbering and the fixed point; and the frame's samples (the range's 10 mm grid, the
// points left of the seam column's middle taken for camera 0 and the others for camera 1, each kept when the active revision's own matrix of that camera draws it
// inside the picture). The nominal cell is not given (0): no decision reads it.
struct MatSamples {
    std::vector<mat::Point> numbering_band;
    std::vector<mat::DocumentSample> frame_samples;
};
[[nodiscard]] MatSamples MatSamplesOf(const FixedCompositeConditionV3& active,const FixedCompositeProfileBinding& parent);

// The numbering of camera B's grid from the paper's content: the stage's inputs as ProposeFromMat makes them (intrinsics, sizes and the matrices before from the active
// revision), with camera B's matrix before replaced by the pose that R1 found (PoseModel(the profile's B).CameraHomography(wide_pose); the pose is against the profile,
// as WideStart's), and the search run without a given choice, judged as the stage judges a numbering it finds. The numbers of the grid readings, the band and the samples
// are `mat_inputs`'. Reads no image. Decided: candidates[0].choice is the numbering to put in `mat_inputs.stage.choice`.
[[nodiscard]] mat::NumberingResult PaperNumberingOf(const Inputs& inputs,const MatCandidateInputs& mat_inputs,const content_registration::PoseParameters& wide_pose);

// The whole of the mat path from the two readings of the mat photographs (`mat_original_sha256`: their SHA-256, which the new profile names as its inputs) and the
// pair with the drawing (`inputs.camera_a` and `camera_b`; the paper's content is in them): R1 on the pair, the numbering from R1's pose (PaperNumberingOf), the mat
// path, the paper's shift measured on its matrices (MeasurePaperShift), the mat path again with the shift, and then the check of the new profile that the path of one camera
// makes (VerifyCandidate). `root_bottom_um` is the bottom edge of the root revision's raster. `ready` is true when the check came out verified and within its line.
// A check that could not be made for want of marks alone keeps the candidate and has the refusal reestimate_not_verified (the caller offers it as unchecked) when the
// paper's shift was measured; when it was not measured either, nothing confirms the numbering and the refusal is mat_refused with mat-paper-shift-not-measured and no
// candidate. Every other refusal has no candidate. A reading that was refused, or a SHA-256 that is not 64 lower-case hex digits, is the caller's mistake (std::invalid_argument).
// The estimate record of the candidate (kMatEstimateRecordSchema) holds what is known before the candidate is made: the grid evidence of both cameras, R1, the numbering
// from the current calibration alone and from the paper (four candidates each), the shape and the frame, and the paper's shift (value, state, rotation).
inline constexpr std::string_view kMatEstimateRecordSchema="a0.pair-recalibration-estimate-mat.v1";
// What the check of the new profile (proposal.verification, already made) does to a proposal of the mat path: verified within its line is `ready`; verified but over its
// line is reestimate_displacement; every other way not to be verified is reestimate_not_verified. The candidate stays in all of them (#468, #470): whether it is
// offered is the job's decision. A candidate that the rule before #470 dropped is marked (Proposal::kept_despite_check): the check was not verified for another
// reason than a want of marks, or for want of marks while `shift` (the paper's shift that the proposal was made with) was not measured or was left out.
// `limits` are the condition's registration limits.
void JudgeMatCheck(Proposal& proposal,const PaperShift& shift,const content_registration::RegistrationLimits& limits);
// The numbering that the paper's content agrees with (#470). The grid of the mat repeats every cell, so the numbering that R1's pose gave can be whole
// cells off, and the paper's shift is where that shows: a shift of whole cells. `shift` is the paper's shift measured against the matrices of
// `mi.stage.choice`, and `cell_mm` the cell of that stage. When the shift rounds to whole cells on an axis (at most kMatNumberingMoveMostCells), the
// numbering is moved by those cells, each way round (the axes and the signs of the shift in the grid's numbering are not assumed), the mat stage is
// built again and `shift_against` measures the paper's shift against its matrices. The answer is the numbering whose shift is under half a cell on
// both axes, the smallest of them (the first one inside the paper shift's line ends the search). Empty when the shift is not whole cells off, when
// no numbering agrees, or after a stop.
struct NumberingByPaper {
    mat::NumberChoice choice;
    std::array<int,2> moved_cells{};   // what was added to shift_x and shift_y
    PaperShift shift;                  // the paper's shift measured against the matrices of `choice`
};
[[nodiscard]] std::optional<NumberingByPaper> FindNumberingByPaper(const Inputs& inputs,const MatCandidateInputs& mat_inputs,const PaperShift& shift,double cell_mm,
    const std::function<PaperShift(const mat::NumberChoice&,const std::array<render::Matrix3,2>&)>& shift_against);
[[nodiscard]] Proposal ProposeRecalibrationFromMat(const Inputs& inputs,const std::array<MatGridReading,2>& readings,const std::array<std::string,2>& mat_original_sha256,
    std::int64_t root_bottom_um);
}
