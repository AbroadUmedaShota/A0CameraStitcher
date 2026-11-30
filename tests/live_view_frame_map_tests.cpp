// Where S of the live view comes from, in a build that is given values (#309; src/phase0/include/a0/phase0/experimental/live_view_frame_map.hpp).
// This binary reads the synthetic generated header (a0_live_view_map_synthetic, cmake/a0_live_view_map.cmake); its eight values are made up for the
// test and are not measurements. A build without values is held by tests/fixed_composite_preview_v2_tests.cpp. Camera-free, no file.
//
//  - the Live View frame (640x424) gets the build's values, CAM-A's for A and CAM-B's for B, field by field, and the source says measured;
//  - every other size gets the nominal S of that size for both cameras, and the source says nominal;
//  - the plausibility bounds (finite, scale within 1 percent of nominal, offset within 3 live pixels) hold at their edges;
//  - the log fields say where S came from and never carry a value.
#include "a0/phase0/experimental/live_view_frame_map.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <utility>

using namespace a0::phase0::experimental;
namespace m2e=a0::m2::experimental;

namespace {
int checks=0,failures=0;
void Check(bool ok,const char* what,int line){++checks;if(!ok){++failures;std::cerr<<"FAIL line "<<line<<": "<<what<<'\n';}}
#define CHECK(x) Check((x),#x,__LINE__)

bool SameBits(double a,double b){return std::memcmp(&a,&b,sizeof a)==0;}
bool SameMap(const m2e::StillToLiveMapping& a,const m2e::StillToLiveMapping& b){
    return a.still.width==b.still.width && a.still.height==b.still.height && a.live.width==b.live.width && a.live.height==b.live.height &&
        SameBits(a.scale_x,b.scale_x) && SameBits(a.scale_y,b.scale_y) && SameBits(a.offset_x,b.offset_x) && SameBits(a.offset_y,b.offset_y);
}

// The values of the generated header, written out again so that a swapped field shows. They are made up, not measured: the nominal
// scale (640/7360 across, 424/4912 down) times a made-up factor (A: 1.0035 and 1.0020, B: 1.0050 and 1.0010), rounded to 10 digits, and an offset
// chosen by hand. TheValuesAreMadeUp holds how they are made.
constexpr double kAScaleX=0.0872608696,kAScaleY=0.0864918567,kAOffsetX=0.3,kAOffsetY=-0.2;
constexpr double kBScaleX=0.0873913043,kBScaleY=0.0864055375,kBOffsetX=1.0,kBOffsetY=0.4;

void TheValuesAreMadeUp(){
    std::cout<<"the build's values are the nominal scale times a made-up factor, not a measurement\n";
    const double nominal_x=640.0/7360.0,nominal_y=424.0/4912.0;
    CHECK(std::abs(kAScaleX/nominal_x-1.0035)<1e-9 && std::abs(kAScaleY/nominal_y-1.0020)<1e-9);
    CHECK(std::abs(kBScaleX/nominal_x-1.0050)<1e-9 && std::abs(kBScaleY/nominal_y-1.0010)<1e-9);
    // The offsets are small numbers chosen by hand (one decimal place).
    for(const double offset:{kAOffsetX,kAOffsetY,kBOffsetX,kBOffsetY})CHECK(std::abs(offset*10.0-std::round(offset*10.0))<1e-12);
}

void TheLiveViewFrameGetsTheBuildValues(){
    std::cout<<"the 640x424 frame gets the build's values, per camera\n";
    static_assert(kLiveViewMapMeasuredBuild,"this binary is given values");
    const auto maps=LiveViewMapsFor(640,424);
    CHECK(maps.source==LiveViewMapSource::measured);
    CHECK(std::string(kLiveViewMapProvenance)=="synthetic" && std::string(kLiveViewMapBuildLabel)=="synthetic");
    for(const auto* map:{&maps.camera_a,&maps.camera_b}){
        CHECK(map->still.width==7360 && map->still.height==4912 && map->live.width==640 && map->live.height==424);
    }
    CHECK(SameBits(maps.camera_a.scale_x,kAScaleX) && SameBits(maps.camera_a.scale_y,kAScaleY));
    CHECK(SameBits(maps.camera_a.offset_x,kAOffsetX) && SameBits(maps.camera_a.offset_y,kAOffsetY));
    CHECK(SameBits(maps.camera_b.scale_x,kBScaleX) && SameBits(maps.camera_b.scale_y,kBScaleY));
    CHECK(SameBits(maps.camera_b.offset_x,kBOffsetX) && SameBits(maps.camera_b.offset_y,kBOffsetY));
    // The two cameras differ in every field, so a swap of A and B, or of x and y, cannot pass.
    CHECK(!SameBits(maps.camera_a.scale_x,maps.camera_b.scale_x) && !SameBits(maps.camera_a.scale_y,maps.camera_b.scale_y));
    CHECK(!SameBits(maps.camera_a.offset_x,maps.camera_b.offset_x) && !SameBits(maps.camera_a.offset_y,maps.camera_b.offset_y));
    CHECK(LiveViewMapIsPlausible(maps.camera_a) && LiveViewMapIsPlausible(maps.camera_b));
    // The measured S is not the nominal one.
    CHECK(!SameMap(maps.camera_a,D810NominalLiveViewMap(640,424)) && !SameMap(maps.camera_b,D810NominalLiveViewMap(640,424)));
}

void OtherSizesGetTheNominalS(){
    std::cout<<"every other size gets the nominal S of that size\n";
    const std::pair<std::uint32_t,std::uint32_t> sizes[]{{400,267},{320,212},{639,424},{640,423},{424,640},{1,1},{7360,4912}};
    for(const auto& [w,h]:sizes){
        const auto maps=LiveViewMapsFor(w,h);
        CHECK(maps.source==LiveViewMapSource::nominal);
        CHECK(SameMap(maps.camera_a,D810NominalLiveViewMap(w,h)) && SameMap(maps.camera_b,D810NominalLiveViewMap(w,h)));
        CHECK(maps.camera_a.offset_x==0 && maps.camera_a.offset_y==0 && maps.camera_b.offset_x==0 && maps.camera_b.offset_y==0);
        CHECK(maps.camera_a.scale_x==static_cast<double>(w)/7360.0 && maps.camera_a.scale_y==static_cast<double>(h)/4912.0);
    }
}

void PlausibilityBounds(){
    std::cout<<"the plausibility bounds\n";
    const auto nominal=D810NominalLiveViewMap(640,424);
    CHECK(LiveViewMapIsPlausible(nominal));
    const auto with=[&](double sx,double sy,double ox,double oy){auto m=nominal;m.scale_x=nominal.scale_x*sx;m.scale_y=nominal.scale_y*sy;m.offset_x=ox;m.offset_y=oy;return m;};
    CHECK(LiveViewMapIsPlausible(with(1.009,0.991,2.9,-2.9)));
    CHECK(!LiveViewMapIsPlausible(with(1.011,1,0,0)) && !LiveViewMapIsPlausible(with(1,0.989,0,0)));
    CHECK(!LiveViewMapIsPlausible(with(1,1,3.1,0)) && !LiveViewMapIsPlausible(with(1,1,0,-3.1)));
    const double nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
    CHECK(!LiveViewMapIsPlausible(with(1,1,nan,0)) && !LiveViewMapIsPlausible(with(1,1,0,inf)));
    auto bad=nominal;bad.scale_x=nan;CHECK(!LiveViewMapIsPlausible(bad));
    bad=nominal;bad.scale_y=0;CHECK(!LiveViewMapIsPlausible(bad));
    bad=nominal;bad.live.width=0;CHECK(!LiveViewMapIsPlausible(bad));
    bad=nominal;bad.still.height=0;CHECK(!LiveViewMapIsPlausible(bad));
}

void TheLogNeverCarriesAValue(){
    std::cout<<"the log fields say where S came from and carry no value\n";
    const auto measured=LiveViewMapLogFields(LiveViewMapsFor(640,424));
    CHECK(measured.find("live_view_map=measured")==0 && measured.find("live_view_map_id=")!=std::string::npos);
    for(const char* digits:{"0.087","0.0864","0.3","-0.2","1.0","0.4"})CHECK(measured.find(digits)==std::string::npos);
    const auto nominal=LiveViewMapLogFields(LiveViewMapsFor(400,267));
    CHECK(nominal=="live_view_map=nominal");
}
} // namespace

int main(){
    TheValuesAreMadeUp();
    TheLiveViewFrameGetsTheBuildValues();
    OtherSizesGetTheNominalS();
    PlausibilityBounds();
    TheLogNeverCarriesAValue();
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
