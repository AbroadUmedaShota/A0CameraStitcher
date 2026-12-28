#pragma once
#include "a0/m2/document_render.hpp"
#include "a0/m2/experimental/confirmed_position.hpp"
#include "a0/m2/experimental/content_registration.hpp"
#include "a0/m2/experimental/fast_seam_measurer.hpp"
#include "a0/m2/experimental/fixed_composite_profile_common.hpp"
#include "a0/m2/experimental/parallax_correction.hpp"
#include "a0/m2/experimental/photo_correction.hpp"
#include "a0/m2/experimental/registration_gate.hpp"
#include "a0/m2/experimental/registration_mapping.hpp"
#include "a0/m2/experimental/seam_blend.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace a0::m2::experimental {
// What one capture decides about camera B's registration, and what the report v8 records of it (#417,
// docs/design/fixed-composite-registration.md 11.7, 11.9, 11.17, 11.18, 11.22, 11.25; the field names and units are in
// docs/design/fixed-composite-registration-formats.md). Camera, file and clock free. This header declares shapes and the
// entry points only; the bodies are in capture_registration.cpp.
//
// The values here do not depend on the condition file's type: the lines that were used are copied into
// RegistrationLines, so the report and its reader need no condition header.

// ---- Geometry levels (11.18) ----
// G1 pose, surface and layer 2; G2 pose and surface; G3 a uniform shift (surface height and the orthogonal translation) of
// the coarse stage; G4 the fixed composite condition's mapping (the base pose, no surface, no layer 2). A composite is made at
// every level.
// confirmed (#437, report v9): the window's confirmed position (ConfirmedPosition below): its pose and surface, no layer 2.
// It is a candidate only when a position was given for this condition, and then only it and G4 are (never G1 to G3).
// photo-corrected (report v11): the mapping that the estimate on the two originals found (its pose and the plane turned about the seam
// line, no layer 2, the shape of G2), made the capture's mapping because the photo correction found the given position worse (the record's
// photoCorrection says why). Only the report v11 has it.
enum class GeometryLevel {g1,g2,g3,g4,confirmed,photo_corrected};
[[nodiscard]] constexpr std::string_view GeometryLevelCode(GeometryLevel level){
    switch(level){
    case GeometryLevel::g1:return "G1";
    case GeometryLevel::g2:return "G2";
    case GeometryLevel::g3:return "G3";
    case GeometryLevel::g4:return "G4";
    case GeometryLevel::confirmed:return "confirmed";
    case GeometryLevel::photo_corrected:return "photo-corrected";
    }
    return {};
}
[[nodiscard]] constexpr std::optional<GeometryLevel> ParseGeometryLevel(std::string_view text){
    for(const auto l:{GeometryLevel::g1,GeometryLevel::g2,GeometryLevel::g3,GeometryLevel::g4,GeometryLevel::confirmed,GeometryLevel::photo_corrected})
        if(GeometryLevelCode(l)==text)return l;
    return std::nullopt;
}

// ---- The confirmed position (#437 stage 2, docs/DECISIONS.md ADR-0046) ----
// The one position of camera B against camera A that the window's live view is drawn with: the pose and the paper surface (never
// layer 2), where it came from, a counter of its changes and the condition it belongs to. The window gives it to a capture; the
// capture uses it for the composite whatever the estimate on the originals says (that estimate is only measured against it) and records it.
// The estimate itself never sees it: its start, prior and ranges stay the condition's base pose.
enum class ConfirmedPositionSource {fixed_condition,auto_start,auto_button,after_capture,manual};
inline constexpr std::array<std::pair<ConfirmedPositionSource,std::string_view>,5> kConfirmedPositionSourceTexts{{
    {ConfirmedPositionSource::fixed_condition,"fixed-condition"},{ConfirmedPositionSource::auto_start,"auto-start"},
    {ConfirmedPositionSource::auto_button,"auto-button"},{ConfirmedPositionSource::after_capture,"after-capture"},
    {ConfirmedPositionSource::manual,"manual"},
}};
[[nodiscard]] constexpr std::string_view ConfirmedPositionSourceCode(ConfirmedPositionSource source){
    for(const auto& e:kConfirmedPositionSourceTexts)if(e.first==source)return e.second;
    return {};
}
[[nodiscard]] constexpr std::optional<ConfirmedPositionSource> ParseConfirmedPositionSource(std::string_view text){
    for(const auto& e:kConfirmedPositionSourceTexts)if(e.second==text)return e.first;
    return std::nullopt;
}
struct ConfirmedPosition {
    RegisteredMapping mapping;                          // pose and surface; no layer 2
    ConfirmedPositionSource source{ConfirmedPositionSource::fixed_condition};
    std::uint64_t serial{};                             // the window's change counter at the moment of the shot
    std::string condition_sha256;                       // the condition file the position belongs to
    // source manual only: where the position was before the first hand step (never manual), and the sum of what was entered since,
    // in whole counts of the smallest step (HandValuesOf gives the values the report writes).
    std::optional<ConfirmedPositionSource> base_source;
    std::optional<HandCounts> manual_entered;
};
// What a capture says of the position it was given: whether it made the composite (the level is confirmed), and how far apart the
// position and the estimate on the originals are along the seam (SeamDifferencePx; output px) when that estimate was usable (a G1
// or G2 candidate that passed the cheap check), else empty.
struct ConfirmedPositionCheck {
    bool used{};
    std::optional<double> seam_difference_px;
};
// The position is the condition's own (the base pose, no surface), compared by value (-0 and +0 are the same).
[[nodiscard]] bool IsConditionPosition(const ConfirmedPosition& position,const content_registration::PoseParameters& base_pose);
// The mapping the position draws: its pose and surface, no layer 2.
[[nodiscard]] RegisteredMapping ConfirmedMappingOf(const ConfirmedPosition& position);
// Throws std::invalid_argument for a position a report cannot carry: not finite, with layer 2, a condition hash that is not 64 lower-case
// hex digits, a hand step without its base or its amount (or the other way round), a hand sum of 0, or a base that is itself manual.
void ValidateConfirmedPosition(const ConfirmedPosition& position);

// What the coarse stage found when the fit is not trusted and the shift is unique (the G3 candidate, 11.18): the paper height
// h0 that explains the shift along the baseline, and B's translation (B's camera frame, mm, added to p_b) that explains the
// shift across it. The estimator turns the coarse stage's output-pixel shift into these; the level maps them to
// {p_b + (0, 0, 0, tx, ty, 0), (h0, 0, 0), no layer 2}.
struct UniformShift {
    double surface_height_mm{};
    double translation_x_mm{};
    double translation_y_mm{};
};

// The cheap check of 11.23.4 for one candidate mapping: the seam (with half the blend width) lies inside the overlap on every
// row, and every pixel of the output is covered by A or B.
struct MappingCoverCheck {
    bool seam_covered{};
    bool output_covered{};
};
using MappingCoverCheckFunction=std::function<MappingCoverCheck(const RegisteredMapping&)>;

