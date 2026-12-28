// One point of the picture of C, and back (live_composite_point.hpp, #442). Pure geometry, so the test builds its own plan-like geometry from
// made-up coordinate tables (no value of the rig's registration, no frame of a camera):
//  - the forward step is compared with the table's own value (the orientation, the reduction by the divisor and the rounding written out again
//    below), in both mounts;
//  - a pixel that the source does not show is moved along its row towards the seam to the nearest column that it shows, and a row without one
//    gives "not shown"; a table value that is not finite or lies outside the reduced frame is never used;
//  - a pixel outside the picture, and a JPEG that is not the size the picture was drawn from, are told apart;
//  - the way back: a rectangle of the JPEG around a forward point comes back to a rectangle of the picture that holds the pixel, within one pixel
//    of its middle, in both mounts; a rectangle outside the JPEG or a middle that no pixel shows gives nothing;
//  - LiveReducedDivisor is the divisor that ReduceLiveFrame reduces by (the same frame sizes);
//  - the overlap rows of a plan (#454): the run of each row equals a brute-force search over both tables and MappedFixedSeamBand's own result;
//    B moved by some columns moves B's edge by as many and leaves A's edge, a turn of B tilts B's edge; a plan with no picture, a seam that no
//    run holds, a row without both sources, tables that throw or give no number have no rows, and never throw.
// Camera free and window free; no file is read or written.
#include "a0/phase0/experimental/live_composite_frame.hpp"
#include "a0/phase0/experimental/live_composite_point.hpp"
#include "live_turn_reference.hpp"
#include "rig_turn_cases.hpp"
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

// ---- The overlap of the two sources, row by row (#454) ----
// A plan-like made-up pair of tables on the picture above (300 x 100, reduced frames 640 x 400). A is x*3 (covered while the position is inside
// the 640 x 400 frame: the columns up to 213). B is the picture shifted by `shift` columns and turned by `tilt` columns for each row about row 50,
// (x-100+shift-tilt*(y-50))*3, so B covers the columns from 100-shift+tilt*(y-50). The left edge of the overlap is the edge of B, the right edge
// the edge of A. The brute force below asks the two tables for every column, so it does not share the scan of the search.
struct OverlapTables{double shift{},tilt{};};

std::shared_ptr<const m2::MappedFixedSeamInput> MakeOverlapInput(const OverlapTables& tables){
    auto mapped=std::make_shared<m2::MappedFixedSeamInput>();
    mapped->width=kOutW;mapped->height=kOutH;
    mapped->camera_a=[](render::Point p,render::Point& out){out={p.x*3.0,p.y*4.0};return true;};
    mapped->camera_b=[tables](render::Point p,render::Point& out){
        out={(p.x-100.0+tables.shift-tables.tilt*(p.y-50.0))*3.0,p.y*4.0};return true;
    };
    return mapped;
}

px::FixedPreviewPlan MakeOverlapPlan(std::shared_ptr<const m2::MappedFixedSeamInput> mapped){
    px::FixedPreviewPlan plan;
    plan.view_width=kViewW;plan.view_height=kViewH;
    plan.output_width=kOutW;plan.output_height=kOutH;
    plan.view.seam_column=kSeam;
    plan.mapped=std::move(mapped);
    return plan;
}

bool CoveredBy(const render::OutputToCamera& table,unsigned x,unsigned y,unsigned width,unsigned height){
    render::Point raw{};
    return table({double(x),double(y)},raw) && raw.x>=0.0 && raw.y>=0.0 && raw.x<double(width) && raw.y<double(height);
}

// Every column of every row is asked of both tables. Returns false when a row is not one run.
bool BruteForceBand(const m2::MappedFixedSeamInput& input,unsigned view_w,unsigned view_h,std::vector<m2::MappedOverlapRow>& rows){
    rows.assign(input.height,{});
    for(std::uint32_t y=0;y<input.height;++y){
        bool any=false;std::uint32_t first=0,end=0;
        for(std::uint32_t x=0;x<input.width;++x){
            if(!CoveredBy(input.camera_a,x,y,view_w,view_h) || !CoveredBy(input.camera_b,x,y,view_w,view_h))continue;
            if(!any){any=true;first=x;end=x+1;}
            else if(x==end)end=x+1;
            else return false;
        }
        if(!any)return false;
        rows[y]={first,end};
    }
    return true;
}

