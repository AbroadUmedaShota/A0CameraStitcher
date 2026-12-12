#pragma once

// The answer to the optional operation `resultPreview` of `a0.camera-agent.wpd-dual.v3` (#446: a preview of the three crops of the seam,
// drawn again from the two saved photos for the hand amount entered on the result screen, shown before the composite is made again with
// the button of #445). The operation changes nothing in the Agent. The request names the crop it asks for (`slot`: top, middle, bottom,
// or null for the state only) and the number of the preview the screen waits for (`previewSerial`); the answer tells which result the
// rest belongs to (its run and its version), the number of the preview it speaks of, what the Agent is doing (nothing to show, reading
// the saved photos, drawing, showing, or failed), the sentences to show, and, only when the preview is shown, the crop that was asked
// for as a picture.
//
// A preview is display only. It is never saved, never output and never a record, and it is not the composite that the version on the
// screen holds; the sentences say so. The picture of a crop is carried by this answer (the seam view carries none, it opens the saved
// JPEG), so the answer is held to the limits of every picture of the pipe: a JPEG of at most kWpdAgentMaxFrameBytes, a side of at most
// kWpdAgentMaxFrameDimension. The width and the height of the crop are the size of the JPEG (the Agent keeps that; the check here does not
// open the JPEG).
//
// The request (its fields, their types and ranges) and the operation's names are in wpd_camera_agent_protocol_v3.hpp, which this header
// builds on and does not change. Like the v3 header, this one only reads and writes bytes: the sentences are made by the caller (the
// functions of `result_preview_text` below are the one place that words them), and a value that breaks a rule is not sent (the writer
// throws instead). A sentence never names a camera alias and is at most kWpdAgentMaxTextBytes long (IsWpdAgentV3DisplayText). A screen
// shows the answer as it is: it computes no sentence and draws no crop of its own.
//
// The checks here are the ones the answer decides alone. Whether the number of the answer is the number that was asked for, and whether
// the crop is the crop that was asked for, are the Agent's to keep and the client's to compare: the answer does not carry the request.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultResultPreview) and the operation (WpdAgentV3Operation::ResultPreview) are in
// wpd_camera_agent_protocol_v3.hpp with the success code of every operation.

enum class WpdAgentV3ResultPreviewStatus { None, Loading, Drawing, Shown, Failed };
inline constexpr std::array<std::string_view, 5> kWpdAgentV3ResultPreviewStatusNames{"none", "loading", "drawing", "shown", "failed"};
[[nodiscard]] constexpr std::string_view WpdAgentV3ResultPreviewStatusName(WpdAgentV3ResultPreviewStatus status) noexcept {
    return wpd_agent_v3_detail::NameIn(kWpdAgentV3ResultPreviewStatusNames, status);
}
[[nodiscard]] constexpr std::optional<WpdAgentV3ResultPreviewStatus> WpdAgentV3ResultPreviewStatusFromName(std::string_view name) noexcept {
    return wpd_agent_v3_detail::FromNameIn<WpdAgentV3ResultPreviewStatus>(kWpdAgentV3ResultPreviewStatusNames, name);
}

// One crop of the preview: where it is in the saved picture (the place of the crop of the seam view of the same version, field for
// field) and the picture of it. `place.width` and `place.height` are the size of the JPEG.
struct WpdAgentV3ResultPreviewCrop {
    WpdAgentV3SeamViewCrop place;
    std::string jpeg;
};

// The answer to resultPreview (#446). run_id and revision are there together, for the result of the state's capture; both are empty when
// there is no ended result. revision is the version on the screen (the saved composite the preview is compared with). preview_serial is
// the number of the preview that the status and the crop speak of.
struct WpdAgentV3ResultPreview {
    std::optional<std::string> run_id;
    std::optional<std::uint32_t> revision;
    std::uint32_t preview_serial{0};
    WpdAgentV3ResultPreviewStatus status{WpdAgentV3ResultPreviewStatus::None};
    std::vector<std::string> rows;
    std::optional<WpdAgentV3ResultPreviewCrop> crop;
};

// ---------------------------------------------------------------------------
// The checks that the answer decides alone (shared with the writer, so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_detail {

