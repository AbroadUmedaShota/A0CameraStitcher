#pragma once
// One point of the picture of C, and back (#442). Pure geometry: it reads the coordinate tables of the plan that a picture was drawn with
// (FixedPreviewPlan::mapped, the tables that RenderFixedPreview reads) and nothing else. It holds no window, no lock, no clock, no log and no
// value of S, and it names nothing of how a position is acted on.
//
// Forward: a pixel (x, y) of the picture of C -> the pixel of the full JPEG of one of the two sources that shows it.
//   1. the table of that source gives a position in the oriented, reduced frame (the table's own value, bit for bit what C is drawn from);
//   2. the position must be finite and lie inside the reduced frame of that side as it was turned (TurnedSize of the stored size with the
//      side's quarter turns), as the renderer reads it. This is decided on the real value, before any whole number is made of it;
//   3. back to the stored order with the side's quarter turns: UnturnPoint(position, view_width, view_height, k) (k=2 is
//      (view_width - 1 - u, view_height - 1 - v), the 180 degrees of before, bit for bit);
//   4. times the divisor of the reduction (LiveReducedDivisor), rounded, kept inside the JPEG.
// The JPEG and view_width x view_height are in the stored order of the camera's pixels, whatever the side's count.
// A pixel that the source does not show: the nearest column on the same row, towards the seam, where it does show (the table's value of
// such a pixel is never used). A row without one gives nothing.
//
// Back: a rectangle of the JPEG -> the rectangle of the picture of C that holds it. Each corner and the middle go to the output pixel
// whose table value is nearest (a coarse grid, then the neighbours of the best one at full resolution); the rectangle is their bounding
// box, cut to the picture. A middle that finds no pixel gives nothing.
//
// Overlap (#454): the columns of the picture that both sources show, row by row (LiveCompositeOverlapOf). It is the same search that the
// renderer makes for the run of each row (MappedFixedSeamBand on the plan's coordinate tables), run once on blank frames of the plan's size, so
// it measures nothing of its own and reads no live pixel.
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/experimental/seam_blend.hpp"
#include "a0/m2/render.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// The longest side of a reduced live frame. The same bound as the plan of C accepts (kFixedPreviewMaximumDimension; the assertion is in
// live_composite_frame.hpp, which reduces the frames).
inline constexpr unsigned kLiveFrameReducedDimension=640;

// The step of the reduction of a live frame of width x height: every divisor-th pixel in each direction, so that the longer side is at most
// kLiveFrameReducedDimension. ReduceLiveFrame takes it from here, and so does the way back from the reduced frame to the JPEG.
[[nodiscard]] inline unsigned LiveReducedDivisor(unsigned width,unsigned height){
    return std::max(1u,(std::max(width,height)+kLiveFrameReducedDimension-1)/kLiveFrameReducedDimension);
}

// What the picture of C was drawn with, as far as the way back needs it. `tables` is the plan's pair of coordinate tables (A's first, the
// one drawn at the left); `view_*` the size of the reduced frames that the tables point into, in their stored order; `seam_column` the column
// of the seam in the picture. `turns` are the quarter turns of the two sides that the frames were turned by; `turned` is the older form of
// it (both sides by 180 degrees), kept for a geometry that is written by hand: the counts in effect are `turns` when either is not zero,
// otherwise two quarter turns on each side when `turned` is set (LiveCompositeTurnsInEffect).
struct LiveCompositeGeometry {
    std::uint32_t output_width{},output_height{};
    unsigned view_width{},view_height{};
    std::uint32_t seam_column{};
    bool turned{};
    std::shared_ptr<const a0::m2::experimental::MappedFixedSeamInput> tables;
    // The placement of the two cameras that the picture was drawn with: the first source is the camera at the left of it, the second the one at
    // the right. A camera's alias is AliasAt(placement, side), the one place that says which camera a side is.
    a0::m2::experimental::RigPlacement placement{};
    a0::m2::experimental::SideTurns turns{};
};

// The quarter turns by side that a geometry's tables point into (see LiveCompositeGeometry).
[[nodiscard]] inline a0::m2::experimental::SideTurns LiveCompositeTurnsInEffect(const LiveCompositeGeometry& geometry){
    if(geometry.turns!=a0::m2::experimental::SideTurns{} || !geometry.turned)return geometry.turns;
    const auto half=a0::m2::experimental::QuarterTurns::Check(2);
    return a0::m2::experimental::SideTurns{half,half};
}

