#pragma once

// The answer to the optional operation `resultAdjust` of `a0.camera-agent.wpd-dual.v3` (#445: the hand adjustment of the result screen,
// which makes the composite again from the two saved photos with a position the person moved by hand). The operation takes no field and
// changes nothing in the Agent. The answer tells which result the rest belongs to (its run and its version), whether the adjustment is
// offered for it, what the Agent is doing (nothing, making the composite again, or the last remake failed), the number a press must
// send back (`adjustSerial`), the amount entered so far as a sentence, the sentences to show, and which of the four buttons (a step,
// back to no hand amount, make the composite again, keep the position as the calibration, #471) may be pressed now.
//
// The press (`AdjustResult`) and the version of a result (`revision`) are not here: their fields are in wpd_camera_agent_protocol_v3.hpp,
// which this header builds on and does not change. Like the v3 header, this one only reads and writes bytes: the sentences are made by
// the caller (the functions of `result_adjust_text` below are the one place that words them), and a value that breaks a rule is not
// sent (the writer throws instead). A sentence never names a camera alias and is at most kWpdAgentMaxTextBytes long
// (IsWpdAgentV3DisplayText). A screen shows the answer as it is: it computes no amount and makes no sentence.
//
// The checks here are the ones the answer decides alone. Whether a press is really allowed now is not tied to a state: `resultAdjust`
// and `state` are read apart and may be read at different moments, so a press that the Agent refuses with a code of the press is not a
// broken agreement.

#include "a0/m2/experimental/confirmed_position.hpp"
#include "a0/phase0/experimental/live_registration_display.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultResultAdjust) and the action of the press (WpdAgentV3ResultAdjustAction) are in
// wpd_camera_agent_protocol_v3.hpp with the success code of every operation.

enum class WpdAgentV3ResultAdjustStatus { Idle, Remaking, Failed };
inline constexpr std::array<std::string_view, 3> kWpdAgentV3ResultAdjustStatusNames{"idle", "remaking", "failed"};
[[nodiscard]] constexpr std::string_view WpdAgentV3ResultAdjustStatusName(WpdAgentV3ResultAdjustStatus status) noexcept {
    return wpd_agent_v3_detail::NameIn(kWpdAgentV3ResultAdjustStatusNames, status);
}
[[nodiscard]] constexpr std::optional<WpdAgentV3ResultAdjustStatus> WpdAgentV3ResultAdjustStatusFromName(std::string_view name) noexcept {
    return wpd_agent_v3_detail::FromNameIn<WpdAgentV3ResultAdjustStatus>(kWpdAgentV3ResultAdjustStatusNames, name);
}

struct WpdAgentV3ResultAdjustAllowed {
    bool step{false};
    bool reset{false};
    bool remake{false};
    // #471: the position that the hand amount gives may be kept as the calibration (the press AdjustResult with the action keep).
    bool keep{false};
    friend bool operator==(const WpdAgentV3ResultAdjustAllowed&, const WpdAgentV3ResultAdjustAllowed&) = default;
};

// The answer to resultAdjust (#445). run_id and revision are there together, for the result of the state's capture; both are empty
// when there is no ended result. revision is the version on the screen: 1 for the capture's own composite.
struct WpdAgentV3ResultAdjust {
    std::optional<std::string> run_id;
    std::optional<std::uint32_t> revision;
    bool available{false};
    WpdAgentV3ResultAdjustStatus status{WpdAgentV3ResultAdjustStatus::Idle};
    std::uint32_t adjust_serial{0};
    std::string entered;
    std::vector<std::string> rows;
    WpdAgentV3ResultAdjustAllowed allowed;
    friend bool operator==(const WpdAgentV3ResultAdjust&, const WpdAgentV3ResultAdjust&) = default;
};

// ---------------------------------------------------------------------------
// The checks that the answer decides alone (shared with the writer, so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

