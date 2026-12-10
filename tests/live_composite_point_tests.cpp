// One point of the picture of C, and back (live_composite_point.hpp, #442). Pure geometry, so the test builds its own plan-like geometry from
// made-up coordinate tables (no value of the rig's registration, no frame of a camera):
//  - the forward step is compared with the table's own value (the orientation, the reduction by the divisor and the rounding written out again
//    below), in both mounts;
//  - a pixel that the source does not show is moved along its row towards the seam to the nearest column that it shows, and a row without one
//    gives "not shown"; a table value that is not finite or lies outside the reduced frame is never used;
//  - a pixel outside the picture, and a JPEG that is not the size the picture was drawn from, are told apart;
//  - the way back: a rectangle of the JPEG around a forward point comes back to a rectangle of the picture that holds the pixel, within one pixel
//    of its middle, in both mounts; a rectangle outside the JPEG or a middle that no pixel shows gives nothing;
//  - LiveReducedDivisor is the divisor that ReduceLiveFrame reduces by (the same frame sizes).
// Camera free and window free; no file is read or written.
#include "a0/phase0/experimental/live_composite_frame.hpp"
#include "a0/phase0/experimental/live_composite_point.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace px=a0::phase0::experimental;
namespace m2=a0::m2::experimental;
namespace render=a0::m2::render;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)

// The made-up picture: 300 x 100, the reduced frames 640 x 400 (a JPEG of 1280 x 800, divisor 2). A shows the columns 0..199 and B the columns
// 100..299 (they overlap at 100..199, the seam is at 150). Neither shows a row from 95 on. The table values are linear in the output pixel.
constexpr std::uint32_t kOutW=300,kOutH=100,kSeam=150;
constexpr unsigned kViewW=640,kViewH=400,kJpegW=1280,kJpegH=800;

px::LiveCompositeGeometry MakeGeometry(bool turned){
    auto mapped=std::make_shared<m2::MappedFixedSeamInput>();
    mapped->width=kOutW;mapped->height=kOutH;
    mapped->camera_a=[](render::Point p,render::Point& out){
        if(p.x>=200.0 || p.y>=95.0)return false;
        out={p.x*3.0+0.5,p.y*4.0};return true;
    };
    mapped->camera_b=[](render::Point p,render::Point& out){
        if(p.x<100.0 || p.y>=95.0)return false;
        out={(p.x-100.0)*3.0,p.y*4.0};return true;
    };
    px::LiveCompositeGeometry geometry;
    geometry.output_width=kOutW;geometry.output_height=kOutH;geometry.view_width=kViewW;geometry.view_height=kViewH;
    geometry.seam_column=kSeam;geometry.turned=turned;geometry.tables=mapped;
    return geometry;
}

// The forward step written out again: the table's position, turned when the mount is, times the divisor, rounded.
std::pair<std::uint32_t,std::uint32_t> Expected(bool turned,double u,double v,unsigned divisor){
    if(turned){u=kViewW-1.0-u;v=kViewH-1.0-v;}
    return {static_cast<std::uint32_t>(std::llround(u*divisor)),static_cast<std::uint32_t>(std::llround(v*divisor))};
}

struct TestFrame{int width{},height{};std::vector<unsigned char> bytes;};

