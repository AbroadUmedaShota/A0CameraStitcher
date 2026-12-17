#pragma once

// The answer to the optional operation `afAreaJoined` of `a0.camera-agent.wpd-dual.v3` (#442: the move of the AF frames of both cameras
// from one click on the joined picture of the operator app). The operation takes no field and changes nothing in the Agent. The answer
// tells which picture the rest belongs to (its frame number, the placement serial it was drawn against and its size), whether a click on
// that picture may be sent and why not, whether the second click of a double click may be sent and why not (it never may: the AF after the
// move was withdrawn in #444 and the field stays so that the answer keeps its shape), the sentence of the focus line, the place that was asked for (in pixels of the joined picture), and, for each camera in the order of
// hello, the frame the camera reported (in pixels of the joined picture) with the body's focus mark, a sentence of the camera and the reason that camera has
// no frame on the picture. The place of each camera is computed by the Agent from the table that drew the picture; a screen only sends
// the clicked pixel (the press MoveAfAreaJoined) and draws what is here as it is.
//
// The press (MoveAfAreaJoined) is not here: its fields are in wpd_camera_agent_protocol_v3.hpp, which this
// header builds on and does not change. The per-camera `afArea` (wpd_camera_agent_v3_af_area.hpp) is not changed by this header either.
// Like the v3 header, this one only reads and writes bytes: the sentences and the rectangles are made by the caller, and a value that
// breaks a rule is not sent (the writer throws instead). A sentence never names a camera alias and is at most kWpdAgentMaxTextBytes
// long (IsWpdAgentV3DisplayText).
//
// The checks here are the ones the answer decides alone. Whether a click is really allowed now is not tied to a state: `afAreaJoined`
// and `state` are read apart and may be read at different moments, so a click that the Agent refuses with a code of the focus presses
// is not a broken agreement. That `focus` is allowed only by an Agent of stage 2 or later (one of stage 1 always answers allowed=false
// with a reason) is the caller's rule: this header does not know the stage.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_af_area.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultAfAreaJoined) is in wpd_camera_agent_protocol_v3.hpp with the success code of every operation.
// The rectangle is WpdAgentV3AfRect of wpd_camera_agent_v3_af_area.hpp.

// Whether a press may be sent, and the reason when it may not: the reason is non-empty exactly when it is not allowed.
struct WpdAgentV3AfClick {
    bool allowed{false};
    std::string reason;
    friend bool operator==(const WpdAgentV3AfClick&, const WpdAgentV3AfClick&) = default;
};

struct WpdAgentV3AfAreaJoinedCamera {
    std::string alias;
    // The frame the camera reported, in pixels of the joined picture (the screen colours it by `focus_mark`). It is there only with a picture and is inside it.
    std::optional<WpdAgentV3AfRect> reported;
    // The mark of the camera's own focus report (the focus mark of the Live View header, not a measure of optical focus): true when the
    // frame is marked as in focus, false when it is not, null when the header cannot be used. Null whenever `reported` is null.
    std::optional<bool> focus_mark;
    // The sentence of this camera while the frame moves, and the reason this camera has no frame on the picture. Either may be empty.
    std::string line;
    std::string reason;
};

struct WpdAgentV3AfAreaJoinedAnswer {
    // The picture the rest belongs to: its number (1 to 2,147,483,647), the placement serial it was drawn against (0 to
    // kWpdAgentV3MaxJoinedSerial) and its size (1 to kWpdAgentV3MaxJoinedFrameDimension). All four are 0 when the Agent has no picture yet.
    std::uint32_t frame_number{0};
    std::uint64_t placement_serial{0};
    std::uint32_t frame_width{0};
    std::uint32_t frame_height{0};
    // The first click (MoveAfAreaJoined) and the second click of a double click (never allowed, #444).
    WpdAgentV3AfClick click;
    WpdAgentV3AfClick focus;
    // The sentence of the focus line while the frames move. May be empty.
    std::string line;
    // The place that was asked for (drawn as a white dotted box), in pixels of the joined picture. Only with a picture, and inside it.
    std::optional<WpdAgentV3AfRect> requested;
    // One entry for each camera of hello, in its order.
    std::vector<WpdAgentV3AfAreaJoinedCamera> cameras;
};

// ---------------------------------------------------------------------------
// The checks that the answer decides alone (shared with the writer, so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_af_area_joined_detail {

[[nodiscard]] inline const char* CheckPress(const WpdAgentV3AfClick& press, bool has_frame, bool needs_frame) {
    if (!IsWpdAgentV3DisplayText(press.reason, true)) return "a reason of a press is not allowed";
    if (press.allowed != press.reason.empty()) return "the reason of a press is there exactly when the press is not allowed";
    if (press.allowed && needs_frame && !has_frame) return "a press is allowed without a picture";
    return nullptr;
}