struct RegistrationLines;
struct GeometryLevelInput {
    const content_registration::RegistrationResult* registration{};   // the pose estimate (required)
    const SurfaceEstimate* surface{};                                  // required
    const parallax_correction::ParallaxResult* parallax{};             // null: layer 2 was not tried or is not allowed
    std::optional<UniformShift> coarse_shift;                          // the G3 candidate, when the coarse stage gave one
    content_registration::PoseParameters base_pose;                    // p_b: the pose of G4
    const RegistrationLines* lines{};                                  // the condition's ranges and lines (required; apply_beyond_envelope set)
    std::uint32_t seam_column{};                                       // the condition's seam column (layer 2's w is centred on it)
    MappingCoverCheckFunction cover_check;                             // required
    // #437: the window's confirmed position, when one was given for this condition (the caller leaves it null for a position of another
    // condition). It is never an input of the estimate: p_b stays the start, the prior and the base of the ranges.
    const ConfirmedPosition* confirmed_position{};
    // The seam line's lambda of the calibration (CaptureRegistration::seam_line_lambda): the G1 and G2 mappings apply the estimated plane
    // turned about the seam line by it. Required (and finite) when the estimate is trusted; never a default of 0, which would apply the
    // estimated plane with its slope across the width left out.
    std::optional<double> seam_line_lambda;
};
struct GeometryLevelDecision {
    GeometryLevel level{GeometryLevel::g4};
    // Why the level is below the best one that was tried, in kebab-case codes. Known: seam-outside-overlap-at-level,
    // output-uncovered-at-level (11.18), and surface-rule-failed (report v10: the estimated plane could not be turned about the seam
    // line, so G1 and G2 were not candidates); a new code is added with its writer, reader, text and test in one commit.
    std::vector<std::string> reasons;
    struct Applied {bool pose{},surface{},parallax{};} applied;
    bool beyond_envelope_applied{};
    RegisteredMapping mapping;     // the mapping of the chosen level
    // #437: the pose and surface of the G1 or G2 candidate that passed the cheap check (the estimate "hits": layer 2 left out), whether or not
    // that level was the one chosen (a given position is used instead). Empty when the estimate is not trusted, was not a candidate
    // (beyond its range without applyBeyondEnvelope) or failed the check.
    std::optional<RegisteredMapping> estimate_hit;
};
// Thrown by SelectGeometryLevel when even G4 (the condition's own mapping) fails the cheap check: the condition is broken and no
// composite is made (11.18). SeamCovered() is false when the seam left the overlap, true when an output pixel is not covered.
class GeometryLevelUnavailable : public std::runtime_error {
public:
    GeometryLevelUnavailable(bool seam_covered,const std::string& detail):std::runtime_error(detail),seam_covered_(seam_covered){}
    [[nodiscard]] bool SeamCovered() const noexcept {return seam_covered_;}
private:
    bool seam_covered_;
};
// The one function that chooses the level (11.18). Pure. Candidates from the top: G1 {p-hat, pi-hat, q}, G2 {p-hat, pi-hat},
// G3 {p_b + the coarse translation, (h0, 0, 0)}, G4 {p_b}. An estimate is a candidate when it is trusted (verified or
// out_of_envelope, with an estimate) and, when a component is beyond its range (measured from p_b), apply_beyond_envelope is
// true; layer 2 beyond maxLiftMm likewise. G3 only when the estimate is not trusted. A candidate whose mapping fails
// cover_check (or cannot be built: the check throws std::invalid_argument) is passed over with the reason
// seam-outside-overlap-at-level or output-uncovered-at-level. The plane of G1 and G2 is the estimated plane turned about the seam
// line (content_registration::SurfaceAppliedAcrossWidthOfLambda with seam_line_lambda; the range checks above read the estimated plane):
// when that throws, G1 and G2 are not candidates and the reason is surface-rule-failed (not for a given position, whose G1 and G2
// are only checked). Throws std::invalid_argument for a missing required input (the lambda, when the estimate is trusted) and
// GeometryLevelUnavailable when G4 fails the check.
// With a confirmed position (#437, ADR-0046), whatever its source, the JPEG is made with the position the live view drew: the
// candidates are confirmed {the position}, G4, and the condition's own position (bit for bit) is G4 alone. The G1/G2 candidates are
// only checked, for estimate_hit; they are never the level and their reasons are not the level's. G3 is not a candidate.
// Without a position the candidates are exactly as above.
[[nodiscard]] GeometryLevelDecision SelectGeometryLevel(const GeometryLevelInput& input);

// The applied flags as the report records them: pose for G1 to G3, surface when the mapping's plane is not zero, parallax when
// the mapping has a profile. The reader derives them again from the level and the mapping.
[[nodiscard]] GeometryLevelDecision::Applied AppliedOfLevel(GeometryLevel level,const RegisteredMapping& mapping);

// Layer 2's result as the mapping's profile (registration_mapping.hpp): q at the rows (0 where a row is not applied), the
// baseline, the row spacing and w's a and L from the design. nullopt unless the result is applied, has rows, and its rows are
// evenly spaced by design.row_spacing_px. Pure.
[[nodiscard]] std::optional<ParallaxProfile> ParallaxProfileOf(const parallax_correction::ParallaxResult& parallax,std::uint32_t seam_column);

// ---- The lines a report was judged against (11.17.3, 11.20) ----
// Copied from the condition at capture time and recorded in the report, so a reader derives the warnings again from the
// report alone. Nothing here has a default in code.
struct RegistrationLines {
    content_registration::RegistrationEnvelope envelope;
    std::optional<SurfaceEnvelope> surface_envelope;           // null: no surface is estimated
    std::optional<bool> apply_beyond_envelope;
    std::optional<double> surface_scale_warn_percent;          // the condition carries the field; the owner's value is null (no scale warning)
    std::optional<double> max_lift_mm;                         // null: no paper-lift line, layer 2 is not tried
    double seam_limit_px=std::numeric_limits<double>::quiet_NaN();        // seamGate.limitPx: L
    double seam_guard_band_px=std::numeric_limits<double>::quiet_NaN();   // seamGate.guardBandPx: U
};

// ---- Warnings (11.7, 11.17.2) ----
enum class WarningClass {exceeded,unverified,notice};
[[nodiscard]] constexpr std::string_view WarningClassCode(WarningClass c){
    return c==WarningClass::exceeded?"exceeded":c==WarningClass::unverified?"unverified":c==WarningClass::notice?"notice":std::string_view{};
}

// The 21 codes of 11.17.2 without surface-scale (the owner's decision 10: no warning about the scale of the drawing). A
// code is added with its writer, reader, text and test in one commit.
enum class WarningCode {
    camera_position,camera_rotation,camera_tilt,camera_height,
    surface_height,surface_tilt,
    output_edge_uncovered,
    seam_lift,seam_lift_limit,fold_near_seam,gutter_in_band,
    seam_displacement,seam_dx_unmeasured,seam_unmeasurable,
    placement_unverified,placement_mismatch,
    gate_configuration,gate_not_run,seam_wide_search,
    geometry_level,time_budget,
    // Report v9 only (#437). After the 21 above, so that the order of a report's warnings is the v8 order with these at the end.
    position_by_hand,position_from_live,estimate_beyond_envelope,
    // Report v12 only (#456). After the codes above, so that the order of a report's warnings keeps theirs.
    seam_unused_rows_beyond,
};
inline constexpr std::array<std::pair<WarningCode,std::string_view>,21> kWarningCodeTexts{{
    {WarningCode::camera_position,"camera-position"},{WarningCode::camera_rotation,"camera-rotation"},
    {WarningCode::camera_tilt,"camera-tilt"},{WarningCode::camera_height,"camera-height"},
    {WarningCode::surface_height,"surface-height"},{WarningCode::surface_tilt,"surface-tilt"},
    {WarningCode::output_edge_uncovered,"output-edge-uncovered"},
    {WarningCode::seam_lift,"seam-lift"},{WarningCode::seam_lift_limit,"seam-lift-limit"},
    {WarningCode::fold_near_seam,"fold-near-seam"},{WarningCode::gutter_in_band,"gutter-in-band"},
    {WarningCode::seam_displacement,"seam-displacement"},{WarningCode::seam_dx_unmeasured,"seam-dx-unmeasured"},
    {WarningCode::seam_unmeasurable,"seam-unmeasurable"},
    {WarningCode::placement_unverified,"placement-unverified"},{WarningCode::placement_mismatch,"placement-mismatch"},
    {WarningCode::gate_configuration,"gate-configuration"},{WarningCode::gate_not_run,"gate-not-run"},
    {WarningCode::seam_wide_search,"seam-wide-search"},
    {WarningCode::geometry_level,"geometry-level"},{WarningCode::time_budget,"time-budget"},
}};
// The codes a v9 report adds (#437). A v8 reader does not know them and refuses a report that has one.
inline constexpr std::array<std::pair<WarningCode,std::string_view>,3> kWarningCodeTextsV9{{
    {WarningCode::position_by_hand,"position-by-hand"},{WarningCode::position_from_live,"position-from-live"},
    {WarningCode::estimate_beyond_envelope,"estimate-beyond-envelope"},
}};
// The code a v12 report adds (#456): the seam gate passed on its check rows, but the correct rows of the split, which the decision does not
// use, measured a displacement past the same line. A reader of v8 to v11 does not know it and refuses a report that has it.
inline constexpr std::array<std::pair<WarningCode,std::string_view>,1> kWarningCodeTextsV12{{
    {WarningCode::seam_unused_rows_beyond,"seam-unused-rows-beyond"},
}};
[[nodiscard]] constexpr std::string_view WarningCodeText(WarningCode code){
    for(const auto& e:kWarningCodeTexts)if(e.first==code)return e.second;
    for(const auto& e:kWarningCodeTextsV9)if(e.first==code)return e.second;
    for(const auto& e:kWarningCodeTextsV12)if(e.first==code)return e.second;
    return {};
}
[[nodiscard]] constexpr std::optional<WarningCode> ParseWarningCode(std::string_view text){
    for(const auto& e:kWarningCodeTexts)if(e.second==text)return e.first;
    for(const auto& e:kWarningCodeTextsV9)if(e.second==text)return e.first;
    for(const auto& e:kWarningCodeTextsV12)if(e.second==text)return e.first;
    return std::nullopt;
}
[[nodiscard]] constexpr bool IsWarningCodeOfV9(WarningCode code){
    for(const auto& e:kWarningCodeTextsV9)if(e.first==code)return true;
    return false;
}
[[nodiscard]] constexpr bool IsWarningCodeOfV12(WarningCode code){
    for(const auto& e:kWarningCodeTextsV12)if(e.first==code)return true;
    return false;
}