void OverlapRangeTests(){
    // The range of every row is what the brute force finds, for tables that are straight, shifted and turned (the scan of the search steps by
    // eight columns, so the edges are at every remainder over the rows of the turned pair).
    const OverlapTables cases[]{{0.0,0.0},{4.0,0.0},{-4.0,0.0},{2.0,0.04},{-3.0,0.07},{0.0,-0.05},{11.0,0.0}};
    for(const auto& tables:cases){
        const auto input=MakeOverlapInput(tables);
        std::vector<m2::MappedOverlapRow> expected;
        CHECK(BruteForceBand(*input,kViewW,kViewH,expected));
        const auto rows=px::LiveCompositeOverlapOf(MakeOverlapPlan(input));
        CHECK(rows!=nullptr);
        if(!rows)continue;
        CHECK(rows->size()==kOutH);
        bool same=rows->size()==expected.size();
        for(std::size_t y=0;same && y<expected.size();++y)same=(*rows)[y].first==expected[y].first && (*rows)[y].end==expected[y].end;
        CHECK(same);
        // The two edges: both sources show the columns inside, and one of them does not show the column next to either edge.
        for(std::uint32_t y=0;y<kOutH;y+=11){
            const auto row=(*rows)[y];
            CHECK(row.first<=kSeam && kSeam<row.end && row.end<=kOutW);
            for(const std::uint32_t x:{row.first,row.end-1}){
                CHECK(CoveredBy(input->camera_a,x,y,kViewW,kViewH) && CoveredBy(input->camera_b,x,y,kViewW,kViewH));
            }
            if(row.first>0)CHECK(!(CoveredBy(input->camera_a,row.first-1,y,kViewW,kViewH) && CoveredBy(input->camera_b,row.first-1,y,kViewW,kViewH)));
            if(row.end<kOutW)CHECK(!(CoveredBy(input->camera_a,row.end,y,kViewW,kViewH) && CoveredBy(input->camera_b,row.end,y,kViewW,kViewH)));
        }
    }
    // It is the search that the renderer makes, on frames of the size that the tables point into: the same rows as MappedFixedSeamBand.
    {
        const auto input=MakeOverlapInput({2.0,0.04});
        render::BgrImage blank{kViewW,kViewH,{}};
        blank.bgr.assign(static_cast<std::size_t>(kViewW)*kViewH*3,0);
        const auto direct=m2::MappedFixedSeamBand(blank,blank,*input);
        const auto rows=px::LiveCompositeOverlapOf(MakeOverlapPlan(input));
        CHECK(rows!=nullptr && rows->size()==direct.size());
        bool same=rows!=nullptr && rows->size()==direct.size();
        for(std::size_t y=0;same && y<direct.size();++y)same=(*rows)[y].first==direct[y].first && (*rows)[y].end==direct[y].end;
        CHECK(same);
    }
    // The size of the reduced frame is the size that the tables point into: a narrower frame ends A's run sooner (the position 3x must be
    // inside it), and a frame that is not as high ends every row (no row is then covered, so there is nothing).
    {
        auto plan=MakeOverlapPlan(MakeOverlapInput({0.0,0.0}));
        plan.view_width=600;
        const auto rows=px::LiveCompositeOverlapOf(plan);
        CHECK(rows!=nullptr && rows->front().first==100 && rows->front().end==200);
        auto low=MakeOverlapPlan(MakeOverlapInput({0.0,0.0}));
        low.view_height=100;
        CHECK(px::LiveCompositeOverlapOf(low)==nullptr);
    }
}