// nullptr when the crop keeps the rules, else the first rule it breaks.
[[nodiscard]] inline const char* CheckResultPreviewCrop(const WpdAgentV3ResultPreviewCrop& crop) {
    const auto& place = crop.place;
    if (WpdAgentV3SeamCropSlotName(place.slot).empty()) return "the slot of the preview crop is not in the table";
    if (place.width < 1U || place.width > kWpdAgentMaxFrameDimension || place.height < 1U || place.height > kWpdAgentMaxFrameDimension) {
        return "the size of the preview crop is out of range";
    }
    if (place.left > kWpdAgentV3SeamViewMaxDimension || place.top > kWpdAgentV3SeamViewMaxDimension ||
        static_cast<std::uint64_t>(place.left) + place.width > kWpdAgentV3SeamViewMaxDimension ||
        static_cast<std::uint64_t>(place.top) + place.height > kWpdAgentV3SeamViewMaxDimension) {
        return "the place of the preview crop is out of range";
    }
    if (place.seam_index >= place.width) return "the seam column of the preview crop is outside the crop";
    if (!IsWpdAgentV3DisplayText(place.label)) return "the label of the preview crop is not allowed";
    const std::string& jpeg = crop.jpeg;
    if (jpeg.size() < 4U || jpeg.size() > kWpdAgentMaxFrameBytes) return "the picture of the preview crop is empty or larger than the limit";
    const auto byte = [&jpeg](std::size_t index) { return static_cast<unsigned char>(jpeg[index]); };
    if (byte(0) != 0xFFU || byte(1) != 0xD8U || byte(jpeg.size() - 2U) != 0xFFU || byte(jpeg.size() - 1U) != 0xD9U) {
        return "the picture of the preview crop does not start with SOI and end with EOI";
    }
    return nullptr;
}

} // namespace wpd_agent_v3_detail