// The component a warning is about (11.17.2: camera-position etc.).
enum class WarningComponent {
    camera_position,camera_rotation,camera_tilt,camera_height,
    surface_height,surface_tilt,output_edge,
    seam_lift,fold,gutter,seam,placement,gate,geometry_level,time_budget,
    confirmed_position,   // report v9 only (#437)
};
inline constexpr std::array<std::pair<WarningComponent,std::string_view>,15> kWarningComponentTexts{{
    {WarningComponent::camera_position,"camera-position"},{WarningComponent::camera_rotation,"camera-rotation"},
    {WarningComponent::camera_tilt,"camera-tilt"},{WarningComponent::camera_height,"camera-height"},
    {WarningComponent::surface_height,"surface-height"},{WarningComponent::surface_tilt,"surface-tilt"},
    {WarningComponent::output_edge,"output-edge"},{WarningComponent::seam_lift,"seam-lift"},
    {WarningComponent::fold,"fold"},{WarningComponent::gutter,"gutter"},{WarningComponent::seam,"seam"},
    {WarningComponent::placement,"placement"},{WarningComponent::gate,"gate"},
    {WarningComponent::geometry_level,"geometry-level"},{WarningComponent::time_budget,"time-budget"},
}};
// The component a v9 report adds (#437). The name has no "placement" in it: the v8 gate.placement and the warnings placement-* mean something else.
inline constexpr std::string_view kWarningComponentTextConfirmedPosition="confirmed-position";
[[nodiscard]] constexpr std::string_view WarningComponentText(WarningComponent c){
    for(const auto& e:kWarningComponentTexts)if(e.first==c)return e.second;
    if(c==WarningComponent::confirmed_position)return kWarningComponentTextConfirmedPosition;
    return {};
}
[[nodiscard]] constexpr std::optional<WarningComponent> ParseWarningComponent(std::string_view text){
    for(const auto& e:kWarningComponentTexts)if(e.second==text)return e.first;
    if(text==kWarningComponentTextConfirmedPosition)return WarningComponent::confirmed_position;
    return std::nullopt;
}

enum class WarningUnit {px,mm,deg,percent,rows,pixels};
inline constexpr std::array<std::pair<WarningUnit,std::string_view>,6> kWarningUnitTexts{{
    {WarningUnit::px,"px"},{WarningUnit::mm,"mm"},{WarningUnit::deg,"deg"},{WarningUnit::percent,"percent"},
    {WarningUnit::rows,"rows"},{WarningUnit::pixels,"pixels"},
}};
[[nodiscard]] constexpr std::string_view WarningUnitText(WarningUnit u){
    for(const auto& e:kWarningUnitTexts)if(e.first==u)return e.second;
    return {};
}
[[nodiscard]] constexpr std::optional<WarningUnit> ParseWarningUnit(std::string_view text){
    for(const auto& e:kWarningUnitTexts)if(e.second==text)return e.first;
    return std::nullopt;
}

// The codes of how to put it right (11.17.2). Nothing about pressing, flattening, weights or boards (decision D-d; invariant 17).
enum class Remedy {
    shift_drawing_horizontal,place_drawing_again,check_camera_mount,check_camera_mount_or_focus,retake,
    retake_then_recalibrate,review_visually,contact_technician,none,
};
inline constexpr std::array<std::pair<Remedy,std::string_view>,9> kRemedyTexts{{
    {Remedy::shift_drawing_horizontal,"shift-drawing-horizontal"},{Remedy::place_drawing_again,"place-drawing-again"},
    {Remedy::check_camera_mount,"check-camera-mount"},{Remedy::check_camera_mount_or_focus,"check-camera-mount-or-focus"},
    {Remedy::retake,"retake"},{Remedy::retake_then_recalibrate,"retake-then-recalibrate"},
    {Remedy::review_visually,"review-visually"},{Remedy::contact_technician,"contact-technician"},{Remedy::none,"none"},
}};
[[nodiscard]] constexpr std::string_view RemedyText(Remedy r){
    for(const auto& e:kRemedyTexts)if(e.first==r)return e.second;
    return {};
}
[[nodiscard]] constexpr std::optional<Remedy> ParseRemedy(std::string_view text){
    for(const auto& e:kRemedyTexts)if(e.second==text)return e.first;
    return std::nullopt;
}

enum class WarningSource {condition,design};
[[nodiscard]] constexpr std::string_view WarningSourceText(WarningSource s){return s==WarningSource::condition?"condition":s==WarningSource::design?"design":std::string_view{};}

struct RowSpan {double first{},last{};};
struct RegistrationWarning {
    WarningCode code{WarningCode::geometry_level};
    WarningClass warning_class{WarningClass::notice};
    WarningComponent component{WarningComponent::geometry_level};
    double value{};                          // not rounded
    std::optional<double> limit;             // a notice may have none
    WarningUnit unit{WarningUnit::px};
    std::optional<RowSpan> rows_px;          // output rows
    std::optional<RowSpan> rows_mm;          // mm from the top of the seam
    std::vector<std::string> interpretations;   // reading codes, e.g. surface-raised, camera-moved-along-baseline
    Remedy remedy{Remedy::none};
    std::optional<double> remedy_amount_mm;  // only for shift_drawing_horizontal: the N of "shift by about N cm"
    bool applied{};                          // the amount was put into the composite
    WarningSource source{WarningSource::condition};
};

// ---- Assessment (11.17.1) ----
enum class AssessmentState {within_criteria,outside_criteria,not_judged};
[[nodiscard]] constexpr std::string_view AssessmentStateText(AssessmentState s){
    return s==AssessmentState::within_criteria?"within-criteria":s==AssessmentState::outside_criteria?"outside-criteria":
        s==AssessmentState::not_judged?"not-judged":std::string_view{};
}
struct RegistrationAssessment {
    AssessmentState state{AssessmentState::not_judged};
    std::vector<WarningCode> exceeded,unverified;
    // qualityAccepted and acceptanceEvidence are always false and are written as such by the report writer.
};

