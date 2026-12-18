#pragma once
// The formulas of the live drawing before quarter turns (#463 stage 1), copied here so that the tests of stage 2 can compare the forms
// that take quarter turns with them, bit for bit, for the placements whose two counts are both 0 or both 2. Test only: nothing of the
// product includes this header, and nothing here is called by the product.
//   LiveViewOfRaw   S in the stored order, then the 180-degree flip over the last indices (right, bottom)
//   JpegPixelOf     a position of the oriented reduced frame back to the stored order (the flip), clamped to the frame, times the divisor,
//                   rounded, clamped to the JPEG
//   OrientPair      the reduced pair turned by one mount orientation (OrientRenderInput of mount_orientation.hpp, as ReduceLivePair did)
#include "a0/m2/experimental/mount_orientation.hpp"
#include "a0/m2/experimental/still_to_live_mapping.hpp"
#include "a0/m2/render.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace live_turn_reference {

inline a0::m2::render::Point LiveViewOfRaw(const a0::m2::experimental::StillToLiveMapping& map,a0::m2::render::Point raw,double right,double bottom,
    bool turned){
    a0::m2::render::Point live{raw.x*map.scale_x+map.offset_x,raw.y*map.scale_y+map.offset_y};
    if(turned)live={right-live.x,bottom-live.y};
    return live;
}

struct JpegPixel {
    std::uint32_t x{},y{};
};
inline JpegPixel JpegPixelOf(unsigned view_width,unsigned view_height,bool turned,const a0::m2::render::Point& position,unsigned divisor,
    unsigned jpeg_width,unsigned jpeg_height){
    double u=position.x,v=position.y;
    if(turned){u=static_cast<double>(view_width)-1.0-u;v=static_cast<double>(view_height)-1.0-v;}
    u=std::clamp(u,0.0,static_cast<double>(view_width)-1.0);
    v=std::clamp(v,0.0,static_cast<double>(view_height)-1.0);
    const auto pixel=[divisor](double value,unsigned size){
        const auto rounded=std::llround(value*static_cast<double>(divisor));
        return static_cast<std::uint32_t>(std::clamp<long long>(rounded,0,static_cast<long long>(size)-1));
    };
    return JpegPixel{pixel(u,jpeg_width),pixel(v,jpeg_height)};
}

struct OrientedPair {
    a0::m2::render::BgrImage a,b;
};
// `a` and `b` are the reduced frames (ReduceLiveFrame, which stage 2 does not change).
inline OrientedPair OrientPair(a0::m2::render::BgrImage a,a0::m2::render::BgrImage b,a0::m2::experimental::MountOrientation orientation){
    a0::m2::experimental::OrientRenderInput(a,orientation);
    a0::m2::experimental::OrientRenderInput(b,orientation);
    return OrientedPair{std::move(a),std::move(b)};
}

} // namespace live_turn_reference