void OverlapMovesWithTheTablesTests(){
    const auto straight=px::LiveCompositeOverlapOf(MakeOverlapPlan(MakeOverlapInput({0.0,0.0})));
    CHECK(straight!=nullptr);
    if(!straight)return;
    // The straight pair: the same run on every row, B's edge at 100 and A's at 214.
    for(const auto& row:*straight){CHECK(row.first==100 && row.end==214);}
    // B moved by 4 columns: B's edge moves by the same amount in every row, A's edge does not move.
    const auto shifted=px::LiveCompositeOverlapOf(MakeOverlapPlan(MakeOverlapInput({4.0,0.0})));
    CHECK(shifted!=nullptr);
    if(shifted){
        for(std::size_t y=0;y<shifted->size();++y){
            CHECK((*shifted)[y].first+4==(*straight)[y].first);
            CHECK((*shifted)[y].end==(*straight)[y].end);
        }
    }
    const auto other_way=px::LiveCompositeOverlapOf(MakeOverlapPlan(MakeOverlapInput({-6.0,0.0})));
    CHECK(other_way!=nullptr);
    if(other_way){
        for(std::size_t y=0;y<other_way->size();++y){
            CHECK((*other_way)[y].first==(*straight)[y].first+6);
            CHECK((*other_way)[y].end==(*straight)[y].end);
        }
    }
    // B turned: B's edge tilts, from row to row, by the tilt; A's edge stays straight.
    const auto turned=px::LiveCompositeOverlapOf(MakeOverlapPlan(MakeOverlapInput({0.0,0.05})));
    CHECK(turned!=nullptr);
    if(turned){
        bool non_decreasing=true;
        for(std::size_t y=1;y<turned->size();++y)non_decreasing=non_decreasing && (*turned)[y].first>=(*turned)[y-1].first;
        CHECK(non_decreasing);
        CHECK(turned->back().first>turned->front().first+3);
        for(std::size_t y=0;y<turned->size();++y)CHECK((*turned)[y].end==(*straight)[y].end);
        // Turned the other way, the edge tilts the other way.
        const auto back=px::LiveCompositeOverlapOf(MakeOverlapPlan(MakeOverlapInput({0.0,-0.05})));
        CHECK(back!=nullptr && back->back().first+3<back->front().first);
    }
}

void OverlapSharedAndRefusedTests(){
    // A plan is never changed, and the same plan gives the same rows each time it is asked.
    const auto plan=MakeOverlapPlan(MakeOverlapInput({2.0,0.04}));
    const auto first=px::LiveCompositeOverlapOf(plan);
    const auto second=px::LiveCompositeOverlapOf(plan);
    CHECK(first!=nullptr && second!=nullptr);
    if(first && second){
        bool same=first->size()==second->size();
        for(std::size_t y=0;same && y<first->size();++y)same=(*first)[y].first==(*second)[y].first && (*first)[y].end==(*second)[y].end;
        CHECK(same);
    }
    // A plan that draws no picture, or has no tables, or whose tables are not the size of its picture, has no rows.
    {
        auto skipped=plan;skipped.skip=m2::FixedCompositeSkip::size_differs;
        CHECK(px::LiveCompositeOverlapOf(skipped)==nullptr);
        auto none=plan;none.mapped=nullptr;
        CHECK(px::LiveCompositeOverlapOf(none)==nullptr);
        CHECK(px::LiveCompositeOverlapOf(px::FixedPreviewPlan{})==nullptr);
        auto wider=plan;wider.output_width=kOutW+1;
        CHECK(px::LiveCompositeOverlapOf(wider)==nullptr);
        auto taller=plan;taller.output_height=kOutH+1;
        CHECK(px::LiveCompositeOverlapOf(taller)==nullptr);
        auto no_frame=plan;no_frame.view_width=0;
        CHECK(px::LiveCompositeOverlapOf(no_frame)==nullptr);
        auto outside=plan;outside.view.seam_column=kOutW;
        CHECK(px::LiveCompositeOverlapOf(outside)==nullptr);
    }
    // A seam that is not inside the run of a row is not a band that a screen can paint: no rows, and no exception.
    {
        auto left=plan;left.view.seam_column=90;           // B starts at about 100: the seam is left of the run
        CHECK(px::LiveCompositeOverlapOf(left)==nullptr);
        auto right=plan;right.view.seam_column=230;        // A ends at 213: the seam is right of the run
        CHECK(px::LiveCompositeOverlapOf(right)==nullptr);
        // The seam may sit on the last column of every run (A's edge is straight at 214) and not one column further.
        auto last=plan;last.view.seam_column=213;
        CHECK(px::LiveCompositeOverlapOf(last)!=nullptr);
        auto past=plan;past.view.seam_column=214;
        CHECK(px::LiveCompositeOverlapOf(past)==nullptr);
    }
    // A row that no column of both covers, tables that throw, and positions that are not numbers: no rows, and no exception.
    {
        auto input=std::make_shared<m2::MappedFixedSeamInput>(*MakeOverlapInput({0.0,0.0}));
        input->camera_a=[](render::Point p,render::Point& out){
            if(p.y==10.0)return false;
            out={p.x*3.0,p.y*4.0};return true;
        };
        CHECK(px::LiveCompositeOverlapOf(MakeOverlapPlan(input))==nullptr);
        auto throwing=std::make_shared<m2::MappedFixedSeamInput>(*MakeOverlapInput({0.0,0.0}));
        throwing->camera_b=[](render::Point,render::Point&)->bool{throw std::runtime_error("table");};
        CHECK(px::LiveCompositeOverlapOf(MakeOverlapPlan(throwing))==nullptr);
        auto not_a_number=std::make_shared<m2::MappedFixedSeamInput>(*MakeOverlapInput({0.0,0.0}));
        not_a_number->camera_a=[](render::Point,render::Point& out){out={std::numeric_limits<double>::quiet_NaN(),0.0};return true;};
        CHECK(px::LiveCompositeOverlapOf(MakeOverlapPlan(not_a_number))==nullptr);
        // A row that is two runs (a column of A missing between two that it shows) is not a band either.
        auto gap=std::make_shared<m2::MappedFixedSeamInput>(*MakeOverlapInput({0.0,0.0}));
        gap->camera_a=[](render::Point p,render::Point& out){
            if(p.y==20.0 && p.x>=150.0 && p.x<154.0)return false;
            out={p.x*3.0,p.y*4.0};return true;
        };
        const auto gap_rows=px::LiveCompositeOverlapOf(MakeOverlapPlan(gap));
        // The search keeps the run that holds its first covered column (the coarse scan): row 20 then ends at 150, which is not past the seam.
        CHECK(gap_rows==nullptr);
    }
}

