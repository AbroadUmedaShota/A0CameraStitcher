#pragma once
#include "a0_live_view_map_values.hpp"   // written by cmake/a0_live_view_map.cmake into the build folder; not in the source tree
#include "a0/m2/experimental/still_to_live_mapping.hpp"
#include "a0/m2/optical_planner.hpp"

#include <array>
#include <cstdint>
#include <string>

// The correspondence S between a Live View frame and the full-size capture, per camera (#309; ADR-0036 decision 1 items 2 and 4):
//
//   live = scale * raw + offset        (x and y alike; both frames in the stored order, sample indices, no implicit half-pixel shift)
//
// This header is the only place that names where S comes from (LiveViewMapsFor). Two cases:
//  - nominal: the live frame shows the whole capture, scale = live size / capture size, offset 0. This is the assumption that was used
//    before S was measured. It is what any size other than the Live View frame of the D810 (640x424) gets, and what a build without
//    values gets.
//  - measured: eight numbers (scale_x, scale_y, offset_x, offset_y of CAM-A and of CAM-B) that a development preview build receives in a header
//    that CMake writes into the build folder (a0_live_view_map_values.hpp) from the cache values A0_WPD_LIVE_VIEW_MAP_A and A0_WPD_LIVE_VIEW_MAP_B
//    (cmake/a0_live_view_map.cmake). The numbers are never written to the repository: not in code, tests, documents, commit messages or
//    Issues. Tests use synthetic values only, and get them from a header of their own (the synthetic folder of the build folder).
//
// There is no preprocessor choice in this header: a target that includes it must be able to find a0_live_view_map_values.hpp, and a build
// that cannot does not compile. Which of the three headers a target finds is decided by the INTERFACE target it links (see the comment of
// cmake/a0_live_view_map.cmake). The header says where its numbers come from (kProvenance), a label of them (kLabel) and whether they are values
// at all (kHasValues). Without values the eight numbers are the nominal S, and this file checks that they are.
//
// A header that has values must have all eight, and each value is checked at compile time: finite, the scale within one percent of the
// nominal one and the offset within three live pixels. A malformed value stops the build; it is never replaced by the nominal one quietly.
//
// Not covered: the grid pitch of C, the seam column and the blend width stay at the nominal scale (they set how finely the page is
// sampled, not where a point lies), and the JPEG path does not use S.