// ---- Time budget (11.25) ----
// The stages in the order they are dropped (11.25.3). Compositing, encoding, writing and the report are never dropped.
enum class ReviewStage {
    wide_search_diagnostic,band_measurement,parallax,fold_refit,fine_and_fit,coarse,gate,
};
inline constexpr std::array<std::pair<ReviewStage,std::string_view>,7> kReviewStageTexts{{
    {ReviewStage::wide_search_diagnostic,"wide-search-diagnostic"},{ReviewStage::band_measurement,"band-measurement"},
    {ReviewStage::parallax,"parallax"},{ReviewStage::fold_refit,"fold-refit"},{ReviewStage::fine_and_fit,"fine-and-fit"},
    {ReviewStage::coarse,"coarse"},{ReviewStage::gate,"gate"},
}};
[[nodiscard]] constexpr std::string_view ReviewStageText(ReviewStage s){
    for(const auto& e:kReviewStageTexts)if(e.first==s)return e.second;
    return {};
}
[[nodiscard]] constexpr std::optional<ReviewStage> ParseReviewStage(std::string_view text){
    for(const auto& e:kReviewStageTexts)if(e.second==text)return e.first;
    return std::nullopt;
}
// The estimate of each stage's cost in milliseconds and the reserve kept for compositing and the report. A design constant
// set from measurement (the costs of CaptureRegistrationDesignDraft); recorded in the report as costModel.
struct ReviewStageCosts {
    std::array<double,7> stage_ms{};      // indexed by ReviewStage
    double tail_reserve_ms=std::numeric_limits<double>::quiet_NaN();
};
struct SkippedStage {ReviewStage stage{};std::string reason;};   // reason: "time-budget", or "stage-failed" (the stage threw)
struct TimeBudgetRecord {
    std::vector<ReviewStage> planned;
    std::vector<SkippedStage> skipped;
    ReviewStageCosts cost_model;
};
// Which stages to run for the remaining time (pure; no clock inside). The tail reserve is always kept; stages are dropped in
// the order of ReviewStage. Throws std::invalid_argument for a negative or non-finite input.
[[nodiscard]] TimeBudgetRecord PlanReviewStages(double remaining_ms,const ReviewStageCosts& costs);
// The stage photo-correction of the time plan (#437): the photo correction's remake, that is the composite drawn again with the estimate's
// mapping and the seam gate on it. It is the first stage the plan drops, before every stage of ReviewStage, so keeping it never takes
// time from them: the plan of the seven stages is the same with it and without it. It is not one of the record's stages (the report's
// timeBudget keeps the seven; whether the remake had time is the photo correction's row 9). Kept when the remaining time holds the tail
// reserve, the stages that still have to run (`stages_to_run_ms`, their costs) and this stage's cost. Pure; throws std::invalid_argument
// for a negative or non-finite input.
[[nodiscard]] bool PlanPhotoCorrectionStage(double remaining_ms,const ReviewStageCosts& costs,double stages_to_run_ms,double stage_ms);

// ---- Where layer 2's points come from (design 11.31) ----
// band: the points of the band measurement (the seam gate's measurer), as before. fast_measurer: the points of the fast measurer
// (fast_seam_measurer.hpp) after its two stops; a capture that does not pass the stops uses the band's points.
enum class LayerTwoPoints {band, fast_measurer};
// What a capture recorded of the choice when the design selected the fast measurer and layer 2 was tried; empty otherwise.
struct LayerTwoPointSource {
    bool fast_measurer_used{};                 // layer 2 was given the fast measurer's points
    std::uint32_t points_used{};               // how many (0 when not used)
    std::optional<double> edge_share{};        // the share of content points that ended at the search edge (empty: not measured)
    double edge_share_line{};                  // the line it was held to (the design's)
    std::optional<std::string> fallback_reason;   // not used: edge-share, no-points or measurer-failed
};

// ---- The photo correction, the composite's last resort and the warning tolerance (report v11) ----
// What the report v11 records of the photo correction of a pair capture, of a composite made by a last resort, and of the tolerance the
// screen warns with. Nothing here decides anything: a capture decides, and the record keeps what it decided so that a reader can check the
// numbers against the rules of the formats document 4.15. Written and read only by the report v11.
//
// The outcome codes and their rows are the decision's (photo_correction.hpp: OutcomeCode, ParseOutcome, OutcomeRow, kAllOutcomes). The row of a
// recorded code (1 to 12), 0 for any other text (exact match: no case folding, no trimming).
[[nodiscard]] constexpr int PhotoCorrectionOutcomeRow(std::string_view code){
    const auto outcome=photo_correction::ParseOutcome(code);
    return outcome?photo_correction::OutcomeRow(*outcome):0;
}
inline constexpr int kPhotoCorrectionRowCorrected=photo_correction::OutcomeRow(photo_correction::Outcome::corrected);
// Why a composite was made by a last resort (the capture's usual way could not draw it), when it was.
inline constexpr std::array<std::string_view,5> kCompositeFallbackCodes{
    "position-refused","condition-mapping-uncovered","base-pose-beyond-range","record-rederived","redrawn"};
[[nodiscard]] constexpr bool IsCompositeFallbackCode(std::string_view code){
    for(const auto c:kCompositeFallbackCodes)if(c==code)return true;
    return false;
}
// Where the tolerance the screen warns with came from: the seam gate's own line (the tolerance is that line) or the condition's chosen value.
inline constexpr std::string_view kWarningToleranceSeamLine="seam-line",kWarningToleranceCondition="condition";

// The seam gate's result on one composite, as the photo correction keeps it: the state, the cause, the maximum (output px; empty when the
// gate measured none, which is always so for a gate that did not run) and whether the gate found its placement contradicted (the finding
// global-placement-mismatch; false for a gate that did not run). With a contradicted placement the maximum was measured at a placement the
// wide search contradicts and does not say how far that composite is off.
struct PhotoCorrectionGate {
    registration_gate::GateState state{registration_gate::GateState::not_run};
    registration_gate::GateCause cause{registration_gate::GateCause::none};
    std::optional<double> maximum_px;
    bool placement_mismatch{false};
};
// The photo correction's copy of a seam gate's result: its state, its cause, its maximum (after layer 2) and PlacementContradicted.
[[nodiscard]] inline PhotoCorrectionGate PhotoCorrectionGateOf(const registration_gate::RegistrationGateResult& gate){
    PhotoCorrectionGate g;
    g.state=gate.state;g.cause=gate.cause;g.maximum_px=gate.after.maximum_px;
    g.placement_mismatch=gate.state!=registration_gate::GateState::not_run && registration_gate::PlacementContradicted(gate);
    return g;
}
struct PhotoCorrectionRecord {
    std::string outcome;                              // one of the decision's codes (photo_correction::OutcomeCode)
    std::optional<double> minimum_difference_px;      // the condition's lower limit of the seam difference, when it has one
    std::optional<double> seam_difference_px;         // the seam difference of the estimate's mapping and the given position, when measured
    PhotoCorrectionGate given_gate;                   // the gate on the composite made first (with the given position, or the level the capture chose)
    std::optional<PhotoCorrectionGate> remade_gate;   // the gate on the composite remade with the estimate's mapping (rows 10 to 12)
    std::optional<RegisteredMapping> corrected_mapping;   // the estimate's mapping (pose and surface, no layer 2) when the position was corrected
};
struct WarningToleranceRecord {
    double px{};                                      // output px
    std::string source;                               // kWarningToleranceSeamLine or kWarningToleranceCondition
};
// The position of the condition's own that the window gave and the capture's entrance refused (a position outside the ranges, or one with a slope
// across the width). Only a position that a report can carry is written (PositionFault is empty); another is left out and the member is empty.
struct RefusedPositionRecord {
    std::optional<ConfirmedPosition> position;
};

