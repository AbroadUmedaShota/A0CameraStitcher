#pragma once
#include "a0/m2/document_render.hpp"
#include "a0/m2/experimental/content_registration.hpp"
#include "a0/m2/experimental/mount_orientation.hpp"
#include "a0/m2/experimental/quarter_turn.hpp"
#include "a0/m2/experimental/registration_mapping.hpp"
#include "a0/m2/experimental/registration_pose.hpp"
#include "a0/phase0/experimental/fixed_composite_registration_text.hpp"
#include "a0/phase0/experimental/live_placement.hpp"
#include "a0/phase0/experimental/live_registration_tracker.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {
// What the screen before the shot shows about the cameras and about the live C (#417 LC; the owner's request: "how much the
// images of camera A and B are tilted should be visible on the screen before shooting, so the cameras can be adjusted by looking
// at it"; docs/design/fixed-composite-registration.md addendum 11.24). Values and sentences only; no window is touched.
//
// What is shown is the direction of the camera: the turn about its own axis (as seen on the screen, clockwise or not) and the
// tilt of the lens (how far, and towards which side of the drawing). B is the value the live estimate gives now, against A
// (RegistrationResult::orientation.b_from_a, which TXT turns into a sentence); A is the value at calibration, because what
// moved A after the calibration cannot be seen from the picture. The range of the registration that C could still correct is
// not shown.

// The values come from the estimator's own definition of a camera's direction (content_registration::OrientationOf, which also
// fills RegistrationResult::orientation: A at calibration, B as estimated, B against A). Nothing is computed twice here; the two
// functions below only fit those values to TXT's CameraOrientation and to the mounting:
//  - turn: positive when clockwise as seen on the screen (from x towards y), the sign TXT's sentences use;
//  - tilt direction: the way the lens faces over the drawing (a unit vector, x right and y down; 0 for no tilt);
//  - the mounting: the stored frames are never turned, so a rig mounted turned by 180 degrees has the image upside down in its
//    calibrated projection and OrientationOf reports a half turn for it. That half turn is the mounting and not a setting to
//    correct, so it is removed once for A (design 11.24 item 2); B is shown against A, in which it cancels. A body turned by a
//    quarter turn is the same: its count (the left side's) is removed from A's turn.
// Not computed again for the oriented frame: nothing is flipped twice.
namespace live_orientation_detail {
inline double WrapDegrees(double degrees) {
    degrees = std::fmod(degrees, 360.0);
    if (degrees > 180.0) degrees -= 360.0;
    if (degrees <= -180.0) degrees += 360.0;
    return degrees;
}
inline bool Finite(const a0::m2::render::Point& p) { return std::isfinite(p.x) && std::isfinite(p.y); }
}