// The geometry of a plan that a picture was drawn with. Nothing for a plan that draws no picture, that has no tables, or that is not a
// registered one (only the registered plan says how the frames were turned), and nothing when the counts of `placement` are not the
// ones that the plan's tables were made with (a click is then refused, as for a picture that is not the one shown).
[[nodiscard]] inline std::optional<LiveCompositeGeometry> LiveCompositeGeometryOf(const FixedPreviewPlan& plan,
    const a0::m2::experimental::RigPlacement& placement={}){
    if(plan.skip || !plan.mapped || !plan.live || !plan.output_width || !plan.output_height || !plan.view_width || !plan.view_height)
        return std::nullopt;
    if(plan.mapped->width!=plan.output_width || plan.mapped->height!=plan.output_height)return std::nullopt;
    if(a0::m2::experimental::SideTurnsOf(placement)!=plan.live->turns)return std::nullopt;
    LiveCompositeGeometry geometry;
    geometry.output_width=plan.output_width;geometry.output_height=plan.output_height;
    geometry.view_width=plan.view_width;geometry.view_height=plan.view_height;
    geometry.seam_column=plan.view.seam_column;
    geometry.turned=plan.live->turned;
    geometry.tables=plan.mapped;
    geometry.placement=placement;
    geometry.turns=plan.live->turns;
    return geometry;
}

// Which of the two sources: the one drawn at the left or the one at the right.
enum class LiveCompositeSide { First, Second };

// The alias of the camera whose source is `side` of the picture that `geometry` describes.
[[nodiscard]] inline std::string_view LiveCompositeAliasAt(const LiveCompositeGeometry& geometry,LiveCompositeSide side){
    return a0::m2::experimental::AliasAt(geometry.placement,side==LiveCompositeSide::First?a0::m2::experimental::RigSide::left:
        a0::m2::experimental::RigSide::right);
}

enum class LiveCompositePointKind {
    Shown,          // the source shows this very pixel
    Edge,           // it does not; the pixel is on the same row, the nearest one towards the seam that it shows
    NotShown,       // it shows no pixel of this row between here and the seam
    SizeDiffers,    // the JPEG is not of the size that the picture was drawn from
    OutsidePicture  // the pixel is not in the picture (or there are no tables)
};
struct LiveCompositeJpegPoint {
    LiveCompositePointKind kind{LiveCompositePointKind::OutsidePicture};
    std::uint32_t x{},y{};        // the pixel of the JPEG (Shown and Edge only)
    std::uint32_t column{};       // the column of the picture that the pixel was taken from (Shown and Edge only)
};