// ---- What the capture decided ----
struct CaptureRegistration {
    content_registration::RegistrationResult registration;   // the pose estimate; components are measured from p_b (RegistrationComponentsFromBase)
    SurfaceEstimate surface;                                  // the paper plane
    parallax_correction::ParallaxResult parallax;            // layer 2 and the folds
    std::optional<LayerTwoPointSource> point_source;         // empty: layer 2 was not given points by the fast measurer's choice (the design's band)
    std::optional<UniformShift> coarse_shift;                // the G3 candidate the level was chosen with (recorded whether or not G3 was used)
    GeometryLevelDecision level;
    registration_gate::RegistrationGateResult gate;
    TimeBudgetRecord time_budget;
    std::string geometry_hash;                                // RegistrationGeometryHash, 64 lower-case hex
    // Report v9 (#437): the confirmed position the window gave this capture, as given, and what the capture did with it. Both are set, or
    // neither (the position was not given: a calibration's sample, a window that has none). Never an input of the estimate.
    std::optional<ConfirmedPosition> confirmed_position;
    std::optional<ConfirmedPositionCheck> confirmed_check;
    // Report v10: the seam line's lambda (content_registration::SeamLineLambda of camera A's calibrated centre and the plane origin of the
    // raster and the seam column) that turns the estimated plane into the plane the G1 and G2 mappings apply
    // (content_registration::SurfaceAppliedAcrossWidthOfLambda). It depends on the calibration only, so it is set at every level. Empty: not
    // set; a v10 writer refuses that, and the v8 and v9 writers do not write it.
    std::optional<double> seam_line_lambda;
    // Report v11: what the photo correction decided (always set for a v11 writer), the reason a composite was made by a last resort (empty:
    // it was made the usual way) and the tolerance the screen warns with (always set for a v11 writer). The v8 to v10 writers refuse a
    // record that has any of them, or the level photo-corrected.
    std::optional<PhotoCorrectionRecord> photo_correction;
    std::optional<std::string> composite_fallback;
    std::optional<WarningToleranceRecord> warning_tolerance;
    // Report v11: the position the window gave that the entrance refused (empty: none was refused). Then confirmed_position and confirmed_check
    // are empty, the outcome is not-given and a composite fallback is set. The v8 to v10 writers refuse a record that has it.
    std::optional<RefusedPositionRecord> refused_position;
    // Report v13 (#456): the half width of the band the band-measurement stage measured layer 2's points on, output px: the seam column +- this
    // (the smaller of the design's band_measure_half_width_px, 0 meaning the estimator's, and the estimator's band, layout.band_half_width_px).
    // Empty: the stage did not measure a band (time plan, untrusted estimate, layer 2 off, a stage that threw), or the report this record was
    // read from is older than v13 and does not say. A remade capture (#445) copies it from the report it was remade from, since layer 2 is
    // copied with it. Record only: nothing reads it for a decision. The v8 to v12 writers do not write it.
    std::optional<std::uint32_t> band_measure_half_width_px;
};

// The four range components of p-hat - p_b (11.19.2): |(dtx, dty)| mm, |drz| deg, |(drx, dry)| deg, |dtz| percent, each against
// the envelope; exceeded is value > limit (equal is inside). Pure; the writer and the reader use it alike.
[[nodiscard]] std::vector<content_registration::ComponentCheck> RegistrationComponentsFromBase(const content_registration::PoseParameters& pose,
    const content_registration::PoseParameters& base_pose,const content_registration::RegistrationEnvelope& envelope);

// Warnings and the assessment are made by one pure function each, from the recorded quantities only, by the writer and by the
// reader alike (11.17.3, invariant 16). A reader that gets another list than it derived refuses the report. The order is the
// order of WarningCode, and inside one code the order the quantities are recorded in. raster gives the pixel size for the
// millimetre fields.
[[nodiscard]] std::vector<RegistrationWarning> DeriveRegistrationWarnings(const CaptureRegistration& capture,
    const RegistrationLines& lines,const content_registration::PoseParameters& base_pose,const render::OutputRaster& raster);
// exceeded if any warning is exceeded; else not_judged if any is unverified; else within_criteria when the gate passed; any
// other combination is a writer's error and throws std::logic_error.
[[nodiscard]] RegistrationAssessment DeriveRegistrationAssessment(const std::vector<RegistrationWarning>& warnings,
    registration_gate::GateState gate_state);

// ---- Geometry hash (11.22.2) ----
// SHA-256 of the bytes below in this order; numbers are IEEE-754 doubles written as 16 hex digits, not rounded.
struct GeometryHashInput {
    std::string condition_sha256,profile_fingerprint_sha256;
    render::OutputRaster raster{render::DocumentRegionUm{0,0,0,0},0,0,0};
    std::uint32_t seam_column{};
    GeometryLevel level{GeometryLevel::g4};
    content_registration::PoseParameters base_pose,applied_pose;
    SurfacePlane applied_surface;
    std::optional<ParallaxProfile> applied_parallax;   // q samples and w's a and L
    std::uint32_t mixing_width_px{},omega_half_width_px{};
};
[[nodiscard]] std::string RegistrationGeometryHash(const GeometryHashInput& input,const FixedCompositeSha256& hash);

// ---- The report v8's record (docs/design/fixed-composite-registration-formats.md 4) ----
// What a v8 report records about the registered fixed composite it was made with (#417, design 11.9, 11.17, 11.27). The
// mapping is not recorded as a table: it is the profile's with the applied pose, surface and layer-2 samples named in the
// level. Whatever can be derived from these fields is derived again on reading (the components, the applied flags, the
// warnings, the assessment, the geometry hash), and a report that differs from its derivation is refused. Fields that are
// derived are kept as they were read, so that the reader can compare.
struct SavedFixedCompositeRegistration {
    // The condition (v3) the capture was made with, and the profile it names, as v7 does.
    std::string condition_sha256;
    std::uint32_t condition_sequence{};
    std::string profile_file;
    std::string profile_file_sha256,profile_fingerprint_sha256;
    std::optional<std::string> profile_id;
    render::OutputRaster raster{render::DocumentRegionUm{0,0,0,0},0,0,0};
    std::uint32_t seam_column{};
    std::string seam_origin;                // "band-center-provisional" or "operator"
    // W, Omega and the band of this capture (condition registration.geometry and the blend's width): fixedCompositeRegistration.layout.
    content_registration::RegistrationGeometry layout;
    content_registration::PoseParameters base_pose;
    RegistrationLines limits;               // the lines the capture was judged against, copied from the condition
    CaptureRegistration registration;       // the pose estimate, surface, layer 2 and folds, level, gate, time budget, hash
    // The unchanged seam gate's own report object (a0.seam-gate.v1, SeamGateReportJson) embedded as gate.seamGate; empty when the
    // gate did not run. A reader keeps it in the canonical form of the JSON reader (members in name order).
    std::optional<std::string> seam_gate_json;
    std::vector<RegistrationWarning> warnings;   // top level of the report
    RegistrationAssessment assessment;           // top level of the report
};
// The geometry hash input of a record (the applied mapping of its level, the layout and the condition).
[[nodiscard]] GeometryHashInput GeometryHashInputOf(const SavedFixedCompositeRegistration& record);

