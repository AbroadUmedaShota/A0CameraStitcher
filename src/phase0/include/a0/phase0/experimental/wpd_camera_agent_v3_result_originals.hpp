#pragma once

// The answer to the optional operation `resultOriginals` of `a0.camera-agent.wpd-dual.v3` (#458: whether the saved originals of the result on
// the screen may be output as they are, for a result that has no composite). The operation takes no field and changes nothing in the Agent,
// and the Agent sends nothing to a camera to answer it. The answer says whether the originals of the result that `state` shows are offered
// and, when they are, names the run of that result, lists those originals (the camera, the SHA-256 and the size of each, as the result's
// `images` give them) and carries the name of the button and the sentence under it.
//
// It is not a choice of the result: the choices of `state` are a table of three words that an old screen refuses to read otherwise, and this
// operation is read apart, so that a screen that does not read it is not told of it and an Agent that does not offer it refuses it with
// UnsupportedOperation. `state`, `hello` and the result are not changed by it.
//
// The originals are offered when the result shown has no composite (its kind is OriginalsOnly) and holds one or two images, every one of
// them an original. The reason does not matter (a pair that could not be composed, a capture of one camera, a calibration that was decided).
// A result with a composite is output with the output of its composite, and a result without a photo offers nothing.
//
// A path is never in the answer: the screen finds the saved files by the run and the camera, and checks each against the size and the SHA-256
// of the answer. Like the other headers of the agreement, this one only reads and writes bytes; a value that breaks a rule is not sent (the
// writer throws instead). The run id and the digests are never logged.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultResultOriginals) is in wpd_camera_agent_protocol_v3.hpp with the success code of every operation.

// The originals of the answer: one or two (the two bodies of the rig, one image for each).
inline constexpr std::size_t kWpdAgentV3ResultOriginalsMaxImages = 2;

// The answer to resultOriginals (#458). When not offered: no run, no original and no sentence. When offered: the run of the result, its
// originals in the order and with the values of the result's images, and the two sentences.
struct WpdAgentV3ResultOriginals {
    bool offered{false};
    std::optional<std::string> run_id;
    std::vector<WpdAgentV3Image> originals;
    std::string label;
    std::string note;
    friend bool operator==(const WpdAgentV3ResultOriginals& left, const WpdAgentV3ResultOriginals& right) {
        if (left.offered != right.offered || left.run_id != right.run_id || left.label != right.label || left.note != right.note ||
            left.originals.size() != right.originals.size()) {
            return false;
        }
        for (std::size_t index = 0; index < left.originals.size(); ++index) {
            const auto& a = left.originals[index];
            const auto& b = right.originals[index];
            if (a.role != b.role || a.camera_alias != b.camera_alias || a.sha256 != b.sha256 || a.bytes != b.bytes) return false;
        }
        return true;
    }
};

// ---------------------------------------------------------------------------
// The sentences
// ---------------------------------------------------------------------------

// The name of the button and the sentence under it are made here and nowhere else: the Agent calls these, and the screen shows what it is
// given. Neither names a camera, a path, a time or a run (IsWpdAgentV3DisplayText), and neither says that the picture is good or aligned.
namespace result_originals_text {

// The name of the button that outputs the saved originals.
inline constexpr std::string_view kLabel = "元の画像を出力する";

// The sentence under the button: what is output, and that it is not the joined picture.
inline constexpr std::string_view kNote = "撮ったままの元の画像を出力します。つないだ画像ではありません";

} // namespace result_originals_text

// ---------------------------------------------------------------------------
// The checks that the answer decides alone (shared with the writer, so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_result_originals_detail {

