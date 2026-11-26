#pragma once
// A made-up S of the live view for tests (#309): one value for CAM-A and another for CAM-B, each differing from the nominal one in
// every number, and the two differing from each other in every number. They are not measurements and stand for none. Tests never
// carry a measured S (AGENTS.md); a test that needs a value of S that the build does not have passes these to the planner.
#include "a0/phase0/experimental/live_view_frame_map.hpp"

#include <cstdint>
#include <cstring>

namespace synthetic_live_view_maps {
using a0::m2::experimental::SourceDimensions;
using a0::m2::experimental::StillToLiveMapping;
using a0::phase0::experimental::LiveViewMaps;
using a0::phase0::experimental::LiveViewMapSource;

// The nominal S of a still size and a live size, for every camera.
inline LiveViewMaps NominalMaps(SourceDimensions still,SourceDimensions live){
    LiveViewMaps maps;
    maps.camera_a=maps.camera_b=a0::phase0::experimental::NominalLiveViewMap(still,live);
    return maps;
}

// CAM-A: scale x1.0035 across and x1.0020 down, offset (0.3, -0.2) live pixels.
// CAM-B: scale x1.0050 across and x1.0010 down, offset (1.0, 0.4) live pixels.
inline LiveViewMaps SyntheticMaps(SourceDimensions still,SourceDimensions live){
    LiveViewMaps maps=NominalMaps(still,live);
    maps.camera_a.scale_x*=1.0035;maps.camera_a.scale_y*=1.0020;maps.camera_a.offset_x=0.3;maps.camera_a.offset_y=-0.2;
    maps.camera_b.scale_x*=1.0050;maps.camera_b.scale_y*=1.0010;maps.camera_b.offset_x=1.0;maps.camera_b.offset_y=0.4;
    maps.source=LiveViewMapSource::measured;
    return maps;
}
// The same for a D810 capture (7360x4912).
inline LiveViewMaps SyntheticD810Maps(std::uint32_t view_width,std::uint32_t view_height){
    return SyntheticMaps({7360,4912},{view_width,view_height});
}
inline LiveViewMaps NominalD810Maps(std::uint32_t view_width,std::uint32_t view_height){
    return NominalMaps({7360,4912},{view_width,view_height});
}

inline bool SameBits(double a,double b){return std::memcmp(&a,&b,sizeof a)==0;}
inline bool SameMap(const StillToLiveMapping& a,const StillToLiveMapping& b){
    return a.still.width==b.still.width && a.still.height==b.still.height && a.live.width==b.live.width && a.live.height==b.live.height &&
        SameBits(a.scale_x,b.scale_x) && SameBits(a.scale_y,b.scale_y) && SameBits(a.offset_x,b.offset_x) && SameBits(a.offset_y,b.offset_y);
}
} // namespace synthetic_live_view_maps