// The two versions of the registered composite's members (the report's schema a0.uncalibrated-still-review.v8 and .v9). v9 (#437) adds
// fixedCompositeRegistration.confirmedPosition and .confirmedPositionCheck (before geometryLevel), the geometry level confirmed, and the
// warning codes position-by-hand, position-from-live and estimate-beyond-envelope with the component confirmed-position. Everything
// else is v8's, name for name.
// v10 (schema a0.uncalibrated-still-review.v10) is v9 with fixedCompositeRegistration.geometryLevel.surfaceRule
// {"rule":"level-through-seam-line","lambda":<the record's seam_line_lambda>}, written at every level: the G1 and G2 mappings apply the
// estimated plane turned about the seam line (SurfaceAppliedAcrossWidthOfLambda of the estimated plane, all zero when none was estimated,
// and the lambda), never the estimated plane itself. A v10 confirmed position has no slope across the width (ConfirmedPositionV10Fault).
// Everything else is v9's, name for name.
// v11 (schema a0.uncalibrated-still-review.v11) is v10 with four members of fixedCompositeRegistration after confirmedPositionCheck:
// photoCorrection (the outcome code of the photo correction, its numbers and the corrected mapping), compositeFallback (a code or null),
// warningTolerance ({px, source}) and refusedPosition (null, or the position the entrance refused), and the geometry level photo-corrected. confirmedPosition keeps its meaning (the position as it was given);
// the corrected mapping is a member of photoCorrection. Everything else is v10's, name for name.
// v12 (schema a0.uncalibrated-still-review.v12, #456) is v11 with one more warning code, seam-unused-rows-beyond (class exceeded, component
// seam): the seam gate passed on its check rows, but the correct rows of the split (gate.corrected, which the decision never reads) measured a
// displacement past the same line. The members are v11's, name for name; a v8 to v11 reader refuses the code, and a v12 record that has the
// warning cannot be written as v8 to v11.
// v13 (schema a0.uncalibrated-still-review.v13, #456) is v12 with three numbers that are record only (nothing on the screen, the composite or any
// decision reads them): layout.bandMeasureHalfWidthPx (CaptureRegistration::band_measure_half_width_px; null when no band was measured),
// registration.diagnostics.counts.anchorBlocks (RegistrationDiagnostics::anchor_blocks) and gate.placement.byEstimate
// (RegistrationGateResult::placement_by_estimate: null, or {uniqueBlocks, consistentBlocks}). The v8 to v12 readers refuse a report that has
// them (strict members); the v13 reader reads every older report as it was (the three are then empty, 0 and empty). The v8 to v12 writers
// leave them out, so a record writes as an older version without them.
enum class RegistrationReportFormat {v8,v9,v10,v11,v12,v13};
// What a v10 report cannot carry of a confirmed position (empty: it can): a slope across the width that is not 0, compared by value (-0 is
// 0). The v10 writer, the v10 reader and the capture's entrance that writes v10 call this one function; PositionFault (all versions) is
// not changed by it.
[[nodiscard]] const char* ConfirmedPositionV10Fault(const ConfirmedPosition& position);
// The JSON values of the three members the registered composite owns: fixedCompositeRegistration (object), warnings (array),
// assessment (object). No spaces, members in the formats document's order, numbers with 17 significant digits in the classic
// locale, -0 written as 0. The record must be consistent (its derived fields equal to their derivation); the writer checks it
// and throws std::logic_error otherwise, so a report it writes is one the reader accepts. A record with a confirmed position, the level
// confirmed or a v9 warning cannot be written as v8 (std::logic_error). A record without a seam line lambda, or one that breaks the v10
// rules above, cannot be written as v10 (std::logic_error); the v8 and v9 writers do not read the lambda. A record without its photo
// correction or its warning tolerance, or one whose three v11 members do not agree with the rest of the record, cannot be written as v11; a
// record that has any v11 member or the level photo-corrected cannot be written as v8 to v10 (std::logic_error).
[[nodiscard]] std::string FixedCompositeRegistrationJson(const SavedFixedCompositeRegistration& record,RegistrationReportFormat format=RegistrationReportFormat::v8);
// The same with the placement of the two cameras that the composite was made with (rig_placement.hpp, #463): the cameras of the confirmed
// and the refused position are named by it (the reference at the left, the target at the right). With today's placement it is the text above.
struct RigPlacement;
[[nodiscard]] std::string FixedCompositeRegistrationJson(const SavedFixedCompositeRegistration& record,RegistrationReportFormat format,
    const RigPlacement& placement);
[[nodiscard]] std::string RegistrationWarningsJson(const std::vector<RegistrationWarning>& warnings);
[[nodiscard]] std::string RegistrationAssessmentJson(const RegistrationAssessment& assessment);
// Fills the derived fields of a record from its recorded quantities: the components from base, the warnings, the assessment, the
// geometry hash (also in the gate). The capture path calls it once before writing; the reader compares against it.
void DeriveSavedFixedCompositeRegistration(SavedFixedCompositeRegistration& record,const FixedCompositeSha256& hash);
// ---- The capture path (11.9, with 11.25: the composite is drawn before the gate) ----
// One capture on the stored-order originals: the estimate (pose and surface), layer 2, the level and its mapping, the composite
// drawn with that mapping (PrepareCaptureRegistration); then, after the caller has written the JPEG, the gate on Omega with the
// very same pair (MeasureCaptureRegistrationGate). Camera, file and clock free: the caller passes the remaining time as a
// function, and only which stages run may depend on it (invariant 14); the values of a stage that ran do not.
//
// The parts, in order: the estimate of the pose and the paper plane (content_registration, with the condition's surface range and
// base pose; it stops with time-budget when the time left would not hold the gate); the band measured once with B placed by the
// estimate (M0), whose points feed layer 2 (parallax_correction) and whose anchors the gate takes; the level and its mapping (each
// candidate through the caller's cheap check); the composite; later the gate on Omega with the very same pair (registration_gate,
// entry (b)). The fold refit (S5) is not in the build: its stage is planned and does nothing.

// Design constants of the capture path (*proposal*; recorded in the report as gate.design and timeBudget.costModel).
struct CaptureRegistrationDesign {
    seam_gate::SeamGateDesign omega;          // the measurer on Omega: the gate's points
    seam_gate::SeamGateDesign band;           // the measurer on the whole band (anchors and a diagnostic). Its lattice may be coarser;
                                              // its global placement settings must be the Omega design's (the gate checks it)
    registration_gate::GateDesign gate;       // GOmega's constants; the wide search radius is widened to the surface envelope's shift
    parallax_correction::ParallaxDesign parallax;   // layer 2 (kParallaxDesignDraft); the band's lattice and patch are its points'
    ReviewStageCosts costs;                   // CaptureRegistrationDesignDraft's (*estimates* from the measured capture path)
    // The estimator looks at the time only between its outer iterations, so it stops when the time left would not hold the stages
    // after it, the tail and this much more (about one outer iteration), ms. Not in the report (the time plan's record is the costs).
    double estimator_stop_margin_ms{};
    // The split of the gate rows (11.4, 11.5): row i of layer 2 and of Omega's lattice is a verify row when i % verify_period_rows
    // == verify_phase (parallax_correction::ParallaxRows). Layer 2 leaves out every point that shares a pixel with a verify row, and
    // the gate decides on the verify rows only, measuring the correct rows apart for reference (registration_gate::SplitGateOmega).
    // 0: no split. Recorded in the report as parallax.split.
    std::uint32_t verify_period_rows{};
    std::uint32_t verify_phase{};
    // The band of the band-measurement stage, the seam column +- this (RegistrationGateRequest::band_measure_half_width_px): not the
    // estimator's band (the condition's bandHalfWidthPx), which it does not change. The band has to hold layer 2's column radius
    // and the point patch (CaptureBandReachesLayerTwo). Every point the band stage measures is handed to layer 2, whatever its
    // distance from the seam: a gate row's regression reads only the points within its kernel's reach, but the fold search takes
    // every point's leave-one-out leftover, so the half width decides which points can be fold candidates and enters the robust
    // scale of the leftover (ParallaxSummary::fold_residual_scale_px). The half width is part of layer 2's result, not only of
    // the stage's cost. The gate's own band, measured when this stage did not (the level is G3 or G4, or the time plan
    // dropped it), stays the estimator's: its anchors are then the only evidence of the placement.
    std::uint32_t band_measure_half_width_px{};
    // The anchors the band-measurement stage evaluates at most (the first ones of the measurer's spread order). The stage's band is
    // kept for the gate only when the level places B by the estimate (G1, G2), where the estimate confirms the placement and an
    // anchor can only contradict it, so a few anchors are enough and the rest cost most of the stage (each searches a window of
    // global_search_radius_px). The anchors stay a check against a placement one period of a repeating pattern off: a contradicting
    // anchor still fails the gate. With at least the band design's global_minimum_anchors, "verified by the anchors" stays possible.
    // The stage's points do not depend on it. 0: the band design's own maximum. The band that the gate measures itself (G3, G4, or
    // when this stage did not run) always evaluates the band design's maximum.
    std::uint32_t band_stage_anchors{};
    // Where layer 2's points come from (design 11.31). The default is the band measurement's points, so a capture is what it was
    // before the fast measurer existed. fast_measurer: the band is still measured (the gate's anchors need it), and layer 2 is given
    // the fast measurer's points when they pass its stops, else the band's. fast_measurer holds the measurer's constants.
    LayerTwoPoints layer_two_points{LayerTwoPoints::band};
    fast_seam_measurer::Design fast_measurer{fast_seam_measurer::kDesignDraft};
    // The cost of the stage photo-correction (PlanPhotoCorrectionStage), ms: the remake's composite and its seam gate with the band the gate
    // measures itself. Not in the report (the record's time plan has the seven stages of ReviewStage). Finite and not below 0.
    double photo_correction_ms{};
};
// Whether the design's band holds layer 2's points (parallax.column_radius_px rounded up, and the point patch) and Omega's half width.
// A band_measure_half_width_px of 0 leaves the band to the estimator's, as before, and always holds.
[[nodiscard]] bool CaptureBandReachesLayerTwo(const CaptureRegistrationDesign& design, std::uint32_t omega_half_width_px);
// The first values (*proposal*): kSeamGateDesignCalibrated on Omega and, on the band, the same with the point spacing doubled
// (a quarter of the points; *to be measured*); GOmega's constants as its own tests use them; the stage costs of the formats
// document's order, in milliseconds (*estimates*, rounded up from the capture path on a loaded PC); one verify row in six, from
// the first (the owner's decision; the shortest period that leaves seam column points between two verify rows is five).
[[nodiscard]] CaptureRegistrationDesign CaptureRegistrationDesignDraft();