// The rules that need no list of cameras: nullptr when the answer keeps them, else the first it breaks.
//   1. Not offered: no run, no original, no sentence.
//   2. Offered: a run id, one or two originals, a name and a sentence that may be shown.
//   3. Every original has the role Original, a camera, a 64-digit SHA-256 and a size of 1 to kWpdAgentV3MaxCounter; no camera is named twice.
[[nodiscard]] inline const char* CheckShape(const WpdAgentV3ResultOriginals& answer) {
    if (!answer.offered) {
        if (answer.run_id.has_value() || !answer.originals.empty() || !answer.label.empty() || !answer.note.empty()) {
            return "an answer that is not offered has no run, no original and no sentence";
        }
        return nullptr;
    }
    if (!answer.run_id.has_value() || !IsWpdAgentV3RunId(*answer.run_id)) return "the run id does not have the form run-<digits>-<digits>";
    if (answer.originals.empty() || answer.originals.size() > kWpdAgentV3ResultOriginalsMaxImages) {
        return "an answer that is offered lists one or two originals";
    }
    std::unordered_set<std::string> cameras;
    for (const WpdAgentV3Image& image : answer.originals) {
        if (image.role != WpdAgentV3ImageRole::Original) return "an image of the answer is not an original";
        if (!image.camera_alias.has_value()) return "an original does not name its camera";
        if (!IsWpdAgentV3Sha256(image.sha256)) return "an original digest is not a hex string of the right length";
        if (image.bytes < 1U || image.bytes > kWpdAgentV3MaxCounter) return "an original size is out of range";
        if (!cameras.insert(*image.camera_alias).second) return "two originals name the same camera";
    }
    if (!IsWpdAgentV3DisplayText(answer.label) || !IsWpdAgentV3DisplayText(answer.note)) return "the name or the sentence of the button is not allowed";
    return nullptr;
}

} // namespace wpd_agent_v3_result_originals_detail

// nullptr when the answer keeps the rules of CheckShape and every camera it names is one of `registered_aliases` (the cameras of `hello`),
// else the first rule it breaks. The sentences name no value.
[[nodiscard]] inline const char* CheckWpdAgentV3ResultOriginals(
    const WpdAgentV3ResultOriginals& answer, const std::vector<std::string>& registered_aliases) {
    if (const char* reason = wpd_agent_v3_result_originals_detail::CheckShape(answer)) return reason;
    for (const WpdAgentV3Image& image : answer.originals) {
        if (std::ranges::find(registered_aliases, *image.camera_alias) == registered_aliases.end()) {
            return "an original names a camera that is not listed";
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// What the Agent offers for a result
// ---------------------------------------------------------------------------

// The answer for the result that `state` shows (`shown`; none when no result is shown). The originals are offered when the result has no
// composite (OriginalsOnly) and holds one or two images, each an original with its camera; the purpose of the capture does not matter. A result
// with a composite, a result without a photo, a failed capture without a saved original and no result at all offer nothing. The answer is
// never one that CheckWpdAgentV3ResultOriginals refuses: an image that would make it so makes the answer "not offered".
[[nodiscard]] inline WpdAgentV3ResultOriginals ResultOriginalsOf(const std::optional<WpdAgentV3Result>& shown) {
    if (!shown || shown->kind != WpdAgentV3ResultKind::OriginalsOnly) return {};
    WpdAgentV3ResultOriginals answer;
    answer.offered = true;
    answer.run_id = shown->run_id;
    answer.originals = shown->images;
    answer.label = std::string(result_originals_text::kLabel);
    answer.note = std::string(result_originals_text::kNote);
    if (wpd_agent_v3_result_originals_detail::CheckShape(answer) != nullptr) return {};
    return answer;
}

// ---------------------------------------------------------------------------
// The writer
// ---------------------------------------------------------------------------

// The whole response, success true, resultCode "ResultOriginals", payload
// {"offered":bool,"runId":string|null,"originals":[{"cameraAlias":..,"sha256":..,"bytes":..}],"label":string,"note":string}: always these five
// items. Throws (RequireBuild) when CheckWpdAgentV3ResultOriginals fails against `registered_aliases`, so that the client never reads what it must
// refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3ResultOriginalsResponse(
    std::string_view request_id, const WpdAgentV3ResultOriginals& answer, const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3ResultOriginals(answer, registered_aliases) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultResultOriginals);
    output += answer.offered ? "{\"offered\":true" : "{\"offered\":false";
    output += ",\"runId\":" + (answer.run_id.has_value() ? Quote(*answer.run_id) : std::string("null"));
    output += ",\"originals\":[";
    for (std::size_t index = 0; index < answer.originals.size(); ++index) {
        const WpdAgentV3Image& image = answer.originals[index];
        if (index != 0) output += ',';
        output += "{\"cameraAlias\":" + Quote(*image.camera_alias);
        output += ",\"sha256\":" + Quote(image.sha256);
        output += ",\"bytes\":" + Number(image.bytes) + "}";
    }
    output += "],\"label\":" + Quote(answer.label);
    output += ",\"note\":" + Quote(answer.note) + "}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

} // namespace a0::phase0::experimental