namespace live_composite_point_detail {

// The quarter turns of `side` of the picture.
[[nodiscard]] inline a0::m2::experimental::QuarterTurns SideTurnsAt(const LiveCompositeGeometry& geometry,LiveCompositeSide side){
    const auto turns=LiveCompositeTurnsInEffect(geometry);
    return side==LiveCompositeSide::First?turns.left:turns.right;
}

// The position in the oriented, reduced frame that the table of `side` gives for the pixel (x, y), when it gives one that the renderer
// can read: finite, and inside the reduced frame of that side as it was turned. The inside test is the renderer's (x < width, y < height
// of TurnedSize(view_width, view_height, k), on the real value).
[[nodiscard]] inline std::optional<a0::m2::render::Point> TablePosition(const LiveCompositeGeometry& geometry,LiveCompositeSide side,
    std::uint32_t x,std::uint32_t y){
    if(!geometry.tables || x>=geometry.output_width || y>=geometry.output_height)return std::nullopt;
    const auto& table=side==LiveCompositeSide::First?geometry.tables->camera_a:geometry.tables->camera_b;
    if(!table)return std::nullopt;
    a0::m2::render::Point position{};
    bool gives=false;
    try{gives=table({static_cast<double>(x),static_cast<double>(y)},position);}
    catch(...){return std::nullopt;}
    if(!gives || !std::isfinite(position.x) || !std::isfinite(position.y))return std::nullopt;
    const auto size=a0::m2::experimental::TurnedSize(geometry.view_width,geometry.view_height,SideTurnsAt(geometry,side));
    if(!(position.x>=0) || !(position.y>=0) || !(position.x<static_cast<double>(size.width)) ||
        !(position.y<static_cast<double>(size.height)))return std::nullopt;
    return position;
}

// The pixel of the JPEG of a position that lies inside the oriented reduced frame of a side turned by `turns`. The position goes back to the
// stored order (UnturnPoint); the reduced frame is the JPEG with every divisor-th pixel, so the stored-order position times the divisor is the
// JPEG position.
[[nodiscard]] inline LiveCompositeJpegPoint JpegPixelOf(const LiveCompositeGeometry& geometry,a0::m2::experimental::QuarterTurns turns,
    const a0::m2::render::Point& position,unsigned divisor,unsigned jpeg_width,unsigned jpeg_height){
    const auto stored=a0::m2::experimental::UnturnPoint(position,geometry.view_width,geometry.view_height,turns);
    double u=stored.x,v=stored.y;
    u=std::clamp(u,0.0,static_cast<double>(geometry.view_width)-1.0);
    v=std::clamp(v,0.0,static_cast<double>(geometry.view_height)-1.0);
    const auto pixel=[divisor](double value,unsigned size){
        const auto rounded=std::llround(value*static_cast<double>(divisor));
        return static_cast<std::uint32_t>(std::clamp<long long>(rounded,0,static_cast<long long>(size)-1));
    };
    LiveCompositeJpegPoint point;
    point.x=pixel(u,jpeg_width);
    point.y=pixel(v,jpeg_height);
    return point;
}

} // namespace live_composite_point_detail

// The pixel of the JPEG (jpeg_width x jpeg_height) of `side` for the pixel (x, y) of the picture. See the top of the file. The JPEG must be
// the size that the picture was drawn from: the reduced frame of that size is the one the tables point into.
[[nodiscard]] inline LiveCompositeJpegPoint LiveCompositeToJpeg(const LiveCompositeGeometry& geometry,LiveCompositeSide side,
    std::uint32_t x,std::uint32_t y,unsigned jpeg_width,unsigned jpeg_height){
    using namespace live_composite_point_detail;
    LiveCompositeJpegPoint none;
    if(!geometry.tables || x>=geometry.output_width || y>=geometry.output_height)return none;
    none.kind=LiveCompositePointKind::SizeDiffers;
    if(jpeg_width<1 || jpeg_height<1 || !geometry.view_width || !geometry.view_height)return none;
    const unsigned divisor=LiveReducedDivisor(jpeg_width,jpeg_height);
    if(jpeg_width/divisor!=geometry.view_width || jpeg_height/divisor!=geometry.view_height)return none;
    const auto turns=SideTurnsAt(geometry,side);
    if(const auto position=TablePosition(geometry,side,x,y)){
        auto point=JpegPixelOf(geometry,turns,*position,divisor,jpeg_width,jpeg_height);
        point.kind=LiveCompositePointKind::Shown;
        point.column=x;
        return point;
    }
    // Not shown here: the same row, one column at a time towards the seam, to the nearest column that the source shows.
    none.kind=LiveCompositePointKind::NotShown;
    if(geometry.seam_column>=geometry.output_width || x==geometry.seam_column)return none;
    const long long step=x<geometry.seam_column?1:-1;
    for(long long column=static_cast<long long>(x)+step;column>=0 && column<static_cast<long long>(geometry.output_width);column+=step){
        if(const auto position=TablePosition(geometry,side,static_cast<std::uint32_t>(column),y)){
            auto point=JpegPixelOf(geometry,turns,*position,divisor,jpeg_width,jpeg_height);
            point.kind=LiveCompositePointKind::Edge;
            point.column=static_cast<std::uint32_t>(column);
            return point;
        }
        if(column==static_cast<long long>(geometry.seam_column))break;
    }
    return none;
}

// A rectangle of the picture: left, top, width and height in pixels of the picture.
struct LiveCompositeRect {
    std::uint32_t x{},y{},width{},height{};
};

// How far, in pixels of the reduced frame, the nearest output pixel may lie from a position for it to count as the place of that position
// (never less than the spacing of the table around that pixel, see NearestOutputPixel).
inline constexpr double kLiveCompositeBackTolerance=2.0;