// nullptr when the answer keeps the rules below, else the first rule it breaks.
//   1. run_id and revision are there together or not at all; run_id is a run id and revision is 1 to kWpdAgentV3MaxResultRevision.
//   2. Without a result: not available, idle, no entered amount, no row, nothing allowed.
//   3. Not available: idle, no entered amount, nothing allowed.
//   4. While the composite is made again nothing is allowed.
//   5. adjustSerial is 0 to kWpdAgentV3MaxCounter.
//   6. entered and every row are sentences that may be shown; there are at most kWpdAgentV3MaxRows rows.
[[nodiscard]] inline const char* CheckWpdAgentV3ResultAdjust(const WpdAgentV3ResultAdjust& answer) {
    if (answer.run_id.has_value() != answer.revision.has_value()) return "the run and the version of the answer are there together or not at all";
    if (answer.run_id.has_value()) {
        if (!IsWpdAgentV3RunId(*answer.run_id)) return "the run id does not have the form run-<digits>-<digits>";
        if (*answer.revision < 1U || *answer.revision > kWpdAgentV3MaxResultRevision) return "the version of the answer is out of range";
    }
    if (WpdAgentV3ResultAdjustStatusName(answer.status).empty()) return "the status of the answer is unknown";
    const bool nothing_allowed = !answer.allowed.step && !answer.allowed.reset && !answer.allowed.remake && !answer.allowed.keep;
    if (!answer.run_id.has_value()) {
        if (answer.available || answer.status != WpdAgentV3ResultAdjustStatus::Idle || !answer.entered.empty() || !answer.rows.empty() ||
            !nothing_allowed) {
            return "an answer without a result offers nothing and says nothing";
        }
    }
    if (!answer.available) {
        if (answer.status != WpdAgentV3ResultAdjustStatus::Idle || !answer.entered.empty() || !nothing_allowed) {
            return "an answer that is not available is idle, enters nothing and allows nothing";
        }
    }
    if (answer.status == WpdAgentV3ResultAdjustStatus::Remaking && !nothing_allowed) return "a button is allowed while the composite is made again";
    if (answer.adjust_serial > kWpdAgentV3MaxCounter) return "the adjust serial is out of range";
    if (!IsWpdAgentV3DisplayText(answer.entered, true)) return "the entered amount is not allowed";
    if (answer.rows.size() > kWpdAgentV3MaxRows) return "there are more rows than the limit";
    for (const std::string& row : answer.rows) {
        if (!IsWpdAgentV3DisplayText(row)) return "a row is not allowed";
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The writer
// ---------------------------------------------------------------------------

// The whole response, success true, resultCode "ResultAdjust". Throws (RequireBuild) when CheckWpdAgentV3ResultAdjust fails, so that the
// client never reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3ResultAdjustResponse(std::string_view request_id, const WpdAgentV3ResultAdjust& answer) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3ResultAdjust(answer) == nullptr);
    const auto flag = [](bool value) { return value ? "true" : "false"; };
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultResultAdjust);
    output += "{\"runId\":" + (answer.run_id.has_value() ? Quote(*answer.run_id) : std::string("null"));
    output += ",\"revision\":" + (answer.revision.has_value() ? Number(*answer.revision) : std::string("null"));
    output += ",\"available\":" + std::string(flag(answer.available));
    output += ",\"status\":" + Quote(WpdAgentV3ResultAdjustStatusName(answer.status));
    output += ",\"adjustSerial\":" + Number(answer.adjust_serial);
    output += ",\"entered\":" + Quote(answer.entered);
    output += ",\"rows\":[";
    for (std::size_t index = 0; index < answer.rows.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(answer.rows[index]);
    }
    output += "],\"allowed\":{\"step\":" + std::string(flag(answer.allowed.step));
    output += ",\"reset\":" + std::string(flag(answer.allowed.reset));
    output += ",\"remake\":" + std::string(flag(answer.allowed.remake));
    output += ",\"keep\":" + std::string(flag(answer.allowed.keep)) + "}}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

// ---------------------------------------------------------------------------
// The sentences
// ---------------------------------------------------------------------------

// Every sentence of the hand adjustment of the result screen is made here and nowhere else: the Agent calls these functions, and the
// screen shows what it is given. The hand amount is said as the live view says it (LiveHandMovesText), and the refusal of a step as the
// live view says it (LiveHandRefusalText).
namespace result_adjust_text {

// Why a remake failed, said in RemakeFailedText. Never an exception's own words (they can carry a path).
enum class RemakeFailure { prior_changed, composite_unavailable, write_failed, internal };

// The heading of the hand adjustment: said whenever it is offered.
[[nodiscard]] inline std::string HeadingText() {
    return "つなぎ目が合っていない時だけ、位置を手で直して作り直せます";
}

// The scope of the hand adjustment: said right after the heading, whenever it is offered (#456). It is the second row of an offered answer.
// `keep_offered` (#471): this Agent can keep the position as the calibration, and the sentence says which button makes the position the one
// of the next captures and of the live view.
[[nodiscard]] inline std::string OnlyThisSheetText(bool keep_offered = false) {
    if (keep_offered)
        return "この手直しは、この 1 枚だけに使います。次の撮影とライブの映像にも使う時は、［この位置を校正に入れる］を押してください";
    return "この手直しは、この 1 枚だけに使います。次の撮影には使いません";
}

// ---- The keeping of the position as the calibration (#471) ----

// Why a keep did not place a revision, said in KeepFailedText. Never an exception's own words (they can carry a path).
enum class KeepFailure { outside_range, not_covered, same_position, unreadable, write_failed, may_be_written };

// While the keep runs: also the reason that a button cannot be pressed meanwhile.
[[nodiscard]] inline std::string KeepingText() {
    return "この位置を校正に入れています…（カメラは使いません）";
}

// The position on the screen is the one that was kept: said while the amount entered is the amount that was kept.
[[nodiscard]] inline std::string KeptText() {
    return "この位置を校正に入れました。次の撮影とライブの映像は、この位置で合わせます（手で合わせた校正です。確かめの撮影はしていません）";
}

[[nodiscard]] inline std::string KeepFailedText(KeepFailure failure) {
    switch (failure) {
    case KeepFailure::outside_range:
        return "この位置は校正で使える範囲の外のため、校正に入れられませんでした。矢印で戻すか、「設置・校正」で校正し直してください";
    case KeepFailure::not_covered:
        return "この位置では 2 台の写真が用紙の全体に届かないため、校正に入れられませんでした。矢印で戻すか、カメラの向きを直してください";
    case KeepFailure::same_position: return "この位置は今の校正と同じです。校正は変えていません";
    case KeepFailure::unreadable:
        return "今の校正の記録を読めなかったため、校正に入れられませんでした。もう一度押してください。続く時は「設置・校正」で校正し直してください";
    case KeepFailure::write_failed:
        return "校正の記録を書けませんでした。校正は変わっていません。もう一度押してください";
    case KeepFailure::may_be_written:
        return "校正の記録を書いている途中で止まりました。校正に入ったか確かめられません。次の撮影の合成で位置を確かめてください";
    }
    return "校正の記録を書けませんでした。校正は変わっていません。もう一度押してください";
}

// The result was made with a placement of the two cameras that has no calibration of its own: a position cannot be kept on it.
[[nodiscard]] inline std::string KeepNeedsCalibrationText() {
    return "この並び・向きではまだ校正していないため、この位置は校正に入れられません。先に「設置・校正」で 1 回校正してください";
}

// The composite was made with a slope of the paper that the live view or the photos gave. The keep puts the paper's height into the position
// and cannot put the slope into it: said when the kept position is farther than this from the drawn one somewhere along the seam (half of
// the smallest step of the arrows).
inline constexpr double kKeptDifferenceSaidPx = 0.5;
[[nodiscard]] inline std::string KeepPositionOnlyText() {
    return "この合成は、用紙の傾きも合わせて作っています。傾きの分は校正に入らないため、つなぎ目の上や下の端は、次の撮影で少し違って見えることがあります";
}

// The amount entered so far on the result screen: the sum of the steps taken from the position that the capture's own composite was made
// with. A remake does not set it back to zero (the remade version is made with this whole amount, and later steps are added to it); only
// the reset, or steps that add up to nothing, bring it back to "none".
[[nodiscard]] inline std::string EnteredText(const a0::m2::experimental::HandCounts& delta) {
    if (delta.IsZero()) return "手直し: なし";
    return "手直し: " + LiveHandMovesText(delta);
}

// Why a step changed nothing: the sentence of the live view for the same refusal. `result` is the answer of the check of that step.
[[nodiscard]] inline std::string StepRefusedText(const LiveHandResult& result) {
    return LiveHandRefusalText(result, false, false, false);
}

// The same, said when the steps pressed behind the refused one were dropped (#446): they are not entered, and how many they were. With
// none dropped it is the sentence of StepRefusedText.
[[nodiscard]] inline std::string StepsDroppedText(const LiveHandResult& result, std::uint32_t dropped) {
    if (dropped == 0U) return StepRefusedText(result);
    return StepRefusedText(result) + "（続けて押した残りの " + std::to_string(dropped) + " 回は入れていません）";
}

// While the check of a step runs (no press waits behind it).
[[nodiscard]] inline std::string CheckingText() {
    return LiveHandBusyText(0);
}

// The first part of the sentence of a remake that runs, without the time: also the reason that a button cannot be pressed meanwhile.
[[nodiscard]] inline std::string RemakingReasonText() {
    return "保存した 2 枚の写真から作り直しています（カメラは使いません）";
}

[[nodiscard]] inline std::string RemakingText(std::uint32_t elapsed_seconds) {
    return RemakingReasonText() + "… " + std::to_string(elapsed_seconds) + " 秒";
}

// The words of the four reasons of a failed remake. Nothing else is said about a failure: an exception's own words can carry a path.
[[nodiscard]] inline std::string RemakeFailureReasonText(RemakeFailure failure) {
    switch (failure) {
    case RemakeFailure::prior_changed: return "保存した写真か記録が撮影の時と違います";
    case RemakeFailure::composite_unavailable: return "合成を作れませんでした";
    case RemakeFailure::write_failed: return "記録を書けませんでした";
    case RemakeFailure::internal: return "内部のエラーです（詳細はログ）";
    }
    return "内部のエラーです（詳細はログ）";
}

[[nodiscard]] inline std::string RemakeFailedText(RemakeFailure failure) {
    return "作り直せませんでした（理由: " + RemakeFailureReasonText(failure) + "）。前の合成はそのまま残っています";
}

// A composite that the adjustment is not offered for (no position at the capture, or the position of a result of a calibration).
[[nodiscard]] inline std::string NotOfferedText() {
    return "この合成は手直しの対象外です（撮影の時に位置が決まっていなかったため）。撮り直す前に、ライブの映像で位置を直してください";
}

// The calibration is not the one of the capture any more: the photos cannot be put together with another calibration.
[[nodiscard]] inline std::string ConditionChangedText() {
    return "校正が撮影の時と変わったため、作り直せません。撮り直してください";
}

} // namespace result_adjust_text

} // namespace a0::phase0::experimental