// ---- Quarter turns by side (#463 stage 2) ----
// The made-up picture above with each side's frame turned by the count of its side: the table value is the stored-order value of MakeGeometry
// turned by TurnPoint over the stored size 640 x 400, so a frame of an odd count is 400 x 640. The stored-order value is the same for every
// placement, so the pixel of the JPEG must be too.
px::LiveCompositeGeometry MakeTurnedGeometry(const m2::RigPlacement& placement){
    const auto turns=m2::SideTurnsOf(placement);
    auto mapped=std::make_shared<m2::MappedFixedSeamInput>();
    mapped->width=kOutW;mapped->height=kOutH;
    mapped->camera_a=[k=turns.left](render::Point p,render::Point& out){
        if(p.x>=200.0 || p.y>=95.0)return false;
        out=m2::TurnPoint({p.x*3.0+0.5,p.y*4.0},kViewW,kViewH,k);return true;
    };
    mapped->camera_b=[k=turns.right](render::Point p,render::Point& out){
        if(p.x<100.0 || p.y>=95.0)return false;
        out=m2::TurnPoint({(p.x-100.0)*3.0,p.y*4.0},kViewW,kViewH,k);return true;
    };
    px::LiveCompositeGeometry geometry;
    geometry.output_width=kOutW;geometry.output_height=kOutH;geometry.view_width=kViewW;geometry.view_height=kViewH;
    geometry.seam_column=kSeam;geometry.tables=mapped;geometry.placement=placement;geometry.turns=turns;
    return geometry;
}

