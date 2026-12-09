#pragma once

// The answer to the optional operation `oneCameraCapture` of `a0.camera-agent.wpd-dual.v3` (#351: the capture of one camera of the
// operator app). The operation takes no field and changes nothing in the Agent. The answer lists the cameras that a capture of one
// camera may be asked for, and for each the sentence of its button. The button is the one place that says which camera a press
// shoots, so its sentence names that camera by its alias, and no other.
//
// Whether the button may be pressed now, and why not, is not in this answer. It is the CapturePair row of the presses and the
// `capture.allowed` of a state: a press of CaptureOne is judged by the same rule as the capture of a pair, with the same codes, so
// the screen shows the one reason it already shows for the pair capture. Copying it here would give two answers that can differ.
//
// The press that asks for the capture (CaptureOne) and the `oneCamera` field of the result are not here: they are in
// wpd_camera_agent_protocol_v3.hpp, which this header builds on and does not change. Like that header, this one only reads and writes
// bytes. It does not know a camera or a command: the sentences are made by the caller, and an answer that breaks a rule is not sent
// (the writer throws instead). A sentence is at most kWpdAgentMaxTextBytes long and follows the rules of a sentence that may name
// an alias (IsWpdAgentV3Text).

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultOneCameraCapture) is in wpd_camera_agent_protocol_v3.hpp with the success code of every
// operation.

struct WpdAgentV3OneCameraButton {
    std::string alias;
    // The sentence of the button of this camera. It names this camera and no other, and is not empty.
    std::string button;
};

struct WpdAgentV3OneCameraCapture {
    // The cameras that may be asked for, once each, in the order of hello. At least one and at most kWpdAgentMaxCameras.
    std::vector<WpdAgentV3OneCameraButton> cameras;
};

namespace wpd_agent_v3_one_camera_detail {

// True when the text names a camera alias (the form `CAM-` and a letter, in any case) at least once and every such name is exactly
// `alias`. A button that says another camera, or says the alias in another case, is the wrong button.
[[nodiscard]] inline bool TextNamesOnlyAlias(std::string_view text, std::string_view alias) {
    const auto lower = [&text](std::size_t at) {
        const char c = text[at];
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    };
    const auto is_letter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    bool named = false;
    for (std::size_t index = 0; index + 4U < text.size(); ++index) {
        if (lower(index) == 'c' && lower(index + 1U) == 'a' && lower(index + 2U) == 'm' && text[index + 3U] == '-' &&
            is_letter(text[index + 4U])) {
            if (text.substr(index, 5U) != alias) return false;
            named = true;
        }
    }
    return named;
}

} // namespace wpd_agent_v3_one_camera_detail

// The rules of the answer that the answer decides alone: the number of cameras, the shape of each alias, each camera once, and the
// sentence of each button. Null when the answer keeps them; otherwise the first rule it breaks. That the cameras are cameras of hello,
// in its order, is for the reader, which has hello.
[[nodiscard]] inline const char* CheckWpdAgentV3OneCameraCapture(const WpdAgentV3OneCameraCapture& answer) {
    if (answer.cameras.empty() || answer.cameras.size() > kWpdAgentMaxCameras) return "the number of cameras is out of range";
    std::unordered_set<std::string> aliases;
    for (const WpdAgentV3OneCameraButton& camera : answer.cameras) {
        if (!IsWpdAgentCameraAlias(camera.alias)) return "a camera alias has the wrong shape";
        if (!aliases.insert(camera.alias).second) return "a camera is given twice";
        if (!IsWpdAgentV3Text(camera.button)) return "a button sentence is not allowed";
        if (!wpd_agent_v3_one_camera_detail::TextNamesOnlyAlias(camera.button, camera.alias)) {
            return "a button sentence does not name its own camera and no other";
        }
    }
    return nullptr;
}

// The answer to `oneCameraCapture`. Throws WpdAgentBuildError when the answer breaks a rule of CheckWpdAgentV3OneCameraCapture, so that
// the client never reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3OneCameraCaptureResponse(
    std::string_view request_id, const WpdAgentV3OneCameraCapture& answer) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3OneCameraCapture(answer) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultOneCameraCapture);
    output += "{\"cameras\":[";
    for (std::size_t index = 0; index < answer.cameras.size(); ++index) {
        const WpdAgentV3OneCameraButton& camera = answer.cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias) + ",\"button\":" + Quote(camera.button) + "}";
    }
    output += "]}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

} // namespace a0::phase0::experimental