void ForwardTests(bool turned){
    using Kind=px::LiveCompositePointKind;
    using Side=px::LiveCompositeSide;
    const auto geometry=MakeGeometry(turned);
    // A pixel that both show: the table's own value.
    auto a=px::LiveCompositeToJpeg(geometry,Side::First,50,10,kJpegW,kJpegH);
    const auto expected_a=Expected(turned,50*3.0+0.5,10*4.0,2);
    CHECK(a.kind==Kind::Shown);CHECK(a.x==expected_a.first);CHECK(a.y==expected_a.second);CHECK(a.column==50);
    auto b=px::LiveCompositeToJpeg(geometry,Side::Second,250,20,kJpegW,kJpegH);
    const auto expected_b=Expected(turned,(250-100)*3.0,20*4.0,2);
    CHECK(b.kind==Kind::Shown);CHECK(b.x==expected_b.first);CHECK(b.y==expected_b.second);CHECK(b.column==250);
    // The same pixel of the overlap is in both pictures, each at its own place.
    const auto both_a=px::LiveCompositeToJpeg(geometry,Side::First,120,30,kJpegW,kJpegH);
    const auto both_b=px::LiveCompositeToJpeg(geometry,Side::Second,120,30,kJpegW,kJpegH);
    CHECK(both_a.kind==Kind::Shown && both_b.kind==Kind::Shown);
    CHECK(both_a.x!=both_b.x);
    // A shows nothing at column 250: the nearest column towards the seam that it shows is 199.
    const auto edge_a=px::LiveCompositeToJpeg(geometry,Side::First,250,20,kJpegW,kJpegH);
    const auto expected_edge_a=Expected(turned,199*3.0+0.5,20*4.0,2);
    CHECK(edge_a.kind==Kind::Edge);CHECK(edge_a.column==199);CHECK(edge_a.x==expected_edge_a.first);CHECK(edge_a.y==expected_edge_a.second);
    // B shows nothing at column 20: the nearest column towards the seam is 100.
    const auto edge_b=px::LiveCompositeToJpeg(geometry,Side::Second,20,20,kJpegW,kJpegH);
    const auto expected_edge_b=Expected(turned,0.0,20*4.0,2);
    CHECK(edge_b.kind==Kind::Edge);CHECK(edge_b.column==100);CHECK(edge_b.x==expected_edge_b.first);CHECK(edge_b.y==expected_edge_b.second);
    // A row that neither shows (from row 95): no column of the row is shown, so nothing is placed.
    CHECK(px::LiveCompositeToJpeg(geometry,Side::First,250,97,kJpegW,kJpegH).kind==Kind::NotShown);
    CHECK(px::LiveCompositeToJpeg(geometry,Side::Second,20,97,kJpegW,kJpegH).kind==Kind::NotShown);
    CHECK(px::LiveCompositeToJpeg(geometry,Side::First,50,97,kJpegW,kJpegH).kind==Kind::NotShown);
    // Outside the picture, and a JPEG of another size.
    CHECK(px::LiveCompositeToJpeg(geometry,Side::First,kOutW,10,kJpegW,kJpegH).kind==Kind::OutsidePicture);
    CHECK(px::LiveCompositeToJpeg(geometry,Side::First,10,kOutH,kJpegW,kJpegH).kind==Kind::OutsidePicture);
    CHECK(px::LiveCompositeToJpeg(geometry,Side::First,50,10,1000,800).kind==Kind::SizeDiffers);
    CHECK(px::LiveCompositeToJpeg(geometry,Side::First,50,10,0,800).kind==Kind::SizeDiffers);
    CHECK(px::LiveCompositeToJpeg({},Side::First,50,10,kJpegW,kJpegH).kind==Kind::OutsidePicture);
    // The pixel of the JPEG is always a pixel of the JPEG.
    for(std::uint32_t x=0;x<kOutW;x+=7)for(std::uint32_t y=0;y<kOutH;y+=9){
        const auto point=px::LiveCompositeToJpeg(geometry,Side::First,x,y,kJpegW,kJpegH);
        if(point.kind==Kind::Shown || point.kind==Kind::Edge)CHECK(point.x<kJpegW && point.y<kJpegH);
    }
}

void NonFiniteTests(){
    using Kind=px::LiveCompositePointKind;
    // A table that gives a value that is not finite, or outside the reduced frame, is not a pixel that it shows: it is never made a whole number.
    auto mapped=std::make_shared<m2::MappedFixedSeamInput>();
    mapped->width=kOutW;mapped->height=kOutH;
    mapped->camera_a=[](render::Point p,render::Point& out){
        if(p.x<10){out={std::numeric_limits<double>::quiet_NaN(),1.0};return true;}
        if(p.x<20){out={std::numeric_limits<double>::infinity(),1.0};return true;}
        if(p.x<30){out={-0.5,1.0};return true;}
        if(p.x<40){out={static_cast<double>(kViewW),1.0};return true;}
        out={p.x,p.y};return true;
    };
    mapped->camera_b=[](render::Point,render::Point&){return false;};
    px::LiveCompositeGeometry geometry;
    geometry.output_width=kOutW;geometry.output_height=kOutH;geometry.view_width=kViewW;geometry.view_height=kViewH;
    geometry.seam_column=kSeam;geometry.turned=false;geometry.tables=mapped;
    const auto first=px::LiveCompositeSide::First;
    // Column 5 gives NaN: the nearest column towards the seam that gives a usable value is 40.
    const auto nan_point=px::LiveCompositeToJpeg(geometry,first,5,10,kJpegW,kJpegH);
    CHECK(nan_point.kind==Kind::Edge);CHECK(nan_point.column==40);
    CHECK(px::LiveCompositeToJpeg(geometry,first,15,10,kJpegW,kJpegH).column==40);
    CHECK(px::LiveCompositeToJpeg(geometry,first,25,10,kJpegW,kJpegH).column==40);
    CHECK(px::LiveCompositeToJpeg(geometry,first,35,10,kJpegW,kJpegH).column==40);
    CHECK(px::LiveCompositeToJpeg(geometry,first,40,10,kJpegW,kJpegH).kind==Kind::Shown);
    // B shows nothing anywhere: nothing is placed.
    CHECK(px::LiveCompositeToJpeg(geometry,px::LiveCompositeSide::Second,200,10,kJpegW,kJpegH).kind==Kind::NotShown);
    // A table that throws shows nothing.
    mapped->camera_b=[](render::Point,render::Point&)->bool{throw std::runtime_error("table");};
    CHECK(px::LiveCompositeToJpeg(geometry,px::LiveCompositeSide::Second,200,10,kJpegW,kJpegH).kind==Kind::NotShown);
}