namespace live_composite_point_detail {

// The output pixel whose table value is nearest to `target` (oriented, reduced position), within kLiveCompositeBackTolerance. A coarse grid
// of at most about 64 x 64 samples finds the neighbourhood, and every pixel within one coarse step of the best sample is then looked at.
[[nodiscard]] inline std::optional<std::pair<std::uint32_t,std::uint32_t>> NearestOutputPixel(const LiveCompositeGeometry& geometry,
    LiveCompositeSide side,const a0::m2::render::Point& target){
    if(!geometry.tables || !geometry.output_width || !geometry.output_height)return std::nullopt;
    const std::uint32_t width=geometry.output_width,height=geometry.output_height;
    const std::uint32_t step=std::max<std::uint32_t>(1,(std::max(width,height)+63)/64);
    double best=std::numeric_limits<double>::infinity();
    std::uint32_t best_x=0,best_y=0;
    bool found=false;
    const auto consider=[&](std::uint32_t x,std::uint32_t y){
        const auto position=TablePosition(geometry,side,x,y);
        if(!position)return;
        const double dx=position->x-target.x,dy=position->y-target.y;
        const double distance=dx*dx+dy*dy;
        if(distance<best){best=distance;best_x=x;best_y=y;found=true;}
    };
    for(std::uint32_t y=0;;y+=step){
        const std::uint32_t row=std::min(y,height-1);
        for(std::uint32_t x=0;;x+=step){
            consider(std::min(x,width-1),row);
            if(x>=width-1)break;
        }
        if(y>=height-1)break;
    }
    if(!found)return std::nullopt;
    const std::uint32_t first_x=best_x>step?best_x-step:0,last_x=std::min<std::uint32_t>(width-1,best_x+step);
    const std::uint32_t first_y=best_y>step?best_y-step:0,last_y=std::min<std::uint32_t>(height-1,best_y+step);
    for(std::uint32_t y=first_y;y<=last_y;++y)for(std::uint32_t x=first_x;x<=last_x;++x)consider(x,y);
    // The tolerance is at least the spacing of the table around the best pixel: where the picture of C is drawn smaller than the reduced
    // frame, two neighbouring output pixels lie several pixels apart there, and a position between them is still a position that the source
    // shows. The spacing is the largest distance from the best pixel to a neighbour that shows (horizontal or vertical, at full resolution).
    double spacing=0.0;
    if(const auto here=TablePosition(geometry,side,best_x,best_y)){
        const std::uint32_t neighbours[4][2]{{best_x+1,best_y},{best_x,best_y+1},{best_x-1,best_y},{best_x,best_y-1}};
        for(const auto& neighbour:neighbours){
            if(neighbour[0]>=width || neighbour[1]>=height)continue;
            if(const auto other=TablePosition(geometry,side,neighbour[0],neighbour[1]))
                spacing=std::max(spacing,std::hypot(other->x-here->x,other->y-here->y));
        }
    }
    const double tolerance=std::max(kLiveCompositeBackTolerance,spacing);
    if(!(best<=tolerance*tolerance))return std::nullopt;
    return std::make_pair(best_x,best_y);
}

} // namespace live_composite_point_detail