[[nodiscard]] inline const char* CheckCamera(const WpdAgentV3AfAreaJoinedCamera& camera, bool has_frame,
                                             std::uint32_t frame_width, std::uint32_t frame_height) {
    if (!IsWpdAgentCameraAlias(camera.alias)) return "a camera alias has the wrong shape";
    if (!IsWpdAgentV3DisplayText(camera.line, true)) return "a camera line is not allowed";
    if (!IsWpdAgentV3DisplayText(camera.reason, true)) return "a camera reason is not allowed";
    if (camera.reported.has_value() &&
        (!has_frame || !wpd_agent_v3_af_area_detail::RectInside(*camera.reported, frame_width, frame_height))) {
        return "the reported rectangle is not inside the picture";
    }
    if (camera.focus_mark.has_value() && !camera.reported.has_value()) return "a focus mark is there without a reported rectangle";
    return nullptr;
}

} // namespace wpd_agent_v3_af_area_joined_detail

// The rules of the answer that the answer decides alone: the shapes and ranges, the sentences, the reason of a press that is not
// allowed, and the rectangles inside the picture. Null when the answer keeps them; otherwise the first rule it breaks. That the
// cameras are the cameras of hello, in its order, is for the reader, which has hello.
[[nodiscard]] inline const char* CheckWpdAgentV3AfAreaJoined(const WpdAgentV3AfAreaJoinedAnswer& answer) {
    const bool has_frame = answer.frame_number != 0U;
    if (answer.frame_number > kWpdAgentV3MaxCounter) return "a frame number is out of range";
    if (answer.placement_serial > kWpdAgentV3MaxJoinedSerial) return "a placement serial is out of range";
    if (has_frame) {
        if (answer.frame_width < 1U || answer.frame_width > kWpdAgentV3MaxJoinedFrameDimension ||
            answer.frame_height < 1U || answer.frame_height > kWpdAgentV3MaxJoinedFrameDimension) {
            return "the size of the picture is out of range";
        }
    } else if (answer.frame_width != 0U || answer.frame_height != 0U || answer.placement_serial != 0U) {
        return "an answer without a picture has a size or a placement serial";
    }
    if (const char* reason = wpd_agent_v3_af_area_joined_detail::CheckPress(answer.click, has_frame, true)) return reason;
    if (const char* reason = wpd_agent_v3_af_area_joined_detail::CheckPress(answer.focus, has_frame, false)) return reason;
    if (!IsWpdAgentV3DisplayText(answer.line, true)) return "the focus line is not allowed";
    if (answer.requested.has_value() &&
        (!has_frame || !wpd_agent_v3_af_area_detail::RectInside(*answer.requested, answer.frame_width, answer.frame_height))) {
        return "the requested rectangle is not inside the picture";
    }
    if (answer.cameras.empty() || answer.cameras.size() > kWpdAgentMaxCameras) return "the number of cameras is out of range";
    std::unordered_set<std::string> aliases;
    for (const WpdAgentV3AfAreaJoinedCamera& camera : answer.cameras) {
        if (const char* reason = wpd_agent_v3_af_area_joined_detail::CheckCamera(camera, has_frame, answer.frame_width,
                                                                                  answer.frame_height)) {
            return reason;
        }
        if (!aliases.insert(camera.alias).second) return "a camera is given twice";
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The writer
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_af_area_joined_detail {

inline void AppendPress(std::string& output, const WpdAgentV3AfClick& press) {
    using namespace wpd_agent_v3_detail;
    output += "{\"allowed\":";
    output += press.allowed ? "true" : "false";
    output += ",\"reason\":" + Quote(press.reason) + "}";
}

} // namespace wpd_agent_v3_af_area_joined_detail

// The answer to `afAreaJoined`. Throws WpdAgentBuildError when the answer breaks a rule of CheckWpdAgentV3AfAreaJoined, so that the
// client never reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3AfAreaJoinedResponse(std::string_view request_id,
                                                                     const WpdAgentV3AfAreaJoinedAnswer& answer) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3AfAreaJoined(answer) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultAfAreaJoined);
    output += "{\"frameNumber\":" + Number(answer.frame_number);
    output += ",\"placementSerial\":" + Number64(answer.placement_serial);
    output += ",\"frameWidth\":" + Number(answer.frame_width);
    output += ",\"frameHeight\":" + Number(answer.frame_height);
    output += ",\"click\":";
    wpd_agent_v3_af_area_joined_detail::AppendPress(output, answer.click);
    output += ",\"focus\":";
    wpd_agent_v3_af_area_joined_detail::AppendPress(output, answer.focus);
    output += ",\"line\":" + Quote(answer.line);
    output += ",\"requested\":";
    wpd_agent_v3_af_area_detail::AppendRect(output, answer.requested);
    output += ",\"cameras\":[";
    for (std::size_t index = 0; index < answer.cameras.size(); ++index) {
        const WpdAgentV3AfAreaJoinedCamera& camera = answer.cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias);
        output += ",\"reported\":";
        wpd_agent_v3_af_area_detail::AppendRect(output, camera.reported);
        output += ",\"focusMark\":";
        output += camera.focus_mark.has_value() ? (*camera.focus_mark ? "true" : "false") : "null";
        output += ",\"line\":" + Quote(camera.line);
        output += ",\"reason\":" + Quote(camera.reason);
        output += "}";
    }
    output += "]}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

} // namespace a0::phase0::experimental
