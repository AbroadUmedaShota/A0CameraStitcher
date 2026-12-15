#pragma once

// The answer to the optional operation `compositeOverlap` of `a0.camera-agent.wpd-dual.v3` (#454: the columns of the joined live picture
// that both cameras cover, row by row, for the band that a screen paints over that picture). The operation takes no field and changes
// nothing in the Agent. The answer names the picture it belongs to with the same frame number, placement serial, size and seam column as the
// answer to `compositeFrame`, and gives, for each row of the picture from the top, the run [first, end) of columns that both cameras cover.
// A screen paints the band only when the placement serial, the size and the seam column are those of the picture it shows.
//
// The Agent measures nothing to answer it: the rows were found once, when the picture's plan was drawn (MappedFixedSeamBand), and are kept
// with the picture. A picture that has no rows (the search failed, or a row broke the rules below) is refused with CompositeFrameUnavailable;
// there is no form for a row without an overlap.
//
// Like the other headers of the agreement, this one only reads and writes bytes. A value that breaks a rule is not sent (the writer throws
// instead). The answer carries no S, no label or hash of a plan or a condition, and no summary of the rows (no width, no sum, no extreme).

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultCompositeOverlap) is in wpd_camera_agent_protocol_v3.hpp with the success code of every operation.

struct WpdAgentV3CompositeOverlap {
    // The picture the rows belong to, with the meaning and the range that `compositeFrame` gives these five.
    std::uint32_t frame_number{0};      // 1 to 2,147,483,647
    std::uint32_t placement_serial{0};  // 0 to 2,147,483,647
    std::uint32_t width{0};             // 1 to 1024
    std::uint32_t height{0};            // 1 to 1024
    std::uint32_t seam_column{0};       // 0 <= seam_column < width
    // One entry for each row of the picture, from the top. On row y the columns [first[y], end[y]) are covered by both cameras, and
    // 0 <= first[y] <= seam_column < end[y] <= width on every row.
    std::vector<std::uint32_t> first;
    std::vector<std::uint32_t> end;
    friend bool operator==(const WpdAgentV3CompositeOverlap&, const WpdAgentV3CompositeOverlap&) = default;
};

// ---------------------------------------------------------------------------
// The checks that the answer decides alone (shared with the writer, so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

// The rules of the answer: the range of each number, the seam inside the picture, one entry in each list for each row, and the seam inside the
// run of every row. Null when the answer keeps them; otherwise the first rule it breaks. The sentences name no value.
[[nodiscard]] inline const char* CheckWpdAgentV3CompositeOverlap(const WpdAgentV3CompositeOverlap& overlap) {
    if (overlap.frame_number < 1U || overlap.frame_number > kWpdAgentV3MaxCounter) return "the frame number is out of range";
    if (overlap.placement_serial > kWpdAgentV3MaxCounter) return "the placement serial is out of range";
    if (overlap.width < 1U || overlap.width > kWpdAgentV2MaxCompositeFrameDimension) return "the width is out of range";
    if (overlap.height < 1U || overlap.height > kWpdAgentV2MaxCompositeFrameDimension) return "the height is out of range";
    if (overlap.seam_column >= overlap.width) return "the seam column is outside the picture";
    if (overlap.first.size() != overlap.height || overlap.end.size() != overlap.height) return "the lists do not have one entry for each row";
    for (std::size_t row = 0; row < overlap.first.size(); ++row) {
        const std::uint32_t first = overlap.first[row];
        const std::uint32_t end = overlap.end[row];
        if (first > overlap.seam_column) return "a row starts past the seam";
        if (end <= overlap.seam_column) return "a row does not reach past the seam";
        if (end > overlap.width) return "a row ends past the picture";
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The writer
// ---------------------------------------------------------------------------

// The answer to `compositeOverlap`. Throws WpdAgentBuildError when the answer breaks a rule of CheckWpdAgentV3CompositeOverlap or does not
// fit kWpdAgentMaxResponseBytes, so that the client never reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3CompositeOverlapResponse(std::string_view request_id, const WpdAgentV3CompositeOverlap& overlap) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3CompositeOverlap(overlap) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultCompositeOverlap);
    output += "{\"frameNumber\":" + Number(overlap.frame_number);
    output += ",\"placementSerial\":" + Number(overlap.placement_serial);
    output += ",\"width\":" + Number(overlap.width);
    output += ",\"height\":" + Number(overlap.height);
    output += ",\"seamColumn\":" + Number(overlap.seam_column);
    const auto list = [&output](const char* name, const std::vector<std::uint32_t>& values) {
        output += ",\"";
        output += name;
        output += "\":[";
        for (std::size_t index = 0; index < values.size(); ++index) {
            if (index != 0) output += ',';
            output += Number(values[index]);
        }
        output += ']';
    };
    list("first", overlap.first);
    list("end", overlap.end);
    output += "}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

} // namespace a0::phase0::experimental