void BackTests(bool turned){
    using Side=px::LiveCompositeSide;
    const auto geometry=MakeGeometry(turned);
    // A rectangle around a forward point comes back to a rectangle of the picture that holds the pixel, within one pixel of its middle.
    const struct {Side side;std::uint32_t x,y;} cases[]{{Side::First,50,10},{Side::First,180,60},{Side::Second,120,30},{Side::Second,250,80},{Side::First,0,0},{Side::Second,290,90}};
    for(const auto& item:cases){
        const auto point=px::LiveCompositeToJpeg(geometry,item.side,item.x,item.y,kJpegW,kJpegH);
        CHECK(point.kind==px::LiveCompositePointKind::Shown);
        const std::uint32_t half_w=20,half_h=10;
        const std::uint32_t left=point.x>half_w?point.x-half_w:0,top=point.y>half_h?point.y-half_h:0;
        const std::uint32_t width=std::min<std::uint32_t>(2*half_w+1,kJpegW-left),height=std::min<std::uint32_t>(2*half_h+1,kJpegH-top);
        const auto rect=px::LiveCompositeRectOfJpegRect(geometry,item.side,left,top,width,height,kJpegW,kJpegH);
        CHECK(rect.has_value());
        if(!rect)continue;
        CHECK(rect->x<=item.x && item.x<rect->x+rect->width);
        CHECK(rect->y<=item.y && item.y<rect->y+rect->height);
        CHECK(rect->x+rect->width<=kOutW && rect->y+rect->height<=kOutH);
        // The middle of the rectangle of the JPEG is the forward point unless the rectangle was cut at an edge of the JPEG.
        if(left+half_w==point.x && top+half_h==point.y && width==2*half_w+1 && height==2*half_h+1){
            const double middle_x=rect->x+(rect->width-1)/2.0,middle_y=rect->y+(rect->height-1)/2.0;
            CHECK(std::abs(middle_x-item.x)<=1.0);
            CHECK(std::abs(middle_y-item.y)<=1.0);
        }
    }
    // A rectangle that is not inside the JPEG, or a JPEG of another size, gives nothing.
    CHECK(!px::LiveCompositeRectOfJpegRect(geometry,Side::First,kJpegW-5,100,10,10,kJpegW,kJpegH));
    CHECK(!px::LiveCompositeRectOfJpegRect(geometry,Side::First,100,kJpegH,10,10,kJpegW,kJpegH));
    CHECK(!px::LiveCompositeRectOfJpegRect(geometry,Side::First,100,100,0,10,kJpegW,kJpegH));
    CHECK(!px::LiveCompositeRectOfJpegRect(geometry,Side::First,100,100,10,10,1000,800));
    // A middle that no output pixel is near (the lowest rows of the frame are beyond every value of A's table when the frame is not turned),
    // and a geometry without tables.
    if(!turned)CHECK(!px::LiveCompositeRectOfJpegRect(geometry,Side::First,100,780,10,10,kJpegW,kJpegH));
    CHECK(!px::LiveCompositeRectOfJpegRect({},Side::First,100,100,10,10,kJpegW,kJpegH));
}

void DivisorTests(){
    CHECK(px::LiveReducedDivisor(1,1)==1);
    CHECK(px::LiveReducedDivisor(640,480)==1);
    CHECK(px::LiveReducedDivisor(641,100)==2);
    CHECK(px::LiveReducedDivisor(1280,854)==2);
    CHECK(px::LiveReducedDivisor(1281,855)==3);
    CHECK(px::LiveReducedDivisor(4256,2832)==7);
    CHECK(px::LiveReducedDivisor(0,0)==1);
    // ReduceLiveFrame reduces by that divisor: the size of the reduced frame is the size over the divisor, and the longer side is at most 640.
    const struct {int w,h;} sizes[]{{640,480},{641,100},{1280,854},{1281,855},{1024,683}};
    for(const auto& size:sizes){
        TestFrame frame;frame.width=size.w;frame.height=size.h;
        frame.bytes.assign(static_cast<std::size_t>(size.w)*size.h*4,0);
        const auto reduced=px::ReduceLiveFrame(frame);
        const unsigned divisor=px::LiveReducedDivisor(size.w,size.h);
        CHECK(reduced.width==static_cast<unsigned>(size.w)/divisor);
        CHECK(reduced.height==static_cast<unsigned>(size.h)/divisor);
        CHECK(std::max(reduced.width,reduced.height)<=px::kLiveFrameReducedDimension);
    }
}
}

int main(){
    ForwardTests(false);
    ForwardTests(true);
    NonFiniteTests();
    BackTests(false);
    BackTests(true);
    DivisorTests();
    std::cout<<"live composite point: "<<checks<<" checks, "<<failures<<" failures\n";
    return failures==0?0:1;
}
