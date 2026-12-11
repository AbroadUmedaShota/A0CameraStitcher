#pragma once

// The answer to the optional operation `afArea` of `a0.camera-agent.wpd-dual.v3` (#351, #426: the move of the AF area from the
// camera-by-camera picture of the operator app). The operation takes no field and changes nothing in the Agent. The answer tells, for
// each camera in the order of hello, which frame the rectangles belong to, whether a click may be sent and why not, the sentences
// of the focus line and of the AF area, and the two rectangles: the frame the camera reported (green) and the place that was asked
// for (red). The rectangles are pixels of the JPEG of that frame, so a screen draws them over the picture as they are.
//
// The press that moves the area (MoveAfArea) is not here: its fields are in wpd_camera_agent_protocol_v3.hpp, which this header builds
// on and does not change. Like the v3 header, this one only reads and writes bytes. It does not know the AF area, the header words of
// the Live View, a camera or a command: the sentences and the rectangles are made by the caller, and a value that breaks a rule is not
// sent (the writer throws instead). A sentence never names a camera alias and is at most kWpdAgentMaxTextBytes long
// (IsWpdAgentV3DisplayText).
//
// The checks here are the ones the answer decides alone. Whether a click is really allowed now is not tied to a state: `afArea` and
// `state` are read apart and may be read at different moments, so a click that the Agent refuses with a code of the focus presses is
// not a broken agreement.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultAfArea) is in wpd_camera_agent_protocol_v3.hpp with the success code of every operation.

// A rectangle in pixels of the JPEG of a frame: x and y are the left and top edge, inside the picture.
struct WpdAgentV3AfRect {
    std::uint32_t x{0};
    std::uint32_t y{0};
    std::uint32_t width{0};
    std::uint32_t height{0};
    friend bool operator==(const WpdAgentV3AfRect&, const WpdAgentV3AfRect&) = default;
};

struct WpdAgentV3AfAreaCamera {
    std::string alias;
    // The frame the rectangles and the click belong to: its number (1 to 2,147,483,647) and the size of its JPEG (1 to
    // kWpdAgentMaxFrameDimension). All three are 0 when the Agent has no frame of the camera yet.
    std::uint32_t frame_number{0};
    std::uint32_t frame_width{0};
    std::uint32_t frame_height{0};
    // Whether the screen may send a MoveAfArea press for this camera, and the reason when it may not: the reason is non-empty exactly
    // when the click is not allowed. A click is never allowed without a frame.
    bool click_allowed{false};
    std::string click_reason;
    // The sentence of the focus line while the area moves, and the sentence of the state of the AF area. Either may be empty.
    std::string line;
    std::string status;
    // The frame the camera reported (green) and the place that was asked for (red). Each is there only with a frame and is inside it.
    std::optional<WpdAgentV3AfRect> reported;
    std::optional<WpdAgentV3AfRect> requested;
};

struct WpdAgentV3AfArea {
    // The sentence the screen shows where the merged picture is on the screen and the area cannot be moved on it. It is not empty.
    std::string merged_hint;
    // One entry for each camera of hello, in its order.
    std::vector<WpdAgentV3AfAreaCamera> cameras;
};

// ---------------------------------------------------------------------------
// The checks that the answer decides alone (shared with the writer, so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_af_area_detail {

// A rectangle is inside the picture of its frame: at least one pixel wide and high, and not past the right or the bottom edge.
[[nodiscard]] inline bool RectInside(const WpdAgentV3AfRect& rect, std::uint32_t frame_width, std::uint32_t frame_height) noexcept {
    return rect.width >= 1U && rect.height >= 1U && rect.x < frame_width && rect.y < frame_height &&
           rect.width <= frame_width - rect.x && rect.height <= frame_height - rect.y;
}