// nullptr when the answer keeps the rules below, else the first rule it breaks.
//   1. run_id and revision are there together or not at all; run_id is a run id and revision is 1 to kWpdAgentV3MaxResultRevision.
//   2. Without a result: nothing to show (none), no row and no crop.
//   3. previewSerial is 0 to kWpdAgentV3MaxCounter.
//   4. Every row is a sentence that may be shown; there are at most kWpdAgentV3MaxRows rows.
//   5. A crop is there only when the status is shown. Its place is inside the saved picture's limits, its seam column inside it, its
//      label a sentence that may be shown, and its picture a JPEG (SOI first, EOI last) of at most kWpdAgentMaxFrameBytes; the width
//      and the height of the crop are at most kWpdAgentMaxFrameDimension.
[[nodiscard]] inline const char* CheckWpdAgentV3ResultPreview(const WpdAgentV3ResultPreview& answer) {
    if (answer.run_id.has_value() != answer.revision.has_value()) return "the run and the version of the answer are there together or not at all";
    if (answer.run_id.has_value()) {
        if (!IsWpdAgentV3RunId(*answer.run_id)) return "the run id does not have the form run-<digits>-<digits>";
        if (*answer.revision < 1U || *answer.revision > kWpdAgentV3MaxResultRevision) return "the version of the answer is out of range";
    }
    if (WpdAgentV3ResultPreviewStatusName(answer.status).empty()) return "the status of the answer is unknown";
    if (!answer.run_id.has_value()) {
        if (answer.status != WpdAgentV3ResultPreviewStatus::None || !answer.rows.empty() || answer.crop.has_value()) {
            return "an answer without a result shows nothing and says nothing";
        }
    }
    if (answer.preview_serial > kWpdAgentV3MaxCounter) return "the preview serial is out of range";
    if (answer.rows.size() > kWpdAgentV3MaxRows) return "there are more rows than the limit";
    for (const std::string& row : answer.rows) {
        if (!IsWpdAgentV3DisplayText(row)) return "a row is not allowed";
    }
    if (answer.crop.has_value()) {
        if (answer.status != WpdAgentV3ResultPreviewStatus::Shown) return "a crop is there while no preview is shown";
        if (const char* reason = wpd_agent_v3_detail::CheckResultPreviewCrop(*answer.crop)) return reason;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The writer
// ---------------------------------------------------------------------------

// The whole response, success true, resultCode "ResultPreview". Throws (RequireBuild) when CheckWpdAgentV3ResultPreview fails, so that
// the client never reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3ResultPreviewResponse(std::string_view request_id, const WpdAgentV3ResultPreview& answer) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3ResultPreview(answer) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultResultPreview);
    output += "{\"runId\":" + (answer.run_id.has_value() ? Quote(*answer.run_id) : std::string("null"));
    output += ",\"revision\":" + (answer.revision.has_value() ? Number(*answer.revision) : std::string("null"));
    output += ",\"previewSerial\":" + Number(answer.preview_serial);
    output += ",\"status\":" + Quote(WpdAgentV3ResultPreviewStatusName(answer.status));
    output += ",\"rows\":[";
    for (std::size_t index = 0; index < answer.rows.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(answer.rows[index]);
    }
    output += "],\"crop\":";
    if (answer.crop.has_value()) {
        const auto& place = answer.crop->place;
        const std::string& jpeg = answer.crop->jpeg;
        const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(jpeg.data()), jpeg.size());
        output += "{\"slot\":" + Quote(WpdAgentV3SeamCropSlotName(place.slot));
        output += ",\"left\":" + Number(place.left) + ",\"top\":" + Number(place.top);
        output += ",\"width\":" + Number(place.width) + ",\"height\":" + Number(place.height);
        output += ",\"seamIndex\":" + Number(place.seam_index) + ",\"label\":" + Quote(place.label);
        output += ",\"frameBytes\":" + std::to_string(jpeg.size());
        output += ",\"frameBase64\":" + Quote(EncodeWpdAgentBase64(bytes)) + "}";
    } else {
        output += "null";
    }
    output += "}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

// ---------------------------------------------------------------------------
// The sentences
// ---------------------------------------------------------------------------

// Every sentence of the preview of the result screen is made here and nowhere else: the Agent calls these functions, and the screen shows
// what it is given. The sentence of a step that was refused and the sentence of a calibration that changed are the ones of
// result_adjust_text (StepRefusedText, StepsDroppedText, ConditionChangedText), and the sentence of a check that runs is the one of the live
// view (LiveHandBusyText): they are not made again here.
namespace result_preview_text {

// Why a preview could not be drawn, said in FailedText. Never an exception's own words (they can carry a path).
enum class Failure { photos_changed, memory, internal };

// The preview is shown, and says that it is not saved: the output stays the version `saved_revision`.
[[nodiscard]] inline std::string ShownText(std::uint32_t saved_revision) {
    return "下見です。まだ保存していません（出力されるのは版 " + std::to_string(saved_revision) +
           " のままです）。［作り直す］を押すと、この位置で合成を作って保存します";
}

// A preview is being drawn. `previous_shown`: a preview of an earlier position is on the screen meanwhile.
[[nodiscard]] inline std::string DrawingText(bool previous_shown) {
    return previous_shown ? "下見を描き直しています。いま見えているのは前の位置の下見です" : "下見を描いています…";
}

// The two saved photos are read for the first preview of a result.
[[nodiscard]] inline std::string LoadingText() {
    return "保存した 2 枚の写真を読み込んでいます（初めの 1 回だけ）…";
}

// The two saved photos are read again for the same result (they were let go of since they were first read).
[[nodiscard]] inline std::string ReloadingText() {
    return "保存した 2 枚の写真をもう一度読み込んでいます…";
}

// The words of the three reasons of a failed preview. Nothing else is said about a failure: an exception's own words can carry a path.
[[nodiscard]] inline std::string FailureReasonText(Failure failure) {
    switch (failure) {
    case Failure::photos_changed: return "保存した写真が撮影の時と違います";
    case Failure::memory: return "メモリが足りません";
    case Failure::internal: return "内部のエラーです（詳細はログ）";
    }
    return "内部のエラーです（詳細はログ）";
}

[[nodiscard]] inline std::string FailedText(Failure failure) {
    return "下見を描けませんでした（理由: " + FailureReasonText(failure) + "）。保存した合成はそのままです";
}

// No preview is shown: the crops are the ones of the saved composite of the version `revision`.
[[nodiscard]] inline std::string SavedText(std::uint32_t revision) {
    return "保存した合成（版 " + std::to_string(revision) + "）のつなぎ目です";
}

// The composite made again at the position of the preview may have the correction from the photos at work (a hand amount that is back at
// zero on a position that was not set by hand), which the preview does not run: the two can differ a little.
[[nodiscard]] inline std::string PhotoCorrectionMayDifferText() {
    return "この位置で作り直すと写真からの直しが働くため、下見と少し違う合成になることがあります";
}

} // namespace result_preview_text

} // namespace a0::phase0::experimental