// T-B3: for the twelve placements, a click of the picture names the camera of its side (the alias of the placement) and the pixel of that
// camera's JPEG in the stored order: the pixel of the upright geometry, within one pixel of the JPEG; a rectangle of the JPEG around it comes
// back to a rectangle of the picture that holds the click.
void QuarterTurnClickTests(){
    using Kind=px::LiveCompositePointKind;
    using Side=px::LiveCompositeSide;
    const auto upright=MakeGeometry(false);
    const struct {std::uint32_t x,y;} pixels[]{{50,10},{180,60},{120,30},{250,80},{0,0},{290,90},{250,20},{20,20},{150,94},{299,97}};
    for(std::size_t i=0;i<kTwelvePlacements.size();++i){
        const auto& placement=kTwelvePlacements[i];
        const std::string label="QuarterTurnClickTests #"+std::to_string(i);
        const auto geometry=MakeTurnedGeometry(placement);
        Check(px::LiveCompositeAliasAt(geometry,Side::First)==m2::RigBodyAlias(placement.left.body) &&
            px::LiveCompositeAliasAt(geometry,Side::Second)==m2::RigBodyAlias(placement.right.body),label.c_str());
        Check(px::LiveCompositeTurnsInEffect(geometry)==m2::SideTurnsOf(placement),label.c_str());
        for(const Side side:{Side::First,Side::Second})for(const auto& pixel:pixels){
            const auto want=px::LiveCompositeToJpeg(upright,side,pixel.x,pixel.y,kJpegW,kJpegH);
            const auto got=px::LiveCompositeToJpeg(geometry,side,pixel.x,pixel.y,kJpegW,kJpegH);
            const bool placed=want.kind==Kind::Shown || want.kind==Kind::Edge;
            Check(got.kind==want.kind && (!placed || (got.column==want.column && std::abs(double(got.x)-double(want.x))<=1.0 &&
                std::abs(double(got.y)-double(want.y))<=1.0 && got.x<kJpegW && got.y<kJpegH)),label.c_str());
            if(want.kind!=Kind::Shown)continue;
            const std::uint32_t half_w=20,half_h=10;
            const std::uint32_t left=got.x>half_w?got.x-half_w:0,top=got.y>half_h?got.y-half_h:0;
            const std::uint32_t width=std::min<std::uint32_t>(2*half_w+1,kJpegW-left),height=std::min<std::uint32_t>(2*half_h+1,kJpegH-top);
            const auto rect=px::LiveCompositeRectOfJpegRect(geometry,side,left,top,width,height,kJpegW,kJpegH);
            Check(rect.has_value() && rect->x<=pixel.x && pixel.x<rect->x+rect->width && rect->y<=pixel.y && pixel.y<rect->y+rect->height &&
                rect->x+rect->width<=kOutW && rect->y+rect->height<=kOutH,label.c_str());
        }
        // A JPEG of another size is still told apart.
        Check(px::LiveCompositeToJpeg(geometry,Side::First,50,10,kJpegH,kJpegW).kind==Kind::SizeDiffers,label.c_str());
    }
}

// The placements #0 and #4 (both counts 0, both 2): the way back from a position of the oriented frame is the formula of stage 1, bit for bit,
// for positions inside, between and outside the pixels of the frame; and a geometry written by hand with `turned` alone is two quarter turns
// on each side.
void StageOneJpegPixelTests(){
    const auto geometry=MakeGeometry(false);
    const double positions[][2]{{0,0},{0.4,0.6},{150.5,40},{639,399},{639.7,399.9},{-0.3,-2},{700,450},{320.25,200.75},{12.5,377.5},{1.5,2.5}};
    for(const int count:{0,2})for(const auto& p:positions){
        const render::Point position{p[0],p[1]};
        const auto got=px::live_composite_point_detail::JpegPixelOf(geometry,m2::QuarterTurns::Check(count),position,2,kJpegW,kJpegH);
        const auto want=live_turn_reference::JpegPixelOf(kViewW,kViewH,count==2,position,2,kJpegW,kJpegH);
        CHECK(got.x==want.x && got.y==want.y);
    }
    const auto half=m2::QuarterTurns::Check(2);
    CHECK(px::LiveCompositeTurnsInEffect(MakeGeometry(true))==(m2::SideTurns{half,half}));
    CHECK(px::LiveCompositeTurnsInEffect(MakeGeometry(false))==m2::SideTurns{});
    auto by_counts=MakeGeometry(false);by_counts.turns=m2::SideTurns{half,half};
    const auto by_hand=MakeGeometry(true);
    for(const auto side:{px::LiveCompositeSide::First,px::LiveCompositeSide::Second})
        for(std::uint32_t x=0;x<kOutW;x+=13)for(std::uint32_t y=0;y<kOutH;y+=7){
            const auto a=px::LiveCompositeToJpeg(by_hand,side,x,y,kJpegW,kJpegH),b=px::LiveCompositeToJpeg(by_counts,side,x,y,kJpegW,kJpegH);
            CHECK(a.kind==b.kind && a.x==b.x && a.y==b.y && a.column==b.column);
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
    OverlapRangeTests();
    OverlapMovesWithTheTablesTests();
    OverlapSharedAndRefusedTests();
    QuarterTurnClickTests();
    StageOneJpegPixelTests();
    std::cout<<"live composite point: "<<checks<<" checks, "<<failures<<" failures\n";
    return failures==0?0:1;
}