[[nodiscard]] inline const char* CheckCamera(const WpdAgentV3AfAreaCamera& camera) {
    if (!IsWpdAgentCameraAlias(camera.alias)) return "a camera alias has the wrong shape";
    const bool has_frame = camera.frame_number != 0U;
    if (camera.frame_number > kWpdAgentV3MaxCounter) return "a frame number is out of range";
    if (has_frame) {
        if (camera.frame_width < 1U || camera.frame_width > kWpdAgentMaxFrameDimension ||
            camera.frame_height < 1U || camera.frame_height > kWpdAgentMaxFrameDimension) {
            return "the size of a frame is out of range";
        }
    } else if (camera.frame_width != 0U || camera.frame_height != 0U) {
        return "a camera without a frame has a frame size";
    }
    if (!IsWpdAgentV3DisplayText(camera.click_reason, true)) return "a click reason is not allowed";
    if (camera.click_allowed != camera.click_reason.empty()) return "the click reason is there exactly when the click is not allowed";
    if (camera.click_allowed && !has_frame) return "a click is allowed without a frame";
    if (!IsWpdAgentV3DisplayText(camera.line, true)) return "a focus line is not allowed";
    if (!IsWpdAgentV3DisplayText(camera.status, true)) return "an AF area sentence is not allowed";
    if (camera.reported.has_value() && (!has_frame || !RectInside(*camera.reported, camera.frame_width, camera.frame_height))) {
        return "the reported rectangle is not inside the frame";
    }
    if (camera.requested.has_value() && (!has_frame || !RectInside(*camera.requested, camera.frame_width, camera.frame_height))) {
        return "the requested rectangle is not inside the frame";
    }
    return nullptr;
}

} // namespace wpd_agent_v3_af_area_detail

// The rules of the answer that the answer decides alone: the shapes and ranges, the sentences, the reason of a click that is not
// allowed, and the rectangles inside their frame. Null when the answer keeps them; otherwise the first rule it breaks. That the
// cameras are the cameras of hello, in its order, is for the reader, which has hello.
[[nodiscard]] inline const char* CheckWpdAgentV3AfArea(const WpdAgentV3AfArea& af_area) {
    if (!IsWpdAgentV3DisplayText(af_area.merged_hint)) return "the hint for the merged picture is not allowed";
    if (af_area.cameras.empty() || af_area.cameras.size() > kWpdAgentMaxCameras) return "the number of cameras is out of range";
    std::unordered_set<std::string> aliases;
    for (const WpdAgentV3AfAreaCamera& camera : af_area.cameras) {
        if (const char* reason = wpd_agent_v3_af_area_detail::CheckCamera(camera)) return reason;
        if (!aliases.insert(camera.alias).second) return "a camera is given twice";
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The writer
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_af_area_detail {

inline void AppendRect(std::string& output, const std::optional<WpdAgentV3AfRect>& rect) {
    using namespace wpd_agent_v3_detail;
    if (!rect.has_value()) {
        output += "null";
        return;
    }
    output += "{\"x\":" + Number(rect->x);
    output += ",\"y\":" + Number(rect->y);
    output += ",\"width\":" + Number(rect->width);
    output += ",\"height\":" + Number(rect->height) + "}";
}

} // namespace wpd_agent_v3_af_area_detail

// The answer to `afArea`. Throws WpdAgentBuildError when the answer breaks a rule of CheckWpdAgentV3AfArea, so that the client never
// reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3AfAreaResponse(std::string_view request_id, const WpdAgentV3AfArea& af_area) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3AfArea(af_area) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultAfArea);
    output += "{\"mergedHint\":" + Quote(af_area.merged_hint);
    output += ",\"cameras\":[";
    for (std::size_t index = 0; index < af_area.cameras.size(); ++index) {
        const WpdAgentV3AfAreaCamera& camera = af_area.cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias);
        output += ",\"frameNumber\":" + Number(camera.frame_number);
        output += ",\"frameWidth\":" + Number(camera.frame_width);
        output += ",\"frameHeight\":" + Number(camera.frame_height);
        output += ",\"click\":{\"allowed\":";
        output += camera.click_allowed ? "true" : "false";
        output += ",\"reason\":" + Quote(camera.click_reason) + "}";
        output += ",\"line\":" + Quote(camera.line);
        output += ",\"status\":" + Quote(camera.status);
        output += ",\"reported\":";
        wpd_agent_v3_af_area_detail::AppendRect(output, camera.reported);
        output += ",\"requested\":";
        wpd_agent_v3_af_area_detail::AppendRect(output, camera.requested);
        output += "}";
    }
    output += "]}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

} // namespace a0::phase0::experimental
