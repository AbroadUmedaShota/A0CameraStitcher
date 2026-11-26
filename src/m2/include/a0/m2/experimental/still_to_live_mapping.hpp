#pragma once

#include <cstdint>

namespace a0::m2::experimental {

struct SourceDimensions { std::uint32_t width, height; };

// Explicit raw stored-order SAMPLE INDEX mapping, after lens projection:
// live_x = scale_x * still_x + offset_x (and likewise y).
// No inferred dimension ratio, implicit half-pixel offset, or zoom fallback.
// Both frames are in the stored order of the sensor; turning the live frame (a rig mounted upside down) is a step after this one.
struct StillToLiveMapping {
    SourceDimensions still, live;
    double scale_x, scale_y, offset_x, offset_y;
};

} // namespace a0::m2::experimental