// The rectangle of the picture that holds the rectangle (left, top, width, height) of the JPEG (jpeg_width x jpeg_height) of `side`: the
// bounding box of the four corners and the middle, cut to the picture. Nothing when the middle of the rectangle has no pixel in the picture,
// when the rectangle is not inside the JPEG or the JPEG is not the size that the picture was drawn from.
[[nodiscard]] inline std::optional<LiveCompositeRect> LiveCompositeRectOfJpegRect(const LiveCompositeGeometry& geometry,LiveCompositeSide side,
    std::uint32_t left,std::uint32_t top,std::uint32_t width,std::uint32_t height,unsigned jpeg_width,unsigned jpeg_height){
    using namespace live_composite_point_detail;
    if(!geometry.tables || width<1 || height<1 || jpeg_width<1 || jpeg_height<1 || !geometry.view_width || !geometry.view_height)return std::nullopt;
    if(left>=jpeg_width || top>=jpeg_height || width>jpeg_width-left || height>jpeg_height-top)return std::nullopt;
    const unsigned divisor=LiveReducedDivisor(jpeg_width,jpeg_height);
    if(jpeg_width/divisor!=geometry.view_width || jpeg_height/divisor!=geometry.view_height)return std::nullopt;
    // A position of the JPEG (stored order) to the oriented frame of the side: the reduction, then the side's quarter turns.
    const auto turns=SideTurnsAt(geometry,side);
    const auto oriented=[&](double jx,double jy){
        const a0::m2::render::Point stored{jx/static_cast<double>(divisor),jy/static_cast<double>(divisor)};
        return a0::m2::experimental::TurnPoint(stored,geometry.view_width,geometry.view_height,turns);
    };
    const double right=static_cast<double>(left)+width-1,bottom=static_cast<double>(top)+height-1;
    const auto middle=NearestOutputPixel(geometry,side,oriented((static_cast<double>(left)+right)/2.0,(static_cast<double>(top)+bottom)/2.0));
    if(!middle)return std::nullopt;
    std::uint32_t low_x=middle->first,high_x=middle->first,low_y=middle->second,high_y=middle->second;
    const double corners[4][2]{{static_cast<double>(left),static_cast<double>(top)},{right,static_cast<double>(top)},
        {static_cast<double>(left),bottom},{right,bottom}};
    for(const auto& corner:corners){
        if(const auto pixel=NearestOutputPixel(geometry,side,oriented(corner[0],corner[1]))){
            low_x=std::min(low_x,pixel->first);high_x=std::max(high_x,pixel->first);
            low_y=std::min(low_y,pixel->second);high_y=std::max(high_y,pixel->second);
        }
    }
    high_x=std::min(high_x,geometry.output_width-1);high_y=std::min(high_y,geometry.output_height-1);
    return LiveCompositeRect{low_x,low_y,high_x-low_x+1,high_y-low_y+1};
}

// The overlap of the two sources of a picture of C: one entry for each row of the picture from the top, [first, end) being the columns that both
// sources show on that row.
using LiveCompositeOverlapRows=std::vector<a0::m2::experimental::MappedOverlapRow>;

// The rows that the plan's picture has, from MappedFixedSeamBand on the plan's coordinate tables and blank frames of the size that the tables
// point into (the reduced frame: the search reads only the sizes of the frames). Never throws. Nothing (null) for a plan that draws no picture
// or has no tables, when the search fails, and when any row does not keep 0 <= first <= seam column < end <= width, so a caller never gets a
// row that a seam cannot sit in. The plan is read, never changed; the result is immutable and may be shared between pictures that were drawn
// with the same plan.
[[nodiscard]] inline std::shared_ptr<const LiveCompositeOverlapRows> LiveCompositeOverlapOf(const FixedPreviewPlan& plan){
    if(plan.skip || !plan.mapped || !plan.output_width || !plan.output_height || !plan.view_width || !plan.view_height)return nullptr;
    if(plan.mapped->width!=plan.output_width || plan.mapped->height!=plan.output_height)return nullptr;
    const std::uint32_t seam=plan.view.seam_column;
    if(seam>=plan.output_width)return nullptr;
    try{
        // One blank frame per side, of that side's turned size (the plan's counts; a v1 plan has none).
        const auto blank_of=[&](a0::m2::experimental::QuarterTurns turns){
            const auto size=a0::m2::experimental::TurnedSize(plan.view_width,plan.view_height,turns);
            a0::m2::render::BgrImage blank{size.width,size.height,{}};
            blank.bgr.assign(static_cast<std::size_t>(size.width)*size.height*3,0);
            return blank;
        };
        const auto blank_a=blank_of(plan.turns.left),blank_b=blank_of(plan.turns.right);
        auto rows=a0::m2::experimental::MappedFixedSeamBand(blank_a,blank_b,*plan.mapped);
        if(rows.size()!=plan.output_height)return nullptr;
        for(const auto& row:rows)
            if(row.first>seam || row.end<=seam || row.end>plan.output_width)return nullptr;
        return std::make_shared<const LiveCompositeOverlapRows>(std::move(rows));
    }catch(...){
        return nullptr;
    }
}

} // namespace a0::phase0::experimental
