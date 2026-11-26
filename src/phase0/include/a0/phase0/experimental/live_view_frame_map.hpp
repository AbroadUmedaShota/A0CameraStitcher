#pragma once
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
//  - measured: eight numbers (scale_x, scale_y, offset_x, offset_y of CAM-A and of CAM-B) that a development preview build receives as
//    compile definitions from the CMake cache values A0_WPD_LIVE_VIEW_MAP_A and A0_WPD_LIVE_VIEW_MAP_B. The numbers are never written
//    to the repository: not in code, tests, documents, commit messages or Issues. Tests use synthetic values only.
//
// A build that gets values must get all eight (a half set stops the build), and each value is checked at compile time: finite, the
// scale within one percent of the nominal one and the offset within three live pixels. A malformed value stops the build; it is never
// replaced by the nominal one quietly.
//
// Not covered: the grid pitch of C, the seam column and the blend width stay at the nominal scale (they set how finely the page is
// sampled, not where a point lies), and the JPEG path does not use S.

#if defined(A0_WPD_LIVE_VIEW_MAP_A_SCALE_X) || defined(A0_WPD_LIVE_VIEW_MAP_A_SCALE_Y) || defined(A0_WPD_LIVE_VIEW_MAP_A_OFFSET_X) || \
    defined(A0_WPD_LIVE_VIEW_MAP_A_OFFSET_Y) || defined(A0_WPD_LIVE_VIEW_MAP_B_SCALE_X) || defined(A0_WPD_LIVE_VIEW_MAP_B_SCALE_Y) || \
    defined(A0_WPD_LIVE_VIEW_MAP_B_OFFSET_X) || defined(A0_WPD_LIVE_VIEW_MAP_B_OFFSET_Y)
#if !defined(A0_WPD_LIVE_VIEW_MAP_A_SCALE_X) || !defined(A0_WPD_LIVE_VIEW_MAP_A_SCALE_Y) || !defined(A0_WPD_LIVE_VIEW_MAP_A_OFFSET_X) || \
    !defined(A0_WPD_LIVE_VIEW_MAP_A_OFFSET_Y) || !defined(A0_WPD_LIVE_VIEW_MAP_B_SCALE_X) || !defined(A0_WPD_LIVE_VIEW_MAP_B_SCALE_Y) || \
    !defined(A0_WPD_LIVE_VIEW_MAP_B_OFFSET_X) || !defined(A0_WPD_LIVE_VIEW_MAP_B_OFFSET_Y)
#error "A0_WPD_LIVE_VIEW_MAP_*: all eight values (scale and offset, x and y, of CAM-A and CAM-B) are needed, or none"
#endif
#define A0_LIVE_VIEW_MAP_MEASURED_BUILD 1
#endif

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

#if defined(A0_LIVE_VIEW_MAP_MEASURED_BUILD)
inline constexpr bool kLiveViewMapMeasuredBuild=true;
inline constexpr a0::m2::experimental::StillToLiveMapping kLiveViewMapBuildA{
    {static_cast<std::uint32_t>(a0::m2::kD810SensorWidthPixels),static_cast<std::uint32_t>(a0::m2::kD810SensorHeightPixels)},{kLiveViewMapWidth,kLiveViewMapHeight},
    A0_WPD_LIVE_VIEW_MAP_A_SCALE_X,A0_WPD_LIVE_VIEW_MAP_A_SCALE_Y,A0_WPD_LIVE_VIEW_MAP_A_OFFSET_X,A0_WPD_LIVE_VIEW_MAP_A_OFFSET_Y};
inline constexpr a0::m2::experimental::StillToLiveMapping kLiveViewMapBuildB{
    {static_cast<std::uint32_t>(a0::m2::kD810SensorWidthPixels),static_cast<std::uint32_t>(a0::m2::kD810SensorHeightPixels)},{kLiveViewMapWidth,kLiveViewMapHeight},
    A0_WPD_LIVE_VIEW_MAP_B_SCALE_X,A0_WPD_LIVE_VIEW_MAP_B_SCALE_Y,A0_WPD_LIVE_VIEW_MAP_B_OFFSET_X,A0_WPD_LIVE_VIEW_MAP_B_OFFSET_Y};
static_assert(LiveViewMapIsPlausible(kLiveViewMapBuildA),"A0_WPD_LIVE_VIEW_MAP_A: a value is not finite, or the scale is more than 1 percent from the nominal one, or the offset is over 3 live pixels");
static_assert(LiveViewMapIsPlausible(kLiveViewMapBuildB),"A0_WPD_LIVE_VIEW_MAP_B: a value is not finite, or the scale is more than 1 percent from the nominal one, or the offset is over 3 live pixels");
#else
inline constexpr bool kLiveViewMapMeasuredBuild=false;
#endif

// The first eight hex digits of the SHA-256 of the two cache strings, made by CMake (a label for the log, not a way back to the values).
// "none" in a build without values or without a label.
#if defined(A0_WPD_LIVE_VIEW_MAP_DIGEST)
inline constexpr const char* kLiveViewMapBuildLabel=A0_WPD_LIVE_VIEW_MAP_DIGEST;
#else
inline constexpr const char* kLiveViewMapBuildLabel="none";
#endif

// The one place where S of a live view size comes from. The measured values are used only for a build that has them and for the
// 640x424 frame; every other size (and every build without values) gets the nominal S of that size, for both cameras.
inline LiveViewMaps LiveViewMapsFor(std::uint32_t view_width,std::uint32_t view_height){
    LiveViewMaps maps;
#if defined(A0_LIVE_VIEW_MAP_MEASURED_BUILD)
    if(view_width==kLiveViewMapWidth && view_height==kLiveViewMapHeight){
        maps.camera_a=kLiveViewMapBuildA;maps.camera_b=kLiveViewMapBuildB;maps.source=LiveViewMapSource::measured;
        return maps;
    }
#endif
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