// A at calibration, for the left camera turned by `turns` quarter turns (the picture is shown turned by them). nullopt where a value is
// not finite. OrientationOf reports the direction of the stored image's x axis over the drawing; a body turned clockwise by one quarter
// turn reports 90 degrees more for the same drawing, so the mounting is removed as the angle less 90 degrees per quarter turn:
// TurnClockwiseDegrees with the inverse count (k=2 is `rotation - 180.0`, the expression of before, bit for bit). The tilt and the side
// that the lens leans to are over the drawing and do not change with the count. For an odd count the stored x axis is the upright picture's
// y axis, which a tilted lens stretches differently over the drawing, so the value can differ from the upright camera's by up to
// asin(sin^2(tilt) / (1 + cos^2(tilt))) (0.0126 degrees at 1.2 degrees of tilt, 0.107 degrees at 3.5); with no tilt, or with the lean along an
// image axis, and for every even count, it does not.
[[nodiscard]] inline std::optional<CameraOrientation> CameraOrientationOfCalibratedA(
    const a0::m2::experimental::content_registration::CameraOrientation& a, a0::m2::experimental::QuarterTurns turns) {
    using namespace live_orientation_detail;
    if (!std::isfinite(a.rotation_clockwise_deg) || !std::isfinite(a.tilt_deg) || !Finite(a.lens_direction)) return std::nullopt;
    const double turn = a0::m2::experimental::TurnClockwiseDegrees(a.rotation_clockwise_deg, turns.Inverse());
    return CameraOrientation{WrapDegrees(turn), a.lens_direction, a.tilt_deg};
}
// A at calibration, for a rig with the given mounting (both counts QuarterTurnsOf(mount)).
[[nodiscard]] inline std::optional<CameraOrientation> CameraOrientationOfCalibratedA(
    const a0::m2::experimental::content_registration::CameraOrientation& a, a0::m2::experimental::MountOrientation mount) {
    return CameraOrientationOfCalibratedA(a, a0::m2::experimental::QuarterTurnsOf(mount));
}
// A at calibration straight from the calibrated projection of the profile (before any estimate exists).
[[nodiscard]] inline std::optional<CameraOrientation> CameraOrientationOfCalibratedA(const a0::m2::render::CameraProjection& camera_a,
    a0::m2::experimental::QuarterTurns turns) {
    try {
        return CameraOrientationOfCalibratedA(a0::m2::experimental::content_registration::OrientationOf(camera_a), turns);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}
[[nodiscard]] inline std::optional<CameraOrientation> CameraOrientationOfCalibratedA(const a0::m2::render::CameraProjection& camera_a,
    a0::m2::experimental::MountOrientation mount) {
    try {
        return CameraOrientationOfCalibratedA(a0::m2::experimental::content_registration::OrientationOf(camera_a),
            a0::m2::experimental::QuarterTurnsOf(mount));
    } catch (const std::exception&) {
        return std::nullopt;
    }
}
// B against A, from the estimator's relative orientation (B's turn less A's, the angle between the optical axes and the side
// that B's lens leans to from A's).
[[nodiscard]] inline std::optional<CameraOrientation> CameraOrientationOfBAgainstA(
    const a0::m2::experimental::content_registration::RelativeOrientation& relative) {
    using namespace live_orientation_detail;
    if (!std::isfinite(relative.rotation_clockwise_deg) || !std::isfinite(relative.tilt_deg) || !Finite(relative.tilt_direction)) return std::nullopt;
    return CameraOrientation{relative.rotation_clockwise_deg, relative.tilt_direction, relative.tilt_deg};
}

// B against A for B moved by `pose` (p-hat, against the calibrated pose of the profile): the same construction as the estimator's
// RegistrationResult::orientation (B's projection with the homography of the pose, OrientationOf, RelativeOrientationOf). nullopt
// when the pose is not finite or the profile's B cannot be decomposed.
[[nodiscard]] inline std::optional<CameraOrientation> CameraOrientationOfBFromPose(const a0::m2::render::DocumentRenderParameters& profile,
    const a0::m2::experimental::content_registration::PoseParameters& pose) {
    namespace cr = a0::m2::experimental::content_registration;
    try {
        const cr::PoseModel model(profile.camera_b);
        auto moved = profile.camera_b;
        moved.document_to_image = model.CameraHomography(pose);
        return CameraOrientationOfBAgainstA(cr::RelativeOrientationOf(cr::OrientationOf(profile.camera_a), cr::OrientationOf(moved)));
    } catch (const std::exception&) {
        return std::nullopt;
    }
}
// The same for a rig whose two cameras are turned by `turns` quarter turns by side (left = camera A of the profile, right = camera B).
// Each stored projection reports 90 degrees more per quarter turn of its own body, so B's turn less A's carries 90 degrees per quarter
// turn of the difference (right less left); that difference is the placement and not a turn to correct, so it is removed as A's own count
// is removed at calibration. The tilt and the side that the lens leans to are over the drawing and do not change. With the same count on
// both sides (every rig of today, normal or turned by 180 degrees) nothing is removed and the value is the one above, bit for bit. For an odd
// difference and a tilted lens the value can differ by the coupling that CameraOrientationOfCalibratedA describes.
[[nodiscard]] inline std::optional<CameraOrientation> CameraOrientationOfBFromPose(const a0::m2::render::DocumentRenderParameters& profile,
    const a0::m2::experimental::content_registration::PoseParameters& pose, const a0::m2::experimental::SideTurns& turns) {
    auto value = CameraOrientationOfBFromPose(profile, pose);
    if (!value || turns.left == turns.right) return value;
    const auto difference = turns.right - turns.left;
    value->rotation_clockwise_deg = live_orientation_detail::WrapDegrees(
        a0::m2::experimental::TurnClockwiseDegrees(value->rotation_clockwise_deg, difference.Inverse()));
    return value;
}

// B's direction against the accepted setup (p-hat less p_b, the values of OutputFrameDisplay), for a screen that wants the
// movement since the setup and not the direction against A. nullopt when there is no estimate or a value is not finite.
[[nodiscard]] inline std::optional<CameraOrientation> CameraOrientationOfEstimate(const std::optional<a0::m2::experimental::OutputFrameDisplay>& display) {
    if (!display) return std::nullopt;
    if (!std::isfinite(display->rotation_clockwise_deg) || !std::isfinite(display->lens_tilt_deg) || !live_orientation_detail::Finite(display->lens_direction))
        return std::nullopt;
    return CameraOrientationOf(*display);
}

// The sentences of the two cameras. `line` is the one line for the status row of the window; the details are for a dialog or the
// log. All of them come from TXT's CameraOrientationShortText / CameraOrientationDetailText.
struct LiveOrientationTexts {
    std::string a_short, b_short, a_detail, b_detail;
    std::string line;
};
[[nodiscard]] inline LiveOrientationTexts LiveOrientationTextsOf(const std::optional<CameraOrientation>& a, const std::optional<CameraOrientation>& b) {
    LiveOrientationTexts texts;
    texts.a_short = CameraOrientationShortText(OrientationSubject::camera_a_at_calibration, a);
    texts.b_short = CameraOrientationShortText(OrientationSubject::camera_b_against_a, b);
    texts.a_detail = CameraOrientationDetailText(OrientationSubject::camera_a_at_calibration, a);
    texts.b_detail = CameraOrientationDetailText(OrientationSubject::camera_b_against_a, b);
    texts.line = texts.a_short + " ／ " + texts.b_short;
    return texts;
}

// The code that the connection of the estimator returns while the entrance of the estimate does not exist yet (the live C is then
// drawn with the condition's fixed mapping; LiveRegistrationStateText names it).
inline constexpr std::string_view kLiveEstimatorUnavailableReason = "live-estimator-unavailable";

// The components of an estimate that are outside the condition's range, as a person reads them (codes of EnvelopeComponentCode):
// "位置・回転". A code that is not known is left out; empty when none is.
[[nodiscard]] inline std::string LiveExceededComponentsText(const std::vector<std::string>& codes) {
    std::string text;
    for (const char* code : {"position", "rotation", "tilt", "height", "surface-height", "surface-tilt"}) {
        if (std::find(codes.begin(), codes.end(), std::string(code)) == codes.end()) continue;
        const std::string_view name = std::string_view(code) == "position" ? "位置"
            : std::string_view(code) == "rotation" ? "回転"
            : std::string_view(code) == "tilt" ? "傾き"
            : std::string_view(code) == "height" ? "高さ"
            : std::string_view(code) == "surface-height" ? "紙面の高さ" : "紙面の傾き";
        text += (text.empty() ? "" : "・") + std::string(name);
    }
    return text;
}

// One sentence about what the live C is drawn with. The picture is a guide: no sentence calls it within a criterion, and none says
// that a composite cannot be saved. `live_enabled` is false when the condition has no registration.live (LiveRegistrationDisabledReason).
// `bake_failed`: the estimate in force could not be drawn (the table of B could not be made for it), so C keeps the last mapping
// that could be drawn.
[[nodiscard]] inline std::string LiveRegistrationStateText(const LiveRegistrationView& view, bool live_enabled, bool bake_failed = false) {
    if (!live_enabled) return "Cは固定の写像で描いています（映像からの合わせ込みは条件で無効です）";
    if (bake_failed && view.state != LiveRegistrationState::fixed) return "推定した位置ではCを描けませんでした。直前に描けた位置のまま表示しています";
    switch (view.state) {
    case LiveRegistrationState::tracking:
    {
        if (!view.beyond_envelope) return "Cは映像から姿勢と紙面を合わせた目安です";
        const std::string components = LiveExceededComponentsText(view.exceeded_components);
        return "Cは映像から姿勢と紙面を合わせた目安です（許容の範囲の外の値で描いています" + (components.empty() ? std::string() : "。範囲を超えた量: " + components) + "）";
    }
    case LiveRegistrationState::holding:
        return "映像から推定できないため、直前の推定を保って描いています";
    case LiveRegistrationState::fixed:
        break;
    }
    if (view.fixed_reason == "estimate-failed" &&
        std::find(view.last_failure.begin(), view.last_failure.end(), std::string(kLiveEstimatorUnavailableReason)) != view.last_failure.end())
        return "映像からの推定は未接続です（Cは条件の固定の位置で表示しています）";
    if (view.fixed_reason == "hold-expired") return "推定を保てる時間を過ぎたため、Cは固定の写像で描いています";
    if (view.fixed_reason == "estimate-failed") return "映像から推定できないため、Cは固定の写像で描いています";
    return "推定の完了を待っています（それまでCは固定の写像で描きます）";
}

// ---- The state row of the live C under the position that is confirmed once (#437 stage 1) -------------------------------------------
// The reason of an estimate that decided no position, in a few words (the first code of the estimator's own list).
[[nodiscard]] inline std::string LiveEstimateReasonText(const std::vector<std::string>& reasons) {
    const std::string reason = reasons.empty() ? std::string() : reasons.front();
    if (reason == "too-dark") return "暗すぎます";
    if (reason == "no-overlap") return "二台の重なりが足りません";
    // Q21: patterns that were there and disagreed are told apart from too few patterns by the code that the estimate's caller added after
    // counting (content_registration::ReasonsWithPatternsNote); a list without it (an older one) keeps the sentence it had.
    // too-few-points never takes this sentence, with or without the code.
    if (reason == "unique-blocks" && a0::m2::experimental::content_registration::HasPatternsDisagreeReason(reasons))
        return "模様が食い違いました";
    if (reason == "coarse-no-unique-blocks" || reason == "unique-blocks" || reason == "too-few-points") return "模様が足りません";
    if (reason == "repeating-only") return "模様が繰り返していて、位置が一つに決まりません";
    // Two near-identical hypotheses tied; the video alone did not settle on one position.
    if (reason == "coarse-ambiguous") return "映像からは、位置を一つに決めきれませんでした";
    if (reason == "coarse-inconsistent") return "大まかな位置が一致しませんでした";
    if (reason == "out-of-envelope") return "許容の範囲の外の値でした";
    if (reason == kLiveEstimatorUnavailableReason) return "映像からの推定は未接続です";
    if (reason == "bake-failed") return "推定した位置ではCを描けませんでした";
    if (reason == kLivePositionSeamOutsideOverlapReason) return "継ぎ目が重なりの外に出ます";
    if (reason == kLivePositionOutputUncoveredReason) return "合成の端に、どちらのカメラにも写っていない所が出ます";
    if (reason == "estimate-refused" || reason == "estimator-exception") return "推定の処理が途中で失敗しました";
    return "推定が確かではありません";
}
[[nodiscard]] inline std::string LivePlacementSourceText(LivePlacementSource source) {
    switch (source) {
    case LivePlacementSource::fixed_condition: return "条件の位置";
    case LivePlacementSource::auto_start: return "開始時の自動";
    case LivePlacementSource::auto_button: return "ボタンの自動";
    case LivePlacementSource::after_capture: return "撮影の後の位置";
    case LivePlacementSource::manual: return "手で直した位置";
    }
    return {};
}
// The record's difference at the seam between the estimate on the originals and the position the capture was given, said with the one phrase
// that the record's own sentence uses (SeamDifferencePhrase). `subject`: whose position the sentence is about (the JPEG's, or the live view's
// when the JPEG has the condition's own position).
[[nodiscard]] inline std::string LivePlacementSeamDifferenceText(const LivePlacementCaptureNote& note, SeamDifferenceSubject subject) {
    return SeamDifferencePhrase(note.difference_px, note.difference_pitch_mm, note.difference_beyond_range, subject);
}
// The layer 2 that the JPEG has and the live C does not draw: its largest shift when the record gave one (output px, the JPEG's pixels).
[[nodiscard]] inline std::string LivePlacementLayerTwoText(const LivePlacementCaptureNote& note) {
    if (!note.layer_two_dropped) return {};
    // A shift too small to read as a number ("最大 0.0 px") is not given as one.
    if (!note.layer_two_max_px || !std::isfinite(*note.layer_two_max_px) || *note.layer_two_max_px < 0.05) return "局所の補正はライブのCには出ません";
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << "JPEGの局所の補正（最大 " << std::fixed << std::setprecision(1) << *note.layer_two_max_px << " px）はライブのCには出ません";
    return s.str();
}
// A position corrected from the photos (#437), as the state row says it: while it waits to be drawn (the live position is about to change, so
// "the live position was not changed" is not said), and after it could not be drawn (the live C stays at the position before). Once it is drawn
// the note of the shot is gone and the row says that C is drawn with the position after the shot. Provisional wording; the warning that the
// composite may be off and the choice between shooting again and saving are not said here.
[[nodiscard]] inline std::string LivePhotoCorrectionWaitingText() {
    return "写真に合わせて直した位置をライブで描いています…";
}
[[nodiscard]] inline std::string LivePhotoCorrectionNotDrawnText() {
    return "写真に合わせて直した撮影の JPEG は、ライブで描けなかった位置で作りました。ライブは前の位置のままです";
}
// The button of the automatic estimate while a position corrected from the photos waits to be drawn: it is not accepted (provisional wording).
[[nodiscard]] inline std::string LiveEstimateRefusedByPhotoCorrectionText() {
    return "写真から直した位置をライブで描いています。描けてからもう一度押してください";
}

// The estimate just before a shot decided no position (#467): said after the shot, with the reason, in the state sentence of the live screens
// and in the result row of the camera agent (one function for both). `reasons` are the codes the estimate was refused for.
[[nodiscard]] inline std::string LiveEstimateNotDecidedBeforeCaptureText(const std::vector<std::string>& reasons) {
    return "撮影の前の自動調整は、映像から位置を決められませんでした（理由: " + LiveEstimateReasonText(reasons) + "）";
}

// What the shot did (#437): the JPEG was made with the position the live view drew, or the cheap check refused that position and the JPEG
// has the condition's own. Either way the live C keeps its position. The record's difference at the seam to the estimate on the originals is
// always said (or that the estimate was not usable). A JPEG remade with a position corrected from the photos is said without what the live C
// does with it (the state row says that from the view: LivePhotoCorrectionWaitingText, LivePhotoCorrectionNotDrawnText). A note of an older
// session (G1 to G3) is said as what it was.
[[nodiscard]] inline std::string LivePlacementCaptureText(const LivePlacementCaptureNote& note) {
    const auto layer_two = LivePlacementLayerTwoText(note);
    const bool condition = note.before_source == LivePlacementSource::fixed_condition;
    std::string text;
    if (note.level == kLiveCapturePhotoCorrectedLevel) {
        text = "写真に合わせて直した位置で JPEG を作りました";
    } else if (note.made_with_placement || note.level == kLiveCaptureConfirmedLevel) {
        text = std::string(condition ? "ライブで見ていた条件の位置" : "ライブで決めていた位置") + "で JPEG を作りました（" +
            LivePlacementSeamDifferenceText(note, SeamDifferenceSubject::used) + "）。ライブの位置は変えていません";
    } else if (note.level == "G4") {
        text = "ライブで決めていた位置では継ぎ目が重なりの外に出るか合成の端に、どちらのカメラにも写っていない所が出るため、JPEG は条件の位置で作りました。ライブは決めた位置のままです";
        if (note.difference_px) text += "（" + LivePlacementSeamDifferenceText(note, SeamDifferenceSubject::given) + "）";
    } else {
        text = "撮影の JPEG は位置合わせの段 " + note.level + " で作りました。ライブの位置は変えていません";
    }
    if (!layer_two.empty()) text += "。" + layer_two;
    if (note.estimate_not_decided) text += "。" + LiveEstimateNotDecidedBeforeCaptureText(note.estimate_not_decided_reasons);
    return text;
}

// ---- Hand steps (#437 stage 2) ------------------------------------------------------------------------------------------------------
// What a press of a hand button does, as a person sees it on C: the picture of B moves right or left, down or up, or turns clockwise or
// counter-clockwise (the arrows of the buttons say the same). The counts of the machine (HandCounts) are the displacement that the manual
// adjustment of the condition enters; what a positive count does to B's picture on C (the constants below: -1 is to the left, up and
// counter-clockwise) is turned into the buttons' and the sentences' directions once, here, and nowhere else. A smoke draws B's picture
// before and after each button and holds the constants to what is seen.
enum class LiveHandButton { left, right, up, down, turn_counter_clockwise, turn_clockwise };
inline constexpr int kLiveHandSeamDxScreenSign = -1;     // screen right = sign * counts along the seam
inline constexpr int kLiveHandSeamDyScreenSign = -1;     // screen down = sign * counts across it
inline constexpr int kLiveHandRotationScreenSign = -1;   // screen clockwise = sign * counts about the axis
// The size of one press: 12 px, 4 px or 1 px along and across the seam, 0.2, 0.05 or 0.05 degrees about the axis.
enum class LiveHandStepSize { coarse, fine, pixel };
// The name of a size in the log ("step=").
[[nodiscard]] inline const char* LiveHandStepSizeCode(LiveHandStepSize size) {
    switch (size) {
    case LiveHandStepSize::coarse: return "coarse";
    case LiveHandStepSize::fine: return "fine";
    case LiveHandStepSize::pixel: return "pixel";
    }
    return "unknown";
}
// The word of a size on the screen (UTF-8), without its amounts.
[[nodiscard]] inline std::string LiveHandStepSizeWord(LiveHandStepSize size) {
    switch (size) {
    case LiveHandStepSize::coarse: return "粗い";
    case LiveHandStepSize::fine: return "細かい";
    case LiveHandStepSize::pixel: return "最小";
    }
    return {};
}
// What one press of a switch that goes round the sizes picks next: coarse, fine, pixel and coarse again.
[[nodiscard]] inline LiveHandStepSize NextLiveHandStepSize(LiveHandStepSize size) {
    switch (size) {
    case LiveHandStepSize::coarse: return LiveHandStepSize::fine;
    case LiveHandStepSize::fine: return LiveHandStepSize::pixel;
    case LiveHandStepSize::pixel: return LiveHandStepSize::coarse;
    }
    return LiveHandStepSize::coarse;
}
// The counts of one press. A size that is not one of the three gives no counts (never the counts of another size).
[[nodiscard]] inline a0::m2::experimental::HandCounts LiveHandCountsOf(LiveHandButton button, LiveHandStepSize size) {
    namespace ex = a0::m2::experimental;
    std::int32_t seam = 0, turn = 0;
    switch (size) {
    case LiveHandStepSize::coarse: seam = ex::kHandCoarseSeamCounts; turn = ex::kHandCoarseRotationCounts; break;
    case LiveHandStepSize::fine: seam = ex::kHandFineSeamCounts; turn = ex::kHandFineRotationCounts; break;
    case LiveHandStepSize::pixel: seam = ex::kHandPixelSeamCounts; turn = ex::kHandPixelRotationCounts; break;
    }
    switch (button) {
    case LiveHandButton::right: return {seam * kLiveHandSeamDxScreenSign, 0, 0};
    case LiveHandButton::left: return {-seam * kLiveHandSeamDxScreenSign, 0, 0};
    case LiveHandButton::down: return {0, seam * kLiveHandSeamDyScreenSign, 0};
    case LiveHandButton::up: return {0, -seam * kLiveHandSeamDyScreenSign, 0};
    case LiveHandButton::turn_clockwise: return {0, 0, turn * kLiveHandRotationScreenSign};
    case LiveHandButton::turn_counter_clockwise: return {0, 0, -turn * kLiveHandRotationScreenSign};
    }
    return {};
}
// The same for a caller that chooses between the fine step and the coarse one only.
[[nodiscard]] inline a0::m2::experimental::HandCounts LiveHandCountsOf(LiveHandButton button, bool fine) {
    return LiveHandCountsOf(button, fine ? LiveHandStepSize::fine : LiveHandStepSize::coarse);
}
// The amounts entered so far as the picture of B moves on C: to the right, downward, clockwise. Pixels are the JPEG's, degrees are degrees.
struct LiveHandScreenMove { double right_px{}, down_px{}, clockwise_deg{}; };
[[nodiscard]] inline LiveHandScreenMove LiveHandScreenMoveOf(const a0::m2::experimental::HandCounts& counts) {
    const auto values = a0::m2::experimental::HandValuesOf(counts);
    return {values.seam_dx_px * kLiveHandSeamDxScreenSign, values.seam_dy_px * kLiveHandSeamDyScreenSign, values.rotation_deg * kLiveHandRotationScreenSign};
}
namespace live_hand_detail {
inline std::string Fixed(double value, int digits) {
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << std::fixed << std::setprecision(digits) << value;
    return s.str();
}
inline std::string Amount(double value, const char* positive, const char* negative, const char* unit, int digits) {
    if (value == 0.0) return std::string("0 ") + unit;
    return std::string(value > 0 ? positive : negative) + " " + Fixed(std::abs(value), digits) + " " + unit;
}
}
// "左右 右へ 12 px・上下 上へ 4 px・回り 時計回りに 0.05°": the sum of the amounts, a zero as 0.
[[nodiscard]] inline std::string LiveHandMovesText(const a0::m2::experimental::HandCounts& counts) {
    using namespace live_hand_detail;
    const auto move = LiveHandScreenMoveOf(counts);
    return "左右 " + Amount(move.right_px, "右へ", "左へ", "px", 0) + "・上下 " + Amount(move.down_px, "下へ", "上へ", "px", 0) + "・回り " +
        (move.clockwise_deg == 0.0 ? std::string("0°") : std::string(move.clockwise_deg > 0 ? "時計回りに " : "反時計回りに ") + Fixed(std::abs(move.clockwise_deg), 2) + "°");
}
// One live pixel of C is this many pixels of the JPEG (the grid's pitch over the raster's pitch); the hand steps are counted in the JPEG's.
// The pitch of the live grid in millimetres over the raster's pitch (25.4 / dpi); 0 when either is not a positive number.
[[nodiscard]] inline double LivePixelInOutputPxOf(double grid_pitch_mm, double raster_dpi) {
    if (!std::isfinite(grid_pitch_mm) || !(grid_pitch_mm > 0) || !std::isfinite(raster_dpi) || !(raster_dpi > 0)) return 0;
    return grid_pitch_mm / (25.4 / raster_dpi);
}
// The first sentence of LiveHandScaleText alone, for a host that has no "拡大確認・再Merge" (the operator app): empty when the value is unknown.
[[nodiscard]] inline std::string LiveHandScaleFirstText(double live_pixel_in_output_px) {
    if (!std::isfinite(live_pixel_in_output_px) || !(live_pixel_in_output_px > 0)) return {};
    return "ライブの 1 画素は撮影の約 " + live_hand_detail::Fixed(live_pixel_in_output_px, 1) + " 画素に当たります。";
}
// The development preview's sentence: the first sentence and what to do for a finer fit there (the window has the button).
[[nodiscard]] inline std::string LiveHandScaleText(double live_pixel_in_output_px) {
    const auto first = LiveHandScaleFirstText(live_pixel_in_output_px);
    if (first.empty()) return {};
    return first + "細かく合わせる時は、撮影してから「拡大確認・再Merge」で見てください";
}
// Why a press changed nothing, in words that say what to do next. `placement_beyond_envelope`: P itself is outside the pose envelope (an
// estimate was applied beyond it), so a step that leaves it outside is refused for that reason. `bake_failed`: the last bake of P failed.
// An accepted press has no refusal text (empty). `estimate_button`: the host has the button "自動調整" (the development preview); a host without it (the
// operator app) is not told to press it.
[[nodiscard]] inline std::string LiveHandRefusalText(const LiveHandResult& result, bool placement_beyond_envelope = false, bool bake_failed = false,
    bool estimate_button = true) {
    const std::string kept = "位置は変えていません";
    switch (result.outcome) {
    case LiveHandOutcome::accepted: return {};
    case LiveHandOutcome::refused_not_configured: return "ライブが始まっていないので、位置を動かせません";
    case LiveHandOutcome::refused_capturing: return "撮影中は位置を動かせません。撮影が終わると動かせます";
    case LiveHandOutcome::refused_stopped: return "ライブを止めている間は位置を動かせません。「ライブ再開」を押してから動かしてください";
    case LiveHandOutcome::refused_not_drawn:
        if (bake_failed && !estimate_button) return "ライブの合成がまだ確定した位置で描けていないので、位置を動かせません。ライブを止めて再開してください";
        return bake_failed ? "ライブの合成がまだ確定した位置で描けていないので、位置を動かせません。［自動調整］を押すか、ライブを止めて再開してください"
                           : "位置を画面に描いている途中です。描き終わるまで少し待ってから押してください";
    case LiveHandOutcome::refused_zero: return "動かす量が 0 です。" + kept;
    case LiveHandOutcome::refused_range: return "これ以上は動かせません（入れた量が大きすぎます）。" + kept;
    case LiveHandOutcome::refused_envelope: {
        const std::string components = LiveExceededComponentsText(result.exceeded);
        if (placement_beyond_envelope)
            return std::string("今の位置は範囲の外で、この押し方では範囲の内に入りません。範囲の外の位置を直すのは") +
                (estimate_button ? "［自動調整］か校正の取り直しです。" : "校正の取り直しです。") + kept;
        return "範囲の端です。これ以上は動かせません" + (components.empty() ? std::string() : "（超える項目: " + components + "）") +
            "。設置が動いた時は、校正の取り直しが要ります。" + kept;
    }
    case LiveHandOutcome::refused_cover:
        if (!result.seam_covered) return "この位置では継ぎ目が重なりの外に出るため、動かせません。" + kept;
        if (!result.output_covered) return "この位置では合成の端に、どちらのカメラにも写っていない所が出るため、動かせません。" + kept;
        return "この位置では合成が成り立たないため、動かせません。" + kept;
    case LiveHandOutcome::refused_unsolvable: return "この量では位置を計算できないため、動かせません。向きや刻みを変えて試してください。" + kept;
    case LiveHandOutcome::refused_error: return "位置の確かめでエラーが起きたため、動かせません（詳細はログ）。" + kept;
    case LiveHandOutcome::refused_stale: return "押している間に位置が変わったので、反映しませんでした。もう一度押してください";
    }
    return {};
}
// The state row while a hand press is being checked (the check of a full-size position takes a moment), and what the presses that came
// meanwhile are going to do.
[[nodiscard]] inline std::string LiveHandBusyText(unsigned queued_presses) {
    std::string text = "押したことを受け付けました。位置を確かめています…";
    if (queued_presses) text += "（続けて押した " + std::to_string(queued_presses) + " 回分は、確かめが終わってからまとめて入れます）";
    return text;
}
// While no check runs and a run of waiting presses waits for the screen to be drawn with the position before them: what the state row says.
[[nodiscard]] inline std::string LiveHandWaitingText(unsigned queued_presses) {
    return "押したことを受け付けました。前の位置を描き終えてから、まとめて入れます（" + std::to_string(queued_presses) + " 回分）";
}
// A check refused the press: what was waiting behind it goes too, and the position stays as it was.
[[nodiscard]] inline std::string LiveHandQueueDroppedText(unsigned queued_presses) {
    return queued_presses ? "続けて押した " + std::to_string(queued_presses) + " 回分も反映していません" : std::string();
}
// The notice after a refusal, and the sentence about the presses that waited behind it, as two sentences.
[[nodiscard]] inline std::string LiveHandRefusalWithQueueText(const std::string& refusal, unsigned queued_presses) {
    const auto queue = LiveHandQueueDroppedText(queued_presses);
    return queue.empty() ? refusal : refusal + "。" + queue;
}
[[nodiscard]] inline std::string LiveHandDroppedByCaptureText() {
    return "撮影を頼んだので、確かめの途中だった手の押下は捨てました。位置は撮影の前のままです";
}
// Presses that waited to be checked were dropped without a check refusing them (Live stopped, the position was not drawn in time, a new session began):
// how many, and where the position stays. When Live stopped, what to do next is said too.
[[nodiscard]] inline std::string LiveHandQueueLostText(unsigned presses, bool live_stopped = false) {
    std::string text = "押した " + std::to_string(presses) + " 回分は反映していません。この分では位置を変えていません";
    if (live_stopped) text += "。「ライブ再開」を押してから、もう一度押してください";
    return text;
}
// A pair capture was asked for while presses were not in the position yet (a check ran, they waited, or their position was not drawn): the capture is
// taken with the position that is drawn, and they are not in it. Said when it is asked for, and in the row of the capture's result. One camera's capture
// does not hold the position (a check that runs goes on and its press is entered): its result row says the first sentence only.
[[nodiscard]] inline std::string LiveCaptureUnenteredAskText(unsigned presses) {
    return "（撮影の直前に押した手の押下 " + std::to_string(presses) + " 回分は、入れずに撮ります）";
}
[[nodiscard]] inline std::string LiveCaptureUnenteredResultText(unsigned presses, bool pair = true) {
    std::string text = "撮影の直前に押した手の押下 " + std::to_string(presses) + " 回分は入っていません";
    if (pair) text += "。JPEG とライブは、撮影の前の位置のままです";
    return text;
}
// The button of the automatic estimate while a hand check runs or presses wait: it is not accepted (what was pressed goes in first).
[[nodiscard]] inline std::string LiveEstimateRefusedByHandText() {
    return "手で動かしている途中です。動き終わってから押してください";
}

// How a press of a hand button is taken (the window's thread). One check runs at a time, and a check is made against the picture that is on the screen
// (the machine refuses one made against a picture that is not drawn with P), so a press is checked at once only when nothing is in the way:
//  - start: nothing runs, nothing waits, and the screen is drawn with P (or Live is stopped, a capture holds P, the bake of P failed, or the picture is
//    not drawn with a P that the window did not get from a hand press: the machine refuses it and the sentence says why);
//  - queue: a check runs or a run waits, or the position that a hand press of the window was given is not on the screen yet (it waits to be drawn, or it
//    is P but the picture was not drawn with it). The press is added to the ones that wait, and their sum is checked once the screen is drawn with P;
//  - refuse_capturing: a capture holds P while a check still runs: the press is refused here (it cannot be started and would only be dropped later).
// A picture that is not drawn with P for any other reason (an estimate's position, a shot's, a session that began, a table that was laid again) is
// refused by the machine with "drawing now": a press made against the picture before it must not be added on top of a position that it did not see.
enum class LiveHandPressRoute { start, queue, refuse_capturing };
struct LiveHandPressContext {
    bool busy{false};            // a check runs, or a run waits to be started
    bool hand_wanted{false};     // an accepted position waits to be drawn
    bool drawn{false};           // the picture on the screen was drawn with a table baked for P
    bool hand_undrawn{false};    // a check of the window was accepted and the screen was not drawn with its position yet (the window's mark)
    bool bake_failed{false};     // the last bake of P failed (a wait would not end)
    bool capturing{false};       // a pair capture holds P
    bool live_running{false};    // Live runs and is not stopping
};
[[nodiscard]] inline LiveHandPressRoute RouteLiveHandPress(const LiveHandPressContext& context) {
    if (context.busy) return context.capturing ? LiveHandPressRoute::refuse_capturing : LiveHandPressRoute::queue;
    if (!context.live_running || context.capturing || context.bake_failed) return LiveHandPressRoute::start;
    if (context.hand_wanted || (!context.drawn && context.hand_undrawn)) return LiveHandPressRoute::queue;
    return LiveHandPressRoute::start;
}
[[nodiscard]] inline std::string_view LiveHandPressRouteCode(LiveHandPressRoute route) {
    switch (route) {
    case LiveHandPressRoute::start: return "start";
    case LiveHandPressRoute::queue: return "queue";
    case LiveHandPressRoute::refuse_capturing: return "refuse-capturing";
    }
    return {};
}
// A check that was refused because something moved while it ran: is its amount checked again (with what waits) or is it refused with the sentence?
// Stale (P or the hand position that waits changed): again. Not drawn: again only when the check began with the screen drawn with P and P is the same
// one now (the table was laid again), never when it began against a picture that was not drawn with P (an estimate's position came in
// between) or when P is another one (what the press saw is gone).
struct LiveHandRetryContext {
    LiveHandOutcome outcome{LiveHandOutcome::accepted};
    bool bake_failed{false};
    bool began_drawn{false};           // the screen was drawn with P when the check began
    std::uint64_t serial_at_begin{0};  // P's serial when it began
    std::uint64_t serial_now{0};
};
[[nodiscard]] inline bool LiveHandCheckIsEnteredAgain(const LiveHandRetryContext& context) {
    if (context.outcome == LiveHandOutcome::refused_stale) return true;
    if (context.outcome == LiveHandOutcome::refused_not_drawn)
        return !context.bake_failed && context.began_drawn && context.serial_at_begin == context.serial_now;
    return false;
}
[[nodiscard]] inline std::string LiveHandWithdrewEstimateText() {
    return "自動調整の途中だったので、その結果は使いません。手で直した位置を優先します";
}
[[nodiscard]] inline std::string LiveHandBecameConditionText() {
    return "手で動かした結果が条件の位置に戻ったので、手で直した印は消えます";
}
// What the button "back to automatic" says (#437; LivePlacementMachine::ReturnToAutomatic). `photo_corrected_waiting`: a position corrected from
// the photos waits to be drawn. `returning`: a hand position whose sum is 0 waits to be drawn (P goes back already, so a refusal for nothing
// entered must not say that nothing was entered). `bake_failed`: the last bake of P failed. The button is not pressed through while a hand check
// runs or presses wait: LiveEstimateRefusedByHandText says that. `estimate_button`: the host has the button "自動調整" (the development preview); a host
// without it (the operator app) is not told to press it.
[[nodiscard]] inline std::string LiveReturnToAutomaticText(const LiveHandResult& result, bool photo_corrected_waiting = false, bool returning = false,
    bool bake_failed = false, bool estimate_button = true) {
    switch (result.outcome) {
    case LiveHandOutcome::accepted: return "手で直す前の位置に戻します";
    case LiveHandOutcome::refused_not_configured: return "ライブが始まっていないので、自動に戻せません";
    case LiveHandOutcome::refused_capturing: return "撮影中は自動に戻せません。撮影が終わってから押してください";
    case LiveHandOutcome::refused_stopped: return "ライブを止めている間は自動に戻せません。「ライブ再開」を押してから押してください";
    case LiveHandOutcome::refused_not_drawn:
        if (photo_corrected_waiting) return LiveEstimateRefusedByPhotoCorrectionText();
        if (bake_failed && !estimate_button) return "ライブの合成がまだ確定した位置で描けていないので、自動に戻せません。ライブを止めて再開してください";
        return bake_failed ? "ライブの合成がまだ確定した位置で描けていないので、自動に戻せません。［自動調整］を押すか、ライブを止めて再開してください"
                           : "位置を画面に描いている途中です。描き終わるまで少し待ってから押してください";
    case LiveHandOutcome::refused_zero:
        return returning ? "手で直す前の位置に戻している途中です。描き終わるまで少し待ってください"
                         : "手で動かした位置ではないので、自動に戻すものはありません。位置は変えていません";
    case LiveHandOutcome::refused_range: return "手で動かした量が大きすぎて、自動に戻せません。位置は変えていません";
    default: return LiveHandRefusalText(result, false, bake_failed, estimate_button);
    }
}

// The button of the automatic estimate while a capture holds the position, or while an estimate runs (#467: a press that finds an estimate
// running says so and what to do; the shot is not stopped).
[[nodiscard]] inline std::string LiveEstimateRefusedText(LiveAskResult result) {
    switch (result) {
    case LiveAskResult::accepted: return {};
    case LiveAskResult::busy: return "自動調整は実行中です。終わるまで待ってから撮影してください";
    case LiveAskResult::disabled: return "この固定の合成条件では、映像からの自動調整は無効です";
    case LiveAskResult::capturing: return "撮影中は［自動調整］を押せません。撮影が終わってから押してください";
    }
    return {};
}
// A pair capture that was not started because the position is not drawn yet (or no session began), and what to do.
[[nodiscard]] inline std::string LiveCaptureRefusalText(LiveCaptureAdmission admission, bool bake_failed = false) {
    switch (admission) {
    case LiveCaptureAdmission::accepted: return {};
    case LiveCaptureAdmission::not_configured: return "ライブが始まっていないので、両台撮影を始められません";
    case LiveCaptureAdmission::already_capturing: return "前の撮影の結果を待っています。終わるまで、もう一度押さないでください";
    case LiveCaptureAdmission::not_drawn:
        return bake_failed ? "ライブの合成がまだ確定した位置で描けていないので、撮影できません。［自動調整］を押すか、ライブを止めて再開してください"
                           : "ライブの合成がまだ確定した位置で描けていないので、撮影できません。少し待ってからもう一度押してください";
    }
    return {};
}

// The screen is still drawn with the condition's table (a session just began, or a shot just ended) and the table of the position is not baked yet.
[[nodiscard]] inline std::string LiveNotDrawnYetText() {
    return "ライブの合成は、まだ確定した位置で描けていません。描き終わるまで、撮影と手の操作は少し待ってください";
}

// The amounts of a position that a person set by hand, in one sentence. The state row says it and so does the window that opens a saved review
// (the record's manual amounts are the same counts).
[[nodiscard]] inline std::string LiveHandSumText(const std::optional<a0::m2::experimental::HandCounts>& entered) {
    if (!entered) return "手で直しました（Bの絵の動きの合計は不明です）。";
    return "手で直しました（Bの絵の動きの合計: " + LiveHandMovesText(*entered) + "。px は撮影の JPEG の画素です）。";
}

// What the state row says of a position that a person set by hand: the amounts, what the shot did with it, and the way back to an estimate.
[[nodiscard]] inline std::string LiveManualStateText(const LivePlacementView& view) {
    std::string text = LiveHandSumText(view.hand_entered);
    if (view.capture && view.capture->level == kLiveCaptureConfirmedLevel)
        text += "手で直した位置で JPEG を作りました（" + LivePlacementSeamDifferenceText(*view.capture, SeamDifferenceSubject::used) + "）。ライブは手で直した位置のままです";
    else if (view.capture && view.capture->level == "G4") {
        text += "手で直した位置では継ぎ目が重なりの外に出るか合成の端に、どちらのカメラにも写っていない所が出るため、JPEG は条件の位置で作りました。ライブは手で直した位置のままです";
        if (view.capture->difference_px) text += "（" + LivePlacementSeamDifferenceText(*view.capture, SeamDifferenceSubject::given) + "）";
    } else
        text += "この位置で撮影します";
    if (view.live_enabled) text += "。自動で測り直すには［自動調整］を押してください（手で直した位置は置き換わります）";
    return text;
}

// One sentence about what the live C is drawn with, and what the last estimate came to. The picture is a guide: no sentence calls it within a
// criterion, and none says that a composite cannot be saved. `bake_failed`: the position in force could not be drawn (the table of B could not
// be made for it), so C keeps the last mapping that could.
namespace live_state_detail {
// The sentence of a position that the video could not decide (#445), in three parts. The first says what happened and what stays. The second
// says what the shot does after the capture: a position corrected from the photos only where the condition has the lower limit of that
// correction and the position was not set by hand (a hand position is never corrected), otherwise only the seam difference measured from the
// photos. The third names the button only where the button works (the condition has a live estimate).
inline std::string NotDecidedText(const LivePlacementView& view, bool photo_correction_offered) {
    std::string text = "映像からは位置を合わせ直せませんでした（理由: " + LiveEstimateReasonText(view.last_failure) + "）。いまの位置のまま撮影できます（出どころ: " +
        LivePlacementSourceText(view.source) + "）。";
    text += photo_correction_offered && view.source != LivePlacementSource::manual
        ? "撮影の後、写真でずれが大きいと分かった時は、写真から位置を直します。"
        : "撮影の後、写真でつなぎ目のずれを測って結果に出します。";
    if (view.live_enabled) text += "図面の模様が写る所で［自動調整］を押すと、もう一度合わせます。";
    return text;
}
inline std::string Body(const LivePlacementView& view, bool bake_failed, bool photo_correction_offered) {
    // The button is refused when the condition has no registration.live, so it is named only when it works.
    const std::string hint = view.live_enabled ? "。図面を入れ替えた時は［自動調整］を押してください" : std::string();
    if (view.capturing) return "撮影中は位置を動かせません。撮影が終わると動かせます";
    if (view.activity != LivePlacementActivity::idle) return "自動合成中です…";
    // A position corrected from the photos waits to be drawn: the live position is about to become it.
    if (view.photo_corrected_wanted) return LivePhotoCorrectionWaitingText();
    if (view.hand_wanted && !bake_failed) return "手で直した位置を描いています…";
    if (bake_failed) return view.source == LivePlacementSource::after_capture ? "撮影JPEGの位置ではCを描けませんでした。直前に描けた位置のまま表示しています"
                          : view.source == LivePlacementSource::manual      ? "手で直した位置ではCを描けませんでした。直前に描けた位置のまま表示しています"
                                                                              : "推定した位置ではCを描けませんでした。直前に描けた位置のまま表示しています";
    if (view.outcome == LivePlacementOutcomeKind::not_decided) return NotDecidedText(view, photo_correction_offered);
    if (view.source == LivePlacementSource::manual) return LiveManualStateText(view);
    // A position corrected from the photos that could not be drawn: the JPEG of that shot has it, the live C the position before.
    if (view.photo_corrected_not_drawn) return LivePhotoCorrectionNotDrawnText() + hint;
    // A shot leaves the position and its source (#437); what it did is said until the position changes.
    if (view.capture) return LivePlacementCaptureText(*view.capture) + hint;
    if (view.hand_returned)
        return "手で動かした量が 0 に戻ったので、手で直す前の位置に戻しました" + hint;
    if (!view.live_enabled && view.source == LivePlacementSource::fixed_condition) return "Cは固定の写像で描いています（映像からの合わせ込みは条件で無効です）";
    if (view.outcome == LivePlacementOutcomeKind::placed) {
        const bool button = view.outcome_ask && *view.outcome_ask == LiveEstimateAsk::button;
        std::string text = std::string("位置を確定しました（自動・") + (button ? "ボタン" : "開始時");
        if (view.beyond_envelope) {
            const std::string components = LiveExceededComponentsText(view.exceeded_components);
            text += "。許容の範囲の外の値で描いています" + (components.empty() ? std::string() : "。範囲を超えた量: " + components);
        }
        return text + "）" + hint;
    }
    if (view.source == LivePlacementSource::after_capture) return "Cは撮影の後の位置で描いています" + hint;
    // #471: the condition's own position is one that a person kept as the calibration. It is not moved until a person asks.
    if (view.condition_kept_by_hand)
        return std::string("Cは手で合わせて校正に入れた位置で描いています") +
            (view.live_enabled ? "。自動では動かしません。映像から合わせ直す時は［自動調整］を押してください" : "");
    return "Cは条件の位置で描いています" + hint;
}
}
// `photo_correction_offered`: the condition has the lower limit of the correction from the photos (registration.photo_correction), which is what the
// sentence of an undecided position says of the shot after the capture. The hosts that take the photo correction at a pair capture pass it from the condition.
[[nodiscard]] inline std::string LivePlacementStateText(const LivePlacementView& view, bool bake_failed = false, bool photo_correction_offered = false) {
    std::string text = live_state_detail::Body(view, bake_failed, photo_correction_offered);
    // A condition that changed after a hand step: the hand-set position is gone and, when the condition has a live estimate, one estimate is asked
    // for (said in front of the rest).
    if (view.hand_discarded_by_condition)
        text = std::string("固定の合成条件が変わったので、手で直した位置を捨て、新しい条件の位置に戻しました。") + (view.live_enabled && !view.condition_kept_by_hand ? "自動調整を 1 回行います。" : "") + text;
    return text;
}
// The state sentence only when something happened to P that the person is told (#437): a pair capture holds it, a position corrected from the photos or a
// hand position waits to be drawn, the bake of P failed, a corrected position could not be drawn, a shot left its note, the hand sum came back to 0 or the
// condition dropped the hand position. Empty otherwise, so a host that makes no estimate (a camera agent with no estimate connected) does not say the sentences that the window
// keeps in its state row at all times ("Cは条件の位置で描いています" and the like). The words are LivePlacementStateText's: the same branch of it is taken, in
// the same order, and the sentence of a branch that is no event is left out.
[[nodiscard]] inline std::string LivePlacementEventText(const LivePlacementView& view, bool bake_failed = false, bool photo_correction_offered = false) {
    bool event = false;
    if (view.capturing) event = true;
    else if (view.activity != LivePlacementActivity::idle) event = false;
    else if (view.photo_corrected_wanted) event = true;
    else if (view.hand_wanted && !bake_failed) event = true;
    else if (bake_failed) event = true;
    else if (view.outcome == LivePlacementOutcomeKind::not_decided) event = false;
    else if (view.source == LivePlacementSource::manual) event = view.capture.has_value();   // the sentence of a hand position holds the shot's note
    else if (view.photo_corrected_not_drawn) event = true;
    else if (view.capture) event = true;
    else if (view.hand_returned) event = true;
    // What LivePlacementStateText puts in front of the branch's sentence (the dropped hand position) is an event of its own.
    const std::string body = live_state_detail::Body(view, bake_failed, photo_correction_offered);
    const std::string full = LivePlacementStateText(view, bake_failed, photo_correction_offered);
    return full.substr(0, full.size() - body.size()) + (event ? body : std::string());
}

// The state row when the registration of the live C could not be set up for the session (C is the condition's fixed mapping).
[[nodiscard]] inline std::string LiveRegistrationStartFailedText() {
    return "映像からの合わせ込みを始められませんでした（Cは条件の固定の位置で表示しています）";
}

// The row under the title of C: what the cameras face. B is the value against A now; A is the value at calibration.
[[nodiscard]] inline std::string LiveOrientationRowText(const LiveOrientationTexts& texts) {
    return "カメラの向き（Bは、Aに対する今の値）　" + texts.line;
}
}
