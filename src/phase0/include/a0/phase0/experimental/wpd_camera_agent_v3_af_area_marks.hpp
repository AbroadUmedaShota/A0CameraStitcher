#pragma once

// The answer to the optional operation `afAreaMarks` of `a0.camera-agent.wpd-dual.v3` (#442: the colour of the AF frame on the picture of
// each camera, the same colour that the frame has on the joined picture). The operation takes no field and changes nothing in the Agent. The
// answer tells, for each camera in the order of hello, the mark of the camera's own focus report (the focus mark of the Live View header:
// the body's report, not a measure of optical focus) and the number of the frame whose header gave it. It carries no position, no size of
// a frame and no word of the header: the frame itself is drawn from `afArea`, and a screen colours it with this mark only when the two
// answers name the same frame.
//
// `afAreaJoined` already carries a focus mark, but only for a camera whose frame is drawn on the joined picture. The camera-by-camera
// picture needs the mark of a camera that has no frame on the joined picture too, so the mark has its own read. The per-camera `afArea`
// answer is not changed: a reader of it takes exactly its documented fields.
//
// Like the other headers of the agreement, this one only reads and writes bytes. A value that breaks a rule is not sent (the writer throws
// instead). The Agent sends nothing to a camera to answer it: the mark is read from the header that the Agent already holds.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultAfAreaMarks) is in wpd_camera_agent_protocol_v3.hpp with the success code of every operation.

struct WpdAgentV3AfAreaMarksCamera {
    std::string alias;
    // The number of the frame whose header gave the mark (1 to 2,147,483,647). It is the number that `afArea` gives for the same camera
    // while the frame is the same one. 0 when the Agent has no usable header of the camera.
    std::uint32_t frame_number{0};
    // The mark of the camera's own focus report: true when the frame is marked as in focus, false when it is not, null when the header
    // cannot be used or is too old. Null whenever `frame_number` is 0.
    std::optional<bool> focus_mark;
    friend bool operator==(const WpdAgentV3AfAreaMarksCamera&, const WpdAgentV3AfAreaMarksCamera&) = default;
};

struct WpdAgentV3AfAreaMarks {
    // One entry for each camera of hello, in its order.
    std::vector<WpdAgentV3AfAreaMarksCamera> cameras;
};

// ---------------------------------------------------------------------------
// The checks that the answer decides alone (shared with the writer, so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

// The rules of the answer that the answer decides alone: the shape of each alias, the range of each frame number, the mark that is there
// exactly when a frame is, and each camera once. Null when the answer keeps them; otherwise the first rule it breaks. That the cameras are the
// cameras of hello, in its order, is for the reader, which has hello.
[[nodiscard]] inline const char* CheckWpdAgentV3AfAreaMarks(const WpdAgentV3AfAreaMarks& marks) {
    if (marks.cameras.empty() || marks.cameras.size() > kWpdAgentMaxCameras) return "the number of cameras is out of range";
    std::unordered_set<std::string> aliases;
    for (const WpdAgentV3AfAreaMarksCamera& camera : marks.cameras) {
        if (!IsWpdAgentCameraAlias(camera.alias)) return "a camera alias has the wrong shape";
        if (camera.frame_number > kWpdAgentV3MaxCounter) return "a frame number is out of range";
        if (camera.focus_mark.has_value() && camera.frame_number == 0U) return "a focus mark is there without a frame";
        if (!camera.focus_mark.has_value() && camera.frame_number != 0U) return "a frame is there without a focus mark";
        if (!aliases.insert(camera.alias).second) return "a camera is given twice";
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The writer
// ---------------------------------------------------------------------------

// The answer to `afAreaMarks`. Throws WpdAgentBuildError when the answer breaks a rule of CheckWpdAgentV3AfAreaMarks, so that the client
// never reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3AfAreaMarksResponse(std::string_view request_id, const WpdAgentV3AfAreaMarks& marks) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3AfAreaMarks(marks) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultAfAreaMarks);
    output += "{\"cameras\":[";
    for (std::size_t index = 0; index < marks.cameras.size(); ++index) {
        const WpdAgentV3AfAreaMarksCamera& camera = marks.cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias);
        output += ",\"frameNumber\":" + Number(camera.frame_number);
        output += ",\"focusMark\":";
        output += camera.focus_mark.has_value() ? (*camera.focus_mark ? "true" : "false") : "null";
        output += "}";
    }
    output += "]}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

} // namespace a0::phase0::experimental