struct CaptureRegistrationRequest {
    const render::BgrImage* camera_a{};       // the stored pixel order the profile's mapping is defined on
    const render::BgrImage* camera_b{};
    const render::DocumentRenderParameters* parameters{};   // the profile's cameras and the condition's raster (A left, B right); required
    // The estimator's settings from the condition: geometry (seam column, the blend's width as the mixing width, Omega's margin,
    // the guard, the band half width), envelope, limits, design.
    content_registration::RegistrationSettings estimator;
    content_registration::PoseParameters base_pose;
    RegistrationLines lines;
    SeamBlendSettings blend;
    CaptureRegistrationDesign design;
    MappingCoverCheckFunction cover_check;    // the cheap check of a candidate mapping (the caller's: it needs the condition library)
    std::function<double()> remaining_ms;     // milliseconds left before the deadline; empty: no deadline, every stage runs
    unsigned thread_count{1};                 // 1..256; the result does not depend on it
    // #437: the window's confirmed position, and the SHA-256 of the condition file this capture is made with. A position of another condition
    // (its condition_sha256 differs) is recorded and not used. Empty: the composite is what it was before the position existed.
    std::optional<ConfirmedPosition> confirmed_position;
    std::string condition_sha256;
    // #437: the condition's lower limit of the seam difference of the photo correction (registration.photoCorrection.minimumSeamDifferencePx),
    // when the condition carries it. Empty: the photo correction does not move the position (row 2 for a capture given a position).
    std::optional<double> photo_correction_minimum_difference_px;
    // #437: the caller's live view takes a position corrected from the photos (StillReviewRequest::FixedCompositeRegistration has the rule for
    // setting it). False: the lower limit above is not handed to the decision (row 2) and the record carries none (PhotoCorrectionLowerLimitOf).
    bool live_takes_photo_correction{false};
    // #471: the condition's own position was kept by a person (the revision in force is of kind manual-adjustment and the capture is made
    // with it as it is, not with a condition made for another placement). A capture that is given that very position is then made with it:
    // the lower limit is not handed to the decision (row 2), as when the condition carries none. A position that came from an estimate (the
    // button of the live view) or from a hand step of the live view is not the condition's own, and is treated as before.
    bool condition_position_kept_by_hand{false};
};
// How long the stages took, from remaining_ms (empty without it). For the log only: never in the report.
struct CaptureStageMilliseconds {
    std::array<std::optional<double>,7> stage{};    // indexed by ReviewStage
    std::optional<double> composite;
};
struct PreparedCaptureRegistration {
    CaptureRegistration capture;              // the gate not yet measured (not_run); no hash or warnings yet
    MappedFixedSeamInput mapped;              // the pair of the chosen level: the composite's and the gate's
    SeamBlendResult composite;
    render::Point baseline{};                 // e_b in the output frame, from the calibrated camera centres
    double baseline_px_per_mm{};              // k: output px along e_b per mm of paper height at the seam's middle
    CaptureStageMilliseconds milliseconds;
    // The band measured once before layer 2 (B placed by the pose and the plane): layer 2's points and the gate's anchors. Kept for
    // the gate only when the level placed B by the estimate (G1, G2); the gate takes it.
    std::optional<seam_gate::SeamMeasurement> band;
    std::optional<registration_gate::RegistrationGateLayout> layout_before_layer_two;
    // M0: the mapping the band before layer 2 was measured with (the estimated pose and the estimated plane turned about the seam line,
    // the plane whose height is also layer 2's baseline paper height). Empty when that stage did not make it. Not in the report.
    std::optional<RegisteredMapping> layer_two_mapping;
    // #437: whether the first plan of the capture kept the stage photo-correction (PlanPhotoCorrectionStage with every stage still to run).
    // Without a deadline it is kept.
    bool photo_correction_planned{true};
    // The time plan's record as it was before the seam gate was measured (MeasureCaptureRegistrationGate sets it): the gate on a remade
    // composite is planned again from it.
    TimeBudgetRecord time_budget_before_gate;
};
// A stage that throws (the estimate with its settings; layer 2 with the mapping M0 and the band under it, or the plane M0 applies) is
// dropped with the reason stage-failed and the capture goes on: the estimate gives G4 (registration.reasons estimate-failed), layer 2
// gives G2 at most (parallax.reasons layer-two-failed); std::bad_alloc is passed on. The seam line's lambda (capture.seam_line_lambda)
// is made once from the calibration, outside the stages. Throws std::invalid_argument for a programming error (sizes, missing inputs,
// a lambda that cannot be made or is not finite), GeometryLevelUnavailable when not even G4 can be drawn, and what
// RenderMappedFixedSeam throws.
[[nodiscard]] PreparedCaptureRegistration PrepareCaptureRegistration(const CaptureRegistrationRequest& request);
// #445: stages 4 and 5 from the estimate of an earlier capture of the same pair. `prior` is the registration of that capture's
// report (SavedFixedCompositeRegistration::registration). Stages 1 to 3 are copied from it and never run, so
// CaptureEstimateRunsForTest() does not change. Throws std::invalid_argument when request.confirmed_position is empty.
[[nodiscard]] PreparedCaptureRegistration PrepareCaptureRegistrationFromPrior(const CaptureRegistrationRequest& request,
    const CaptureRegistration& prior);
// The result screen's preview: PrepareCaptureRegistrationFromPrior up to stage 4 and the pair of stage 5. Stages 1 to 3 are copied from
// `prior` as there, stage 4 (the level, its mapping, the position's check) is decided by the same function, and `mapped` is the pair the
// composite would be drawn with; the composite itself is not drawn (empty), and the gate, the time plan's record and the photo correction
// are left as they were (not run). The same exceptions as PrepareCaptureRegistrationFromPrior, but none of RenderMappedFixedSeam.
[[nodiscard]] PreparedCaptureRegistration PrepareCaptureLevelFromPrior(const CaptureRegistrationRequest& request,
    const CaptureRegistration& prior);
// The gate on Omega with prepared.mapped (entry (b) of registration_gate.hpp: Omega and, when the time allows, the band measured
// here, then decided). Fills prepared.capture.gate and the time budget; the gate is not_run when the time does not allow it. When
// layer 2 is applied, Omega is first aligned to layer 2's rows (AlignGateOmegaToRows) and, when layer 2 split its rows, split the
// same way (registration_gate::SplitGateOmega): the verify rows decide, the correct rows are measured for reference in the same
// stage. A gate that throws leaves the gate not_run
// with the reason stage-failed (the wide search, and a band not measured before layer 2, with it); std::bad_alloc is passed on.
void MeasureCaptureRegistrationGate(const CaptureRegistrationRequest& request,PreparedCaptureRegistration& prepared);