namespace a0::phase0::experimental {

enum class LiveViewMapSource { nominal, measured };

// S of the two cameras of one live view size, and where it came from.
struct LiveViewMaps {
    a0::m2::experimental::StillToLiveMapping camera_a{},camera_b{};
    LiveViewMapSource source{LiveViewMapSource::nominal};
};

// The Live View frame the measured values are for.
inline constexpr std::uint32_t kLiveViewMapWidth=640,kLiveViewMapHeight=424;

// S as it was assumed before it was measured: the live frame shows the whole capture.
constexpr a0::m2::experimental::StillToLiveMapping NominalLiveViewMap(a0::m2::experimental::SourceDimensions still,
    a0::m2::experimental::SourceDimensions live){
    return {still,live,static_cast<double>(live.width)/static_cast<double>(still.width),
        static_cast<double>(live.height)/static_cast<double>(still.height),0.0,0.0};
}
// The same for a D810 capture (7360x4912).
constexpr a0::m2::experimental::StillToLiveMapping D810NominalLiveViewMap(std::uint32_t view_width,std::uint32_t view_height){
    return NominalLiveViewMap({static_cast<std::uint32_t>(a0::m2::kD810SensorWidthPixels),static_cast<std::uint32_t>(a0::m2::kD810SensorHeightPixels)},
        {view_width,view_height});
}

namespace live_view_map_detail {
constexpr bool Finite(double v){return v==v && v-v==0.0;}
constexpr double Abs(double v){return v<0?-v:v;}
} // namespace live_view_map_detail

// A value of S that can be used at all: both sizes are not empty, every number is finite, the scale is within one percent of the
// nominal one and the offset is within three live pixels. The measured S of a camera is a small correction of the nominal one; a
// number outside these bounds is a typing mistake or a wrong frame, not a measurement.
constexpr bool LiveViewMapIsPlausible(const a0::m2::experimental::StillToLiveMapping& map){
    using namespace live_view_map_detail;
    if(!map.still.width || !map.still.height || !map.live.width || !map.live.height)return false;
    if(!Finite(map.scale_x) || !Finite(map.scale_y) || !Finite(map.offset_x) || !Finite(map.offset_y))return false;
    const double nominal_x=static_cast<double>(map.live.width)/static_cast<double>(map.still.width);
    const double nominal_y=static_cast<double>(map.live.height)/static_cast<double>(map.still.height);
    return Abs(map.scale_x/nominal_x-1.0)<=0.01 && Abs(map.scale_y/nominal_y-1.0)<=0.01 && Abs(map.offset_x)<=3.0 && Abs(map.offset_y)<=3.0;
}

// The header of the build folder: whether it has values, and the eight numbers of the two cameras (the nominal S when it has none).
inline constexpr bool kLiveViewMapMeasuredBuild=live_view_map_values::kHasValues;
inline constexpr a0::m2::experimental::StillToLiveMapping kLiveViewMapBuildA{
    {static_cast<std::uint32_t>(a0::m2::kD810SensorWidthPixels),static_cast<std::uint32_t>(a0::m2::kD810SensorHeightPixels)},{kLiveViewMapWidth,kLiveViewMapHeight},
    live_view_map_values::kAScaleX,live_view_map_values::kAScaleY,live_view_map_values::kAOffsetX,live_view_map_values::kAOffsetY};
inline constexpr a0::m2::experimental::StillToLiveMapping kLiveViewMapBuildB{
    {static_cast<std::uint32_t>(a0::m2::kD810SensorWidthPixels),static_cast<std::uint32_t>(a0::m2::kD810SensorHeightPixels)},{kLiveViewMapWidth,kLiveViewMapHeight},
    live_view_map_values::kBScaleX,live_view_map_values::kBScaleY,live_view_map_values::kBOffsetX,live_view_map_values::kBOffsetY};
static_assert(LiveViewMapIsPlausible(kLiveViewMapBuildA),"a0_live_view_map_values.hpp, CAM-A: a value is not finite, or the scale is more than 1 percent from the nominal one, or the offset is over 3 live pixels");
static_assert(LiveViewMapIsPlausible(kLiveViewMapBuildB),"a0_live_view_map_values.hpp, CAM-B: a value is not finite, or the scale is more than 1 percent from the nominal one, or the offset is over 3 live pixels");
// A header without values carries the nominal S of the 640x424 frame: the same numbers that D810NominalLiveViewMap gives.
constexpr bool SameLiveViewMap(const a0::m2::experimental::StillToLiveMapping& a,const a0::m2::experimental::StillToLiveMapping& b){
    return a.still.width==b.still.width && a.still.height==b.still.height && a.live.width==b.live.width && a.live.height==b.live.height &&
        a.scale_x==b.scale_x && a.scale_y==b.scale_y && a.offset_x==b.offset_x && a.offset_y==b.offset_y;
}
static_assert(kLiveViewMapMeasuredBuild || (SameLiveViewMap(kLiveViewMapBuildA,D810NominalLiveViewMap(kLiveViewMapWidth,kLiveViewMapHeight)) &&
    SameLiveViewMap(kLiveViewMapBuildB,D810NominalLiveViewMap(kLiveViewMapWidth,kLiveViewMapHeight))),
    "a0_live_view_map_values.hpp has no values, but its numbers are not the nominal S");

// The first eight hex digits of the SHA-256 of the two cache strings, made by CMake (a label for the log, not a way back to the values).
// "none" in a build without values, "synthetic" for the made-up values of the tests.
inline constexpr const char* kLiveViewMapBuildLabel=live_view_map_values::kLabel;
// Where the numbers of the header come from: "measured", "nominal" or "synthetic".
inline constexpr const char* kLiveViewMapProvenance=live_view_map_values::kProvenance;

// The one place where S of a live view size comes from. The measured values are used only for a build that has them and for the
// 640x424 frame; every other size (and every build without values) gets the nominal S of that size, for both cameras.
inline LiveViewMaps LiveViewMapsFor(std::uint32_t view_width,std::uint32_t view_height){
    LiveViewMaps maps;
    if constexpr(kLiveViewMapMeasuredBuild){
        if(view_width==kLiveViewMapWidth && view_height==kLiveViewMapHeight){
            maps.camera_a=kLiveViewMapBuildA;maps.camera_b=kLiveViewMapBuildB;maps.source=LiveViewMapSource::measured;
            return maps;
        }
    }
    maps.camera_a=maps.camera_b=D810NominalLiveViewMap(view_width,view_height);
    maps.source=LiveViewMapSource::nominal;
    return maps;
}

inline const char* LiveViewMapSourceName(LiveViewMapSource source){return source==LiveViewMapSource::measured?"measured":"nominal";}

// The log fields of a plan's S: where it came from, and for a measured one the label of the build's values. Never the values.
inline std::string LiveViewMapLogFields(const LiveViewMaps& maps){
    std::string text=std::string("live_view_map=")+LiveViewMapSourceName(maps.source);
    if(maps.source==LiveViewMapSource::measured)text+=std::string(" live_view_map_id=")+kLiveViewMapBuildLabel;
    return text;
}

} // namespace a0::phase0::experimental