// How the seam gate is asked at a level, all in one answer: keep the band measured before layer 2 for the gate (G1 and G2: B was placed by
// that estimate; at any other level the gate measures its own band), run the wide-search diagnostic (design 11.6 item 4: G3, G4, confirmed
// and photo-corrected), and let a trusted estimate confirm the placement when the anchors do not (G1 and G2, design 11.30; given to the gate
// only when the estimate is trusted and its own wide check contradicted nothing). photo-corrected is asked as confirmed is: a capture given a
// position compares the composite made with it and the one remade with the estimate's mapping, so both are measured alike, and the remade
// one's placement is verified by the anchors or not at all. PrepareCaptureRegistration (the band it keeps) and MeasureCaptureRegistrationGate
// read this answer only; LevelAppliesEstimate, which says what the record means (the mapping applies the estimate), is another function.
struct GateSettings {
    bool keep_band_before_layer_two{};
    bool wide_search{};
    bool estimate_may_confirm_placement{};
};
[[nodiscard]] GateSettings GateSettingsOfLevel(GeometryLevel level);

// ---- The photo correction on the capture path (#437, docs/DECISIONS.md ADR-0046; formats document 4.15) ----
// Whether a capture's estimate is beyond the condition's range (the decision's within_range is its negation): the estimator says
// out-of-envelope, a component of the pose measured from the base pose is past the envelope, or the estimated plane's height or tilt is past
// the surface envelope. The components and the plane's flags are derived from the capture's quantities as a record derives them, so the
// decision, the writer and the reader of a record judge the same capture alike; on a trusted estimate it is SelectGeometryLevel's own
// "beyond" (the estimator's out-of-envelope aside).
[[nodiscard]] bool PhotoCorrectionBeyondRange(const CaptureRegistration& capture,const content_registration::PoseParameters& base_pose,
    const RegistrationLines& lines);
// The lower limit the photo correction is given: the request's own when its caller's live view takes a corrected position, otherwise none (the
// capture is then made as one whose condition carries no limit: row 2, no limit in the record). The only place that reads
// live_takes_photo_correction: the decision's input and the record both take the limit from here. None either for a capture that is given
// the condition's own position when a person kept that position (#471, condition_position_kept_by_hand).
[[nodiscard]] std::optional<double> PhotoCorrectionLowerLimitOf(const CaptureRegistrationRequest& request);
// The decision's input of a capture whose seam gate on the composite made first was measured: the position given for the request's own
// condition, the condition's lower limit, the estimate, its candidate (level.estimate_hit), the range, the seam difference of the check, the
// gate's maximum and its placement mismatch (PhotoCorrectionGateOf) and the lines. `time_budget_allows_remake` is the time plan's answer for
// the stage photo-correction. The remade gate's members keep their defaults (no maximum; a contradicted placement, so that the input can
// never correct before the remade gate is read).
[[nodiscard]] photo_correction::Input PhotoCorrectionInputOf(const CaptureRegistrationRequest& request,const CaptureRegistration& capture,
    bool time_budget_allows_remake);
// The photo correction of one capture, after MeasureCaptureRegistrationGate on the composite made first. It decides with the decision
// (photo_correction::DecideBeforeRemake). When the decision needs a remake, the composite is drawn again with the estimate's mapping at the
// level photo-corrected (no layer 2), from the same originals and the same estimate (no estimate, layer 2 or coarse stage runs again), the
// seam gate is measured on it (asked at that level: GateSettingsOfLevel) and the decision is made
// (photo_correction::Decide) with that gate's maximum and placement mismatch. When the position is corrected, `prepared` becomes the remade
// capture (its composite, its pair, its level, its gate and time plan); otherwise it stays the first and the remade composite is dropped.
// A remake that throws, std::bad_alloc included, is a remade gate that did not run (row 10): the first composite stays. Sets
// capture.photo_correction and capture.warning_tolerance (the seam gate's own line), so the record can be written as v11. The time plan's
// stage photo-correction is asked when the remake is due: kept by the first plan (PreparedCaptureRegistration::photo_correction_planned) and
// by the time left then. Never changes the given position or its record (confirmed_position).
void ApplyPhotoCorrection(const CaptureRegistrationRequest& request,PreparedCaptureRegistration& prepared);
// For tests: makes the next remakes of ApplyPhotoCorrection fail (every one until it is set back to none), so that the scene of row 10 (a remake that
// throws) can be run: runtime_error is an ordinary failure, out_of_memory throws std::bad_alloc. The product never sets it: it is none.
enum class RemakeFailureForTest { none, runtime_error, out_of_memory };
void SetRemakeFailureForTest(RemakeFailureForTest failure) noexcept;
// For tests: how many times PrepareCaptureRegistration has run the pose estimate in this process. The photo correction never runs it.
[[nodiscard]] std::uint64_t CaptureEstimateRunsForTest();

// Layer 2's holes are built around the gate rows of the layout before layer 2 (parallax_correction::ParallaxRows: row i at
// first_row + i * row_step), and the measurer puts its rows at the first row of Omega's band + spacing / 2, then every spacing.
// The final layout, made with layer 2 in B's mapping, can begin at another row where layer 2 moved B's coverage near the top or
// the bottom edge, and the gate's rows would then leave layer 2's. This makes them the same: the rows of the final Omega before
// the first of layer 2's lattice rows it covers, and from layer 2's last row on, are left out of the measurement (their band and
// transition emptied) and added to outside_measurable (merged, in order). Returns the number of output rows left out. Throws
// std::invalid_argument when row_step is not the spacing or row_count is 0, and std::logic_error if the lattice still differs.
std::uint32_t AlignGateOmegaToRows(registration_gate::RegistrationGateLayout& layout,std::uint32_t first_row,std::uint32_t row_step,
    std::uint32_t row_count,std::uint32_t spacing);

// What names the condition and the profile in the record (the condition v3's own fields; the capture path does not read the
// condition type).
struct RegistrationRecordIdentity {
    std::string condition_sha256;
    std::uint32_t condition_sequence{};
    std::string profile_file,profile_file_sha256,profile_fingerprint_sha256;
    std::optional<std::string> profile_id;
    std::string seam_origin;                  // "band-center-provisional" or "operator"
};
// The report's record of a capture that went through both steps above, with every derived field derived (the warnings, the
// assessment, the geometry hash): what the writer writes. The seam gate's own report is embedded when the gate ran.
[[nodiscard]] SavedFixedCompositeRegistration RecordOfCapture(const RegistrationRecordIdentity& identity,const CaptureRegistrationRequest& request,
    const PreparedCaptureRegistration& prepared,const FixedCompositeSha256& hash);

// The strict reader of a whole v8, v9, v10 or v11 report text's three members above (the rest of the report is the caller's; the report's
// schema names the version, and any other schema is refused). Rejects a missing, extra or duplicated member, a value of the wrong kind or
// out of range, an unknown code, any derived field that differs from its derivation (components, applied flags, warnings, assessment, both
// geometry hashes), and any text that the writer would not write for the values read. A v8 text that has anything of v9 is refused: the
// v8 reader reads a v8 report as it always did. A v9 text whose level confirmed has a mapping that is not its confirmed position, or whose
// position and check disagree with the rest of the record, is refused. A v8 or v9 text with a surfaceRule is refused, and so is a v10 text
// without one, with an unknown rule, a G1 or G2 mapping whose plane is not the turned plane of its estimate and lambda (or whose plane
// cannot be turned), or a confirmed position with a slope across the width. A v11 text is refused for a v11 member that is missing, extra or
// of the wrong kind, an outcome, fallback or tolerance source that is not a known code, and any number or code of the three members that
// breaks the rules of the formats document 4.15 against the rest of the record (a corrected mapping without the outcome corrected or the
// other way round, a gate or a difference that does not fit the outcome, the level photo-corrected without it). A v8 to v10 text that has a
// v11 member or the level photo-corrected is refused. Every failure is std::invalid_argument.
[[nodiscard]] SavedFixedCompositeRegistration ReadFixedCompositeRegistrationReport(std::string_view report_text,const FixedCompositeSha256& hash);
}
