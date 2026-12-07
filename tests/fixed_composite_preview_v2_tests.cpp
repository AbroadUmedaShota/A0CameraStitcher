// Live C drawn with the lens-aware fixed composite condition v2 (#405 W5): the
// output-to-live-view mapping (lens, S, mount orientation), the coordinate table,
// the grid and seam of C against the full-size mapping, the choice between the
// uncalibrated C, the v1 C, the v2 C and no C, and the standing texts. The v1 C is
// pinned by SHA-256 so that this change leaves its output as it was.
// Camera and display free; files only in a temporary folder.
// Argument 1 is the shared rig profile v2 fixture folder. Argument 2 "--measure"
// prints the time of one frame (for the person who decides about the table).
#include "a0/m2/experimental/fixed_composite_creation.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "a0/phase0/experimental/fixed_composite_tool_v2.hpp"
#include "synthetic_live_view_maps.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;
using namespace a0::m2::experimental;
namespace render=a0::m2::render;
namespace fs=std::filesystem;
using namespace std::chrono_literals;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)
template<class Call> bool Throws(Call call){
    try{call();}catch(const std::invalid_argument&){return true;}catch(const std::runtime_error&){return true;}
    return false;
}
#define REJECT(expr) Check(Throws([&]{(void)(expr);}),"rejects: " #expr)
bool Near(double a,double b,double tolerance){return std::abs(a-b)<=tolerance;}

const auto kNow=std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2026}/11/4}+12h};
const FixedCompositeSha256 kHash=[](const std::vector<unsigned char>& bytes){return FixedCompositeBytesSha256(bytes);};
std::string HashOfImage(const render::BgrImage& image){
    std::vector<unsigned char> bytes(image.bgr.begin(),image.bgr.end());
    return FixedCompositeBytesSha256(bytes);
}

// A hash that differs says what it was, so that a pin can be read off the failure.
void CheckHash(const render::BgrImage& image,const char* expected,const char* what){
    const auto actual=HashOfImage(image);
    Check(actual==expected,what);
    if(actual!=expected)std::cerr<<"  "<<what<<": actual "<<actual<<'\n';
}
// The columns between which two pictures of one size differ: the first and the last column with a differing byte.
struct ChangedColumns {bool any{};unsigned first{},last{};};
ChangedColumns ChangedBetween(const render::BgrImage& p,const render::BgrImage& q){
    ChangedColumns c;
    if(p.width!=q.width || p.height!=q.height)return c;
    for(unsigned y=0;y<p.height;++y)for(unsigned x=0;x<p.width;++x)
        for(unsigned k=0;k<3;++k)
            if(p.bgr[(static_cast<size_t>(y)*p.width+x)*3+k]!=q.bgr[(static_cast<size_t>(y)*q.width+x)*3+k]){
                if(!c.any){c.any=true;c.first=c.last=x;}else{c.first=std::min(c.first,x);c.last=std::max(c.last,x);}
            }
    return c;
}
bool SameFeatherSettings(const SeamFeather& p,const SeamFeather& q){
    return p.half_window_pixels==q.half_window_pixels && p.median_rows==q.median_rows && p.fade_pixels==q.fade_pixels && p.sigma_rows==q.sigma_rows && p.limit==q.limit;
}

std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void WriteAll(const fs::path& path,const std::string& text){std::ofstream out(path,std::ios::binary|std::ios::trunc);out<<text;}
fs::path TempParent(){
#ifdef _MSC_VER
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_TEST_TMPDIR")==0 && value!=nullptr){
        const std::string text(value);std::free(value);
        if(!text.empty())return fs::path(text);
    }
#endif
    return fs::temp_directory_path();
}
std::string ReplaceAll(std::string text,const std::string& from,const std::string& to){
    for(size_t at=0;(at=text.find(from,at))!=std::string::npos;at+=to.size())text.replace(at,from.size(),to);
    return text;
}

// ---- v1 pin ----
FixedCompositeCondition MakeV1Condition(int tx,int ty,unsigned w,unsigned h){
    FixedCompositeCondition c;
    c.created_utc="2026-11-04T12:00:00Z";
    c.source.review_report_sha256=std::string(64,'a');c.source.pair_id="pair-1";
    c.source.method=FixedCompositeMethod::manual_still_pixels;
    c.orientation=MountOrientation::normal;
    c.source_width=w;c.source_height=h;
    c.mapping.translation_x=tx;c.mapping.translation_y=ty;c.mapping.rotation_degrees=0;c.mapping.scale=1;
    const auto p=SimilarityReviewGeometry(tx,ty,0,1,w,h);
    c.mapping.crop=p.crop;
    const auto plan=render::PlanPairCanvas(w,h,w,h,p);
    c.output_width=plan.output_width;c.output_height=plan.output_height;
    c.scale_auto_correction_max_percent=1;
    c.seam={ProvisionalSeamColumn(p,w,h),FixedSeamOrigin::band_center_provisional};
    ValidateFixedCompositeCondition(c);
    return c;
}
// Integer-only frames so that the pinned bytes do not depend on a library function.
render::BgrImage Textured(unsigned w,unsigned h,unsigned seed){
    render::BgrImage image{w,h,std::vector<std::uint8_t>(static_cast<size_t>(w)*h*3)};
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const unsigned base=60+(x*3+y*2+seed*17)%90;
        const bool bar=(x/9+y/13+seed)%5==0;
        for(unsigned c=0;c<3;++c)image.bgr[(static_cast<size_t>(y)*w+x)*3+c]=static_cast<std::uint8_t>(std::min(255u,base+(bar?70u:0u)+c*5));
    }
    return image;
}

// ---- fixtures ----
std::string draft,lens;
fs::path root;

constexpr const char* kPolicy="{\"schema\":\"a0.wpd-merge-policy.v1\",\"rotationAutoCorrectionMaxDegrees\":2,\"scaleAutoCorrectionMaxPercent\":1}";
constexpr const char* kRotated="{\"schema\":\"a0.wpd-mount-orientation.v1\",\"mountOrientation\":\"rotated-180\"}";
// 80 mm x 40 mm of the sheet, 800 x 400 pixels at 254 DPI. The fixture cameras overlap from 561 mm to 600 mm
// along the sheet X (a lens moves both edges by a little).
constexpr std::array<long long,4> kRegion{540000,100000,620000,140000};
constexpr double kRegionLeftMm=540,kJpegPitchMm=0.1;

struct Made {fs::path folder;bool made{};std::string message;};
Made MakeFolder(const std::string& name,const std::string& profile,const char* mount_file){
    Made m;m.folder=root/name;fs::create_directories(m.folder);
    WriteAll(m.folder/kMergePolicySettingsName,kPolicy);
    if(mount_file)WriteAll(m.folder/kMountOrientationSettingsName,mount_file);
    const auto source=root/(name+"-profile-source.json");WriteAll(source,profile);
    FixedConditionV2Request r;r.profile=source;r.settings_folder=m.folder;r.region_um=kRegion;r.dpi=254;
    const auto result=MakeFixedCompositeConditionV2File(r,kHash,kNow);
    m.made=result.made;m.message=result.message;
    return m;
}
fs::path ConditionOf(const fs::path& folder){return folder/kFixedCompositeConditionName;}
FixedPreviewSource Load(const fs::path& folder){return LoadFixedPreviewSource(ConditionOf(folder),kHash);}
fs::path CopyOf(const fs::path& folder,const std::string& name){
    const auto copy=root/name;fs::remove_all(copy);fs::copy(folder,copy,fs::copy_options::recursive);return copy;
}

// ---- a scene on the sheet, seen by both the full-size capture and the live view ----
// Bars of a distinct level at known sheet X, painted through the cameras of the profile: a document
// sample is projected to its raw pixel and that pixel (scaled to the live view where needed) is set.
// The paper is not darker than 0.4 of the bars (kPaperSelectionDesign.luminance_fraction): a page whose
// bars are 2.5 times brighter than its paper, in a band where they cover a tenth of the cells, is not a page.
constexpr std::uint8_t kBase=140,kBarLevel=250;
constexpr unsigned kThreshold=175;
struct Bar {double x0,x1;};
constexpr Bar kBarA{548,553};            // camera A only
constexpr std::array<Bar,2> kBarsB{Bar{587,592},Bar{608,616}}; // inside the overlap, right of the seam; beyond camera A
render::BgrImage Flat(unsigned w,unsigned h,std::uint8_t v){return render::BgrImage{w,h,std::vector<std::uint8_t>(static_cast<size_t>(w)*h*3,v)};}
void PaintBar(render::BgrImage& image,const render::CameraProjection& camera,double su,double sv,const Bar& bar,double step){
    for(double x=bar.x0;x<=bar.x1;x+=step)for(double y=96;y<=144;y+=step){
        render::Point raw{};
        if(!render::TryProjectDocument(camera,{x,y},raw))continue;
        const double u=std::floor(raw.x*su+.5),v=std::floor(raw.y*sv+.5);
        if(u<0 || v<0 || u>=image.width || v>=image.height)continue;
        std::fill_n(image.bgr.begin()+static_cast<std::ptrdiff_t>((static_cast<size_t>(v)*image.width+static_cast<size_t>(u))*3),3,kBarLevel);
    }
}
struct Captures {render::BgrImage a,b;};
Captures FullSize(const render::DocumentRenderParameters& p){
    Captures c{Flat(7360,4912,kBase),Flat(7360,4912,kBase)};
    PaintBar(c.a,p.camera_a,1,1,kBarA,0.025);
    for(const auto& bar:kBarsB)PaintBar(c.b,p.camera_b,1,1,bar,0.025);
    return c;
}
// The live view of the same scene under S: stored order, then turned like the preview turns it.
Captures LiveView(const render::DocumentRenderParameters& p,unsigned w,unsigned h,MountOrientation orientation){
    const double sx=w/7360.0,sy=h/4912.0;
    Captures c{Flat(w,h,kBase),Flat(w,h,kBase)};
    PaintBar(c.a,p.camera_a,sx,sy,kBarA,0.05);
    for(const auto& bar:kBarsB)PaintBar(c.b,p.camera_b,sx,sy,bar,0.05);
    OrientRenderInput(c.a,orientation);OrientRenderInput(c.b,orientation);
    return c;
}
double CentroidMm(const render::BgrImage& image,double left_mm,double pitch_mm,double lo_mm,double hi_mm){
    double sum=0;std::uint64_t n=0;
    for(unsigned x=0;x<image.width;++x){
        const double mm=left_mm+(x+.5)*pitch_mm;
        if(mm<lo_mm || mm>hi_mm)continue;
        for(unsigned y=0;y<image.height;++y)if(image.bgr[(static_cast<size_t>(y)*image.width+x)*3]>kThreshold){sum+=mm;++n;}
    }
    return n?sum/double(n):std::numeric_limits<double>::quiet_NaN();
}
struct Where {double a{},b1{},b2{};};
Where Centroids(const render::BgrImage& image,double left_mm,double pitch_mm){
    return {CentroidMm(image,left_mm,pitch_mm,kBarA.x0-2.5,kBarA.x1+2.5),CentroidMm(image,left_mm,pitch_mm,kBarsB[0].x0-2.5,kBarsB[0].x1+2.5),
        CentroidMm(image,left_mm,pitch_mm,kBarsB[1].x0-2.5,kBarsB[1].x1+2.5)};
}

// ---- tests ----
void V1IsPinned(){
    const auto condition=MakeV1Condition(930,9,1840,1228);
    const auto plan=PlanFixedPreview(condition,MountOrientation::normal,320,214);
    CHECK(!plan.skip && !plan.lens_aware && !plan.mapped);
    const auto drawn=RenderFixedPreview(plan,Textured(320,214,1),Textured(320,214,2));
    CHECK(plan.output_width==481 && plan.output_height==212 && plan.view.seam_column==241);
    // The bytes of the v1 C before the lens-aware C was added (Debug and Release agree), which the luminance
    // ratio still draws. C now matches B to A per channel (#415): the same frames, a different picture.
    const auto before=RenderPairFixedSeam(Textured(320,214,1),Textured(320,214,2),plan.view.parameters,plan.view.seam_column,plan.settings,kColorMatchLuminanceRatio);
    CHECK(HashOfImage(before.image)=="fbe92c281b6686e4b5ba50e4dd6054d4c7096a96d16cb27674376abeb1441d47");
    const auto matched=RenderPairFixedSeam(Textured(320,214,1),Textured(320,214,2),plan.view.parameters,plan.view.seam_column,plan.settings);
    // C draws the colour match with the seam feather (#429), scaled to the view by the factors of the blend settings. The same call
    // with those values gives C's bytes; the match without the feather keeps the bytes C had before the feather was wired.
    const auto feather=ScaleSeamFeather(kSeamFeatherDesign,320.0/1840,214.0/1228);
    const auto feathered=RenderPairFixedSeam(Textured(320,214,1),Textured(320,214,2),plan.view.parameters,plan.view.seam_column,plan.settings,
        ColorMatch{ColorMatchMode::rgb_paper,std::nullopt,feather});
    CHECK(drawn.image.bgr==feathered.image.bgr && drawn.record.color.mode==ColorMatchMode::rgb_paper);
    CHECK(drawn.record.feather.requested && drawn.record.feather.applied && drawn.record.feather.covered_rows>0);
    CHECK(plan.color.mode==ColorMatchMode::rgb_paper && plan.color.feather && SameFeatherSettings(*plan.color.feather,feather));
    // The two frames are unrelated textures, not a page seen twice, so the gains are whatever the paper selection
    // makes of them (about 1.15 in each channel here); the pins below hold the colour match to those bytes.
    CHECK(drawn.record.color.global_measured && Near(drawn.record.color.global_gain[1],1.15,0.01));
    CheckHash(matched.image,"6ff236fa9b758e3a2443c8abaf0f72657b63e254b3158e09d2541b364a65151e","v1 colour match without the feather");
    CheckHash(drawn.image,"24322b1de57c5110e26022168936cf76401eeae4fb17f8b1990674f06ccc835c","v1 C with the feather");
    // What the feather changed: B only, from the A-only columns to the end of the fade.
    const auto changed=ChangedBetween(drawn.image,matched.image);
    CHECK(changed.any && changed.first+plan.settings.width_pixels>=plan.view.seam_column && changed.last<plan.view.seam_column+feather.fade_pixels);
}

// The live C of a lens-aware condition draws the colour match with the feather: its bytes are those of a direct call of the blend
// with the same settings, the feather scaled by the factors of the blend settings (the view's columns on both axes), and they
// differ from the match without it only between the A-only columns and the end of the fade.
void LiveFeather(const FixedPreviewSource& source){
    for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{320,214},{400,267}}){
        const auto choice=ChoosePreviewC(source,MountOrientation::normal,view.first,view.second);
        CHECK(choice.mode==PreviewCMode::fixed_composite && choice.plan.lens_aware && choice.plan.mapped);
        if(choice.mode!=PreviewCMode::fixed_composite || !choice.plan.mapped)continue;
        const auto& plan=choice.plan;
        const double s=view.first/7360.0;
        const auto feather=ScaleSeamFeather(kSeamFeatherDesign,s,s);
        const ColorMatch wanted{ColorMatchMode::rgb_paper,std::nullopt,feather};
        CHECK(plan.color.mode==ColorMatchMode::rgb_paper && !plan.color.gain_limit && plan.color.feather && SameFeatherSettings(*plan.color.feather,feather));
        const auto a=Textured(view.first,view.second,1),b=Textured(view.first,view.second,2);
        const auto drawn=RenderFixedPreview(plan,a,b);
        const auto direct=RenderMappedFixedSeam(a,b,*plan.mapped,plan.view.seam_column,plan.settings,wanted);
        const auto without=RenderMappedFixedSeam(a,b,*plan.mapped,plan.view.seam_column,plan.settings);
        CHECK(drawn.image.bgr==direct.image.bgr && drawn.row_feather==direct.row_feather && drawn.record.seam_x==direct.record.seam_x);
        CHECK(drawn.record.feather.requested && drawn.record.feather.applied && drawn.record.feather.covered_rows>0);
        CHECK(drawn.record.feather.covered_rows==direct.record.feather.covered_rows && drawn.record.feather.offset_minimum==direct.record.feather.offset_minimum &&
            drawn.record.feather.offset_maximum==direct.record.feather.offset_maximum);
        const auto changed=ChangedBetween(drawn.image,without.image);
        CHECK(changed.any && changed.first+plan.settings.width_pixels>=plan.view.seam_column && changed.last<plan.view.seam_column+feather.fade_pixels);
        // The record of the colour match is the one of the render without the feather (the feather is added after it).
        CHECK(drawn.record.color.global_gain==without.record.color.global_gain && drawn.record.color.paper_cells==without.record.color.paper_cells &&
            drawn.record.ratio_minimum==without.record.ratio_minimum && drawn.record.ratio_maximum==without.record.ratio_maximum);
    }
}

void Grid(){
    const render::OutputRaster raster{render::DocumentRegionUm{540000,100000,620000,140000},254,800,400};
    const double s=640.0/7360;
    const auto grid=MakeFixedPreviewGrid(raster,s);
    CHECK(Near(grid.pitch_mm,0.1/s,1e-12) && grid.left_mm==540 && grid.top_mm==100);
    CHECK(grid.width==69 && grid.height==34); // floor(800 s), floor(400 s)
    // Every sample centre lies inside the region.
    // (a whole cell of the pitch fits for every sample, and one more would not).
    CHECK(grid.left_mm+grid.width*grid.pitch_mm<=620 && grid.top_mm+grid.height*grid.pitch_mm<=140);
    CHECK(grid.left_mm+(grid.width+1)*grid.pitch_mm>620 && grid.top_mm+(grid.height+1)*grid.pitch_mm>140);
    // A region that is an exact multiple of the pitch keeps all of its samples.
    const render::OutputRaster exact{render::DocumentRegionUm{0,0,10000,5000},254,100,50};
    const auto whole=MakeFixedPreviewGrid(exact,0.5);
    CHECK(whole.width==50 && whole.height==25);
    REJECT(MakeFixedPreviewGrid(raster,0));
    REJECT(MakeFixedPreviewGrid(raster,-1));
    REJECT(MakeFixedPreviewGrid(raster,std::numeric_limits<double>::quiet_NaN()));
    REJECT(MakeFixedPreviewGrid(raster,std::numeric_limits<double>::infinity()));
    // A region smaller than one sample, and one that the declared pixel counts do not describe.
    REJECT(MakeFixedPreviewGrid(render::OutputRaster{render::DocumentRegionUm{540000,100000,541000,140000},254,10,400},s));
    REJECT(MakeFixedPreviewGrid(render::OutputRaster{render::DocumentRegionUm{540000,100000,620000,140000},254,799,400},s));
    // More samples than the table may hold, and a large region that still fits.
    REJECT(MakeFixedPreviewGrid(render::OutputRaster{render::DocumentRegionUm{0,0,3000000,3000000},254,30000,30000},s));
    CHECK(!Throws([&]{(void)MakeFixedPreviewGrid(render::OutputRaster{render::DocumentRegionUm{0,0,1000000,1000000},254,10000,10000},s);}));
}

void Mapping(const FixedPreviewSource& normal,const FixedPreviewSource& rotated){
    const auto& p=normal.loaded_v2->profile.parameters;
    for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{640,427},{400,267},{640,400}}){
        const auto n=ChoosePreviewC(normal,MountOrientation::normal,view.first,view.second);
        const auto t=ChoosePreviewC(rotated,MountOrientation::rotated_180,view.first,view.second);
        CHECK(n.mode==PreviewCMode::fixed_composite && t.mode==PreviewCMode::fixed_composite);
        if(n.mode!=PreviewCMode::fixed_composite || t.mode!=PreviewCMode::fixed_composite)continue;
        const double sx=view.first/7360.0,sy=view.second/4912.0;
        CHECK(n.plan.lens_aware && n.plan.mapped && n.plan.output_width==n.plan.grid.width && n.plan.output_height==n.plan.grid.height);
        CHECK(n.plan.output_width==t.plan.output_width && n.plan.output_height==t.plan.output_height);
        CHECK(Near(n.plan.scale_x,sx,1e-15) && Near(n.plan.scale_y,sy,1e-15));
        // The table holds what the direct mapping returns, bit for bit; the turned table is the flip of the plain one.
        // The tables of a build without values are the nominal S's.
        CHECK(n.plan.view_maps.source==LiveViewMapSource::nominal && t.plan.view_maps.source==LiveViewMapSource::nominal);
        const auto nominal=synthetic_live_view_maps::NominalD810Maps(view.first,view.second);
        const auto direct=LiveViewMappedInput(p,n.plan.grid,nominal,view.first,view.second,false);
        const auto direct_turned=LiveViewMappedInput(p,t.plan.grid,nominal,view.first,view.second,true);
        bool same=true,flipped=true,independent=true;
        for(std::uint32_t y=0;y<n.plan.output_height;++y)for(std::uint32_t x=0;x<n.plan.output_width;++x){
            const render::Point at{double(x),double(y)};
            render::Point da{},db{},ta{},tb{},na{},nb{},ra{},rb{};
            same=same && direct.camera_a(at,da) && direct.camera_b(at,db) && n.plan.mapped->camera_a(at,na) && n.plan.mapped->camera_b(at,nb);
            same=same && da.x==na.x && da.y==na.y && db.x==nb.x && db.y==nb.y;
            flipped=flipped && direct_turned.camera_a(at,ta) && direct_turned.camera_b(at,tb) && t.plan.mapped->camera_a(at,ra) && t.plan.mapped->camera_b(at,rb);
            flipped=flipped && ta.x==ra.x && ta.y==ra.y && tb.x==rb.x && tb.y==rb.y;
            flipped=flipped && ta.x==(view.first-1.0)-da.x && ta.y==(view.second-1.0)-da.y && tb.x==(view.first-1.0)-db.x && tb.y==(view.second-1.0)-db.y;
            // The formula of the design, written out again: document point, lens, S.
            render::Point raw{};
            const render::Point document{n.plan.grid.left_mm+(x+.5)*n.plan.grid.pitch_mm,n.plan.grid.top_mm+(y+.5)*n.plan.grid.pitch_mm};
            independent=independent && render::TryProjectDocument(p.camera_b,document,raw) && Near(db.x,raw.x*sx,1e-9) && Near(db.y,raw.y*sy,1e-9);
        }
        CHECK(same);CHECK(flipped);CHECK(independent);
        // Outside the grid there is no sample.
        render::Point none{};
        CHECK(!n.plan.mapped->camera_a({-1,0},none) && !n.plan.mapped->camera_a({double(n.plan.output_width),0},none) && !n.plan.mapped->camera_b({0,double(n.plan.output_height)},none));
    }
    // A mapping that cannot be represented stops the bake; one that is absent is kept as no sample.
    const auto grid=MakeFixedPreviewGrid(render::OutputRaster{render::DocumentRegionUm{540000,100000,620000,140000},254,800,400},0.087);
    const auto map_of=[](unsigned width,unsigned height,double scale_x,double scale_y,double offset_x,double offset_y){
        return StillToLiveMapping{{7360,4912},{width,height},scale_x,scale_y,offset_x,offset_y};
    };
    REJECT(LiveViewOutputToCamera(p.camera_a,grid,map_of(640,427,0,1,0,0),640,427,false));
    REJECT(LiveViewOutputToCamera(p.camera_a,grid,map_of(0,427,1,1,0,0),0,427,false));
    auto flat=p.camera_a;flat.document_to_image={0,0,0,0,0,0,0,0,0};
    REJECT(BakeOutputToCamera(LiveViewOutputToCamera(flat,grid,map_of(640,427,0.087,0.087,0,0),640,427,false),grid.width,grid.height));
    // An S that is not usable, or that is for another live size than the view, is refused and not corrected.
    CHECK(!Throws([&]{(void)LiveViewOutputToCamera(p.camera_a,grid,map_of(640,427,0.087,0.087,0.3,-0.2),640,427,false);}));
    REJECT(LiveViewOutputToCamera(p.camera_a,grid,map_of(640,427,-0.087,0.087,0,0),640,427,false));
    REJECT(LiveViewOutputToCamera(p.camera_a,grid,map_of(640,427,0.087,std::numeric_limits<double>::infinity(),0,0),640,427,false));
    REJECT(LiveViewOutputToCamera(p.camera_a,grid,map_of(640,427,0.087,0.087,std::nan(""),0),640,427,false));
    REJECT(LiveViewOutputToCamera(p.camera_a,grid,map_of(640,427,0.087,0.087,0,std::numeric_limits<double>::infinity()),640,427,false));
    REJECT(LiveViewOutputToCamera(p.camera_a,grid,map_of(640,427,0.087,0.087,0,0),400,267,false));
    REJECT(LiveViewOutputToCamera(p.camera_a,grid,StillToLiveMapping{{0,4912},{640,427},0.087,0.087,0,0},640,427,false));
    const auto none=BakeOutputToCamera([](render::Point,render::Point&){return false;},3,2);
    render::Point out{};
    CHECK(!TableOutputToCamera(none,3,2)({1,1},out));
    REJECT(BakeOutputToCamera([](render::Point,render::Point& r){r={std::nan(""),0};return true;},3,2));
    REJECT(BakeOutputToCamera(nullptr,3,2));
    REJECT(TableOutputToCamera(none,4,2));
}

bool SameP(const render::Point& a,const render::Point& b){return synthetic_live_view_maps::SameBits(a.x,b.x) && synthetic_live_view_maps::SameBits(a.y,b.y);}

// T5' (one source of S, per camera). With an S that differs between the cameras (synthetic, in every number), a plan's tables hold at every
// output pixel the document point put through the lens and then through LiveViewOfRaw with that camera's S, bit for bit, on both mounts;
// B's table is LiveViewOutputToCamera with S of B; the plan keeps the S it was made with. Controls: the same plan made with the nominal S
// differs from these tables, and A's table is not what B's S would give (the cameras are not mixed up).
void SPerCamera(const FixedPreviewSource& normal,const FixedPreviewSource& rotated){
    namespace sm=synthetic_live_view_maps;
    for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{640,427},{400,267}})for(const bool turned:{false,true}){
        const auto& source=turned?rotated:normal;
        const auto orientation=turned?MountOrientation::rotated_180:MountOrientation::normal;
        const auto& p=source.loaded_v2->profile.parameters;
        const auto maps=sm::SyntheticD810Maps(view.first,view.second);
        const auto plan=PlanFixedPreviewV2(*source.loaded_v2,orientation,view.first,view.second,&maps);
        const auto nominal_plan=PlanFixedPreviewV2(*source.loaded_v2,orientation,view.first,view.second);
        CHECK(!plan.skip && plan.lens_aware && plan.mapped && !nominal_plan.skip && nominal_plan.mapped);
        if(plan.skip || !plan.mapped || nominal_plan.skip || !nominal_plan.mapped)continue;
        CHECK(plan.view_maps.source==LiveViewMapSource::measured && sm::SameMap(plan.view_maps.camera_a,maps.camera_a) && sm::SameMap(plan.view_maps.camera_b,maps.camera_b));
        CHECK(nominal_plan.view_maps.source==LiveViewMapSource::nominal && plan.output_width==nominal_plan.output_width && plan.output_height==nominal_plan.output_height);
        const double right=view.first-1.0,bottom=view.second-1.0;
        const auto direct_b=LiveViewOutputToCamera(p.camera_b,plan.grid,maps.camera_b,view.first,view.second,turned);
        bool a_same=true,b_same=true,b_direct=true;
        std::uint64_t moved_from_nominal=0,a_with_b_s=0,b_with_a_s=0,samples=0;
        for(std::uint32_t y=0;y<plan.output_height;++y)for(std::uint32_t x=0;x<plan.output_width;++x){
            const render::Point at{double(x),double(y)};
            const render::Point document{plan.grid.left_mm+(x+.5)*plan.grid.pitch_mm,plan.grid.top_mm+(y+.5)*plan.grid.pitch_mm};
            render::Point raw_a{},raw_b{},got_a{},got_b{},got_direct{},nominal_a{};
            const bool placed=render::TryProjectDocument(p.camera_a,document,raw_a) && render::TryProjectDocument(p.camera_b,document,raw_b) &&
                plan.mapped->camera_a(at,got_a) && plan.mapped->camera_b(at,got_b) && direct_b(at,got_direct) && nominal_plan.mapped->camera_a(at,nominal_a);
            if(!placed){a_same=b_same=b_direct=false;continue;}
            ++samples;
            a_same=a_same && SameP(LiveViewOfRaw(maps.camera_a,raw_a,right,bottom,turned),got_a);
            b_same=b_same && SameP(LiveViewOfRaw(maps.camera_b,raw_b,right,bottom,turned),got_b);
            b_direct=b_direct && SameP(got_direct,got_b);
            if(std::hypot(got_a.x-nominal_a.x,got_a.y-nominal_a.y)>0.1)++moved_from_nominal;
            if(!SameP(LiveViewOfRaw(maps.camera_b,raw_a,right,bottom,turned),got_a))++a_with_b_s;
            if(!SameP(LiveViewOfRaw(maps.camera_a,raw_b,right,bottom,turned),got_b))++b_with_a_s;
        }
        CHECK(a_same);CHECK(b_same);CHECK(b_direct);
        CHECK(samples==static_cast<std::uint64_t>(plan.output_width)*plan.output_height && samples>100);
        CHECK(moved_from_nominal*2>samples && a_with_b_s*2>samples && b_with_a_s*2>samples);
    }
}

// T6 (where S comes from), a build without values: both cameras get the nominal S of the size of the view, whatever the size, the plan says
// so, and the log fields say nominal and carry nothing else. (A build with values is tests/live_view_frame_map_tests.cpp.)
void SourceOfS(){
    static_assert(!kLiveViewMapMeasuredBuild,"this binary is built without values");
    namespace sm=synthetic_live_view_maps;
    for(const auto& size:std::vector<std::pair<unsigned,unsigned>>{{640,424},{640,427},{400,267},{320,212},{1,1}}){
        const auto maps=LiveViewMapsFor(size.first,size.second);
        CHECK(maps.source==LiveViewMapSource::nominal);
        CHECK(sm::SameMap(maps.camera_a,sm::NominalD810Maps(size.first,size.second).camera_a) && sm::SameMap(maps.camera_b,maps.camera_a));
        CHECK(maps.camera_a.offset_x==0 && maps.camera_a.offset_y==0);
    }
    CHECK(LiveViewMapLogFields(LiveViewMapsFor(640,424))=="live_view_map=nominal");
    CHECK(std::string(kLiveViewMapProvenance)=="nominal" && std::string(kLiveViewMapBuildLabel)=="none");
    LiveViewMaps unset;
    CHECK(unset.source==LiveViewMapSource::nominal);
}

struct JpegSide {Where where;double seam_mm{};};
JpegSide FullSizeJpeg(const LoadedFixedCompositeConditionV2& loaded,const Captures& full){
    const auto jpeg=RenderDocumentFixedSeam(full.a,full.b,loaded.profile.parameters,loaded.condition.seam.column,kSeamBlendDesign);
    CHECK(jpeg.image.width==loaded.condition.raster.width_pixels && jpeg.image.height==loaded.condition.raster.height_pixels);
    return {Centroids(jpeg.image,kRegionLeftMm,kJpegPitchMm),kRegionLeftMm+(loaded.condition.seam.column+.5)*kJpegPitchMm};
}

// C against the full-size JPEG of the same condition, at scale 1 (nothing is corrected): the seam and the
// places of A and of B agree within one pixel of C. Compared in sheet millimetres, so the size of the view does not matter.
void Geometry(const char* label,const FixedPreviewSource& source,MountOrientation orientation,const JpegSide& jpeg,unsigned w,unsigned h,bool print){
    const auto choice=ChoosePreviewC(source,orientation,w,h);
    Check(choice.mode==PreviewCMode::fixed_composite,label);
    if(choice.mode!=PreviewCMode::fixed_composite){std::cerr<<"  "<<label<<" "<<w<<"x"<<h<<": "<<choice.plan.detail<<'\n';return;}
    const auto& plan=choice.plan;
    const auto live=LiveView(source.loaded_v2->profile.parameters,w,h,orientation);
    const auto drawn=RenderFixedPreview(plan,live.a,live.b);
    CHECK(drawn.image.width==plan.output_width && drawn.image.height==plan.output_height);
    CHECK(drawn.record.fixed_seam && drawn.record.seam_x.size()==plan.output_height);
    CHECK(std::all_of(drawn.record.seam_x.begin(),drawn.record.seam_x.end(),[&](std::uint32_t x){return x==plan.view.seam_column;}));
    const double pitch=plan.grid.pitch_mm;
    const double seam_mm=plan.grid.left_mm+(plan.view.seam_column+.5)*pitch;
    const auto where=Centroids(drawn.image,plan.grid.left_mm,pitch);
    if(print)std::cout<<label<<' '<<w<<'x'<<h<<": grid "<<plan.output_width<<'x'<<plan.output_height<<" pitch "<<pitch<<" mm, seam shift "<<plan.seam_shift
        <<", seam diff "<<seam_mm-jpeg.seam_mm<<" mm, bar diff A "<<where.a-jpeg.where.a<<" B1 "<<where.b1-jpeg.where.b1<<" B2 "<<where.b2-jpeg.where.b2<<" mm\n";
    // One pixel of C is the tolerance of everything below; the seam also carries the shift of the fit.
    CHECK(std::abs(plan.seam_shift)<=static_cast<int>(kFixedPreviewSeamFitPixels));
    CHECK(Near(seam_mm,jpeg.seam_mm,(std::abs(plan.seam_shift)+0.5)*pitch+1e-9));
    CHECK(!std::isnan(where.a) && !std::isnan(where.b1) && !std::isnan(where.b2));
    CHECK(Near(where.a,jpeg.where.a,pitch) && Near(where.b1,jpeg.where.b1,pitch) && Near(where.b2,jpeg.where.b2,pitch));
    // The bars are on the sides of the seam they were meant for.
    CHECK(jpeg.where.a<jpeg.seam_mm && jpeg.where.b1>jpeg.seam_mm+1 && jpeg.where.b2>jpeg.where.b1);
    const double s=w/7360.0;
    CHECK(plan.settings.width_pixels==ScaleSeamBlendSettings(kSeamBlendDesign,s,s).width_pixels);
    CHECK(plan.settings.brightness_half_width_pixels==ScaleSeamBlendSettings(kSeamBlendDesign,s,s).brightness_half_width_pixels);
    CHECK(plan.settings.brightness_smoothing_rows==ScaleSeamBlendSettings(kSeamBlendDesign,s,s).brightness_smoothing_rows);
}

std::uint64_t Differences(const render::BgrImage& a,const render::BgrImage& b,int tolerance,std::uint64_t& total){
    std::uint64_t n=0;total=a.bgr.size();
    for(size_t i=0;i<a.bgr.size();++i)if(std::abs(int(a.bgr[i])-int(b.bgr[i]))>tolerance)++n;
    return n;
}

void Turned(const FixedPreviewSource& normal,const FixedPreviewSource& rotated){
    // The same scene on a rig mounted turned: the stored live frames are turned in memory, the mapping
    // flips its coordinates, and C shows what it shows for the normal mounting (design 3.7).
    for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{640,427},{400,267}}){
        const auto n=ChoosePreviewC(normal,MountOrientation::normal,view.first,view.second);
        const auto t=ChoosePreviewC(rotated,MountOrientation::rotated_180,view.first,view.second);
        CHECK(n.mode==PreviewCMode::fixed_composite && t.mode==PreviewCMode::fixed_composite);
        if(n.mode!=PreviewCMode::fixed_composite || t.mode!=PreviewCMode::fixed_composite)continue;
        const auto stored=LiveView(normal.loaded_v2->profile.parameters,view.first,view.second,MountOrientation::normal);
        const auto turned=LiveView(rotated.loaded_v2->profile.parameters,view.first,view.second,MountOrientation::rotated_180);
        auto check=stored;Rotate180(check.a);Rotate180(check.b);
        CHECK(check.a.bgr==turned.a.bgr && check.b.bgr==turned.b.bgr);
        const auto from_stored=RenderFixedPreview(n.plan,stored.a,stored.b);
        const auto from_turned=RenderFixedPreview(t.plan,turned.a,turned.b);
        CHECK(from_stored.image.width==from_turned.image.width && from_stored.image.height==from_turned.image.height);
        std::uint64_t total=0;
        const auto differing=Differences(from_stored.image,from_turned.image,1,total);
        // Only the one-pixel rim that the turned frame covers differently may differ; none of the interior.
        CHECK(differing*200<=total);
        // The standing texts name the turn.
        CHECK(FixedPreviewTitle(MountOrientation::rotated_180,t.plan).find(L"180°回転")!=std::wstring::npos);
    }
}

void States(const fs::path& normal_folder,const fs::path& rotated_folder){
    // No condition: the uncalibrated C stays.
    {
        const auto empty=root/"empty-state";fs::create_directories(empty);
        const auto source=Load(empty);
        CHECK(!source.loaded && !source.loaded_v2 && !source.Present() && source.reason==FixedCompositeSkip::condition_absent);
        const auto choice=ChoosePreviewC(source,MountOrientation::normal,320,214);
        CHECK(choice.mode==PreviewCMode::uncalibrated && !choice.plan.skip && !choice.plan.lens_aware);
    }
    const auto source=Load(normal_folder);
    CHECK(source.loaded_v2 && !source.loaded && source.Present());
    if(!source.loaded_v2)return;
    CHECK(source.loaded_v2->condition.orientation==MountOrientation::normal && !source.loaded_v2->file_sha256.empty());
    const auto rotated=Load(rotated_folder);
    CHECK(rotated.loaded_v2 && rotated.loaded_v2->condition.orientation==MountOrientation::rotated_180);
    // A v2 condition is drawn with the lens-aware C.
    {
        const auto choice=ChoosePreviewC(source,MountOrientation::normal,320,214);
        CHECK(choice.mode==PreviewCMode::fixed_composite && !choice.plan.skip && choice.plan.lens_aware && choice.plan.view_width==320 && choice.plan.view_height==214);
        CHECK(choice.plan.capture_seam_column==source.loaded_v2->condition.seam.column && choice.plan.seam_origin==FixedSeamOrigin::band_center_provisional);
        CHECK(choice.plan.profile_id==source.loaded_v2->profile.profile_id && choice.plan.profile_id.has_value());
        // The plan is cheap to hold and to copy: the table is shared.
        const auto copy=choice.plan;
        CHECK(copy.mapped==choice.plan.mapped);
    }
    // The other mounting, and views that cannot be used.
    {
        const auto other=ChoosePreviewC(source,MountOrientation::rotated_180,320,214);
        CHECK(other.mode==PreviewCMode::unavailable && other.plan.skip && *other.plan.skip==FixedCompositeSkip::orientation_differs);
        const auto other_turned=ChoosePreviewC(rotated,MountOrientation::normal,320,214);
        CHECK(other_turned.mode==PreviewCMode::unavailable && other_turned.plan.skip && *other_turned.plan.skip==FixedCompositeSkip::orientation_differs);
        for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{0,214},{320,0},{641,214},{320,641}}){
            const auto choice=ChoosePreviewC(source,MountOrientation::normal,view.first,view.second);
            CHECK(choice.mode==PreviewCMode::unavailable && choice.plan.skip && *choice.plan.skip==FixedCompositeSkip::size_differs);
        }
        FixedPreviewPlan none;none.skip=FixedCompositeSkip::size_differs;none.lens_aware=true;
        const auto flat=Flat(320,214,128);
        REJECT(RenderFixedPreview(none,flat,flat));
        const auto plan=ChoosePreviewC(source,MountOrientation::normal,320,214).plan;
        REJECT(RenderFixedPreview(plan,Flat(321,214,128),flat));
        REJECT(RenderFixedPreview(plan,flat,Flat(320,213,128)));
        auto broken=flat;broken.bgr.pop_back();
        REJECT(RenderFixedPreview(plan,broken,flat));
        auto unmapped=plan;unmapped.mapped.reset();
        REJECT(RenderFixedPreview(unmapped,flat,flat));
    }
    // A seam that does not lie in the overlap of the shrunk grid, and regions that cannot be drawn.
    {
        auto moved=*source.loaded_v2;
        for(const std::uint32_t column:{std::uint32_t{0},std::uint32_t{10},moved.condition.raster.width_pixels-1}){
            moved.condition.seam={column,FixedSeamOrigin::operator_set};
            const auto plan=PlanFixedPreviewV2(moved,MountOrientation::normal,640,427);
            CHECK(plan.skip && *plan.skip==FixedCompositeSkip::seam_outside_overlap);
        }
        auto tiny=*source.loaded_v2;
        tiny.condition.raster=render::OutputRaster{render::DocumentRegionUm{540000,100000,541000,140000},254,10,400};
        const auto plan=PlanFixedPreviewV2(tiny,MountOrientation::normal,640,427);
        CHECK(plan.skip && *plan.skip==FixedCompositeSkip::size_differs);
        // A raster the pixel counts do not describe is refused too, and C is not drawn.
        auto torn=*source.loaded_v2;torn.condition.raster.width_pixels+=1;
        const auto torn_plan=PlanFixedPreviewV2(torn,MountOrientation::normal,640,427);
        CHECK(torn_plan.skip && *torn_plan.skip==FixedCompositeSkip::size_differs);
        // A region that neither camera covers, one where B alone covers the first column, and a gap between the cameras:
        // C is not drawn, whatever the reason code.
        auto away=*source.loaded_v2;
        away.condition.raster=render::OutputRaster{render::DocumentRegionUm{1180000,100000,1189000,140000},254,90,400};
        CHECK(PlanFixedPreviewV2(away,MountOrientation::normal,640,427).skip.has_value());
        auto beyond=*source.loaded_v2;
        beyond.condition.raster=render::OutputRaster{render::DocumentRegionUm{900000,100000,960000,140000},254,600,400};
        CHECK(PlanFixedPreviewV2(beyond,MountOrientation::normal,640,427).skip.has_value());
        // Camera B moved 100 mm to the right: a gap of 60 mm opens between the cameras.
        auto gap=*source.loaded_v2;
        gap.profile.parameters.camera_b.document_to_image[5]+=800;
        gap.condition.raster=render::OutputRaster{render::DocumentRegionUm{590000,100000,660000,140000},254,700,400};
        gap.condition.seam={50,FixedSeamOrigin::operator_set};
        const auto gap_plan=PlanFixedPreviewV2(gap,MountOrientation::normal,640,427);
        // Pixels in the gap are shown by neither camera: size-differs, the reason the JPEG path gives for the same condition.
        CHECK(gap_plan.skip && *gap_plan.skip==FixedCompositeSkip::size_differs);
        // The cameras overlap, but the region runs on past the end of B: samples covered by neither camera.
        auto past=*source.loaded_v2;
        past.condition.raster=render::OutputRaster{render::DocumentRegionUm{570000,100000,1189000,140000},254,6190,400};
        past.condition.seam={150,FixedSeamOrigin::operator_set};
        const auto past_plan=PlanFixedPreviewV2(past,MountOrientation::normal,640,427);
        CHECK(past_plan.skip && *past_plan.skip==FixedCompositeSkip::size_differs && !past_plan.detail.empty());
    }
    // A damaged condition is not an absent one, and C gives the reason the pair capture gives: the
    // preview reads the file with SelectFixedComposite, so the two are compared on the same folder.
    const auto damaged=[&](const char* what,const fs::path& folder,FixedCompositeSkip reason){
        const auto s=Load(folder);
        Check(!s.loaded && !s.loaded_v2 && s.Present() && s.reason==reason && !s.detail.empty(),what);
        const auto selection=SelectFixedComposite(ConditionOf(folder),kHash);
        Check(!selection.loaded && selection.reason==s.reason && selection.detail==s.detail,what);
        const auto choice=ChoosePreviewC(s,MountOrientation::normal,320,214);
        Check(choice.mode==PreviewCMode::unavailable && choice.plan.skip && *choice.plan.skip==reason,what);
        Check(!FixedPreviewUnavailableText(reason).empty() && FixedPreviewUnavailableText(reason).find(L"Cを描きません")!=std::wstring::npos,what);
    };
    {
        const auto folder=CopyOf(normal_folder,"damaged-profile");
        fs::path profile;
        for(const auto& e:fs::directory_iterator(folder))if(e.path().filename().string().starts_with("wpd-fixed-composite-profile-"))profile=e.path();
        CHECK(!profile.empty());
        const auto original=ReadAll(profile);
        WriteAll(profile,original+" ");                       // one byte more: the SHA-256 differs
        damaged("profile bytes changed",folder,FixedCompositeSkip::profile_differs);
        WriteAll(profile,ReplaceAll(original,"\"k1\": -0.05","\"k1\": 0.5")); // another calibration under the same name
        damaged("profile replaced by another calibration",folder,FixedCompositeSkip::profile_differs);
        WriteAll(profile,original);
        CHECK(Load(folder).loaded_v2.has_value());              // restored: usable again
        fs::remove(profile);
        damaged("profile missing",folder,FixedCompositeSkip::profile_absent);
        WriteAll(profile,"{");
        damaged("profile not a profile",folder,FixedCompositeSkip::profile_differs);
        fs::remove(profile);fs::create_directory(profile);
        damaged("profile is a folder",folder,FixedCompositeSkip::profile_differs);
        fs::remove_all(folder);
    }
    {
        const auto folder=CopyOf(normal_folder,"damaged-condition");
        const auto file=ConditionOf(folder);
        const auto original=ReadAll(file);
        WriteAll(file,ReplaceAll(original,"\"approval\":\"unapproved\"","\"approval\":\"approved\""));
        damaged("approval claimed",folder,FixedCompositeSkip::condition_invalid);
        WriteAll(file,original.substr(0,original.size()/2));
        damaged("condition cut short",folder,FixedCompositeSkip::condition_invalid);
        WriteAll(file,"");
        damaged("condition empty",folder,FixedCompositeSkip::condition_invalid);
        fs::remove(file);fs::create_directory(file);
        damaged("condition is a folder",folder,FixedCompositeSkip::condition_invalid);
        fs::remove_all(folder);
    }
    // A version 1 file is still read as version 1 and still drawn with the earlier C.
    {
        const auto folder=root/"v1-state";fs::create_directories(folder);
        WriteFixedCompositeCondition(ConditionOf(folder),MakeV1Condition(930,9,1840,1228));
        const auto v1=Load(folder);
        CHECK(v1.loaded && !v1.loaded_v2 && v1.Present());
        const auto choice=ChoosePreviewC(v1,MountOrientation::normal,320,214);
        CHECK(choice.mode==PreviewCMode::fixed_composite && !choice.plan.lens_aware && !choice.plan.mapped);
        CHECK(choice.plan.view.seam_column==241);
        CHECK(HashOfImage(RenderPairFixedSeam(Textured(320,214,1),Textured(320,214,2),choice.plan.view.parameters,choice.plan.view.seam_column,choice.plan.settings,kColorMatchLuminanceRatio).image)==
            "fbe92c281b6686e4b5ba50e4dd6054d4c7096a96d16cb27674376abeb1441d47");
        CHECK(choice.plan.color.feather.has_value());
        CheckHash(RenderPairFixedSeam(Textured(320,214,1),Textured(320,214,2),choice.plan.view.parameters,choice.plan.view.seam_column,choice.plan.settings).image,
            "6ff236fa9b758e3a2443c8abaf0f72657b63e254b3158e09d2541b364a65151e","v1 colour match without the feather, from the file");
        CheckHash(RenderFixedPreview(choice.plan,Textured(320,214,1),Textured(320,214,2)).image,"24322b1de57c5110e26022168936cf76401eeae4fb17f8b1990674f06ccc835c","v1 C with the feather, from the file");
        fs::remove_all(folder);
    }
}

void Frames(const FixedPreviewSource& source){
    const auto choice=ChoosePreviewC(source,MountOrientation::normal,400,267);
    CHECK(choice.mode==PreviewCMode::fixed_composite);
    if(choice.mode!=PreviewCMode::fixed_composite)return;
    const auto& plan=choice.plan;
    // Brightness is measured in each call from the frames; the mapping and the seam never move.
    const auto a=Flat(400,267,100);
    const auto dark=RenderFixedPreview(plan,a,Flat(400,267,50));
    const auto bright=RenderFixedPreview(plan,a,Flat(400,267,200));
    const auto again=RenderFixedPreview(plan,a,Flat(400,267,200));
    CHECK(dark.record.seam_x==bright.record.seam_x && dark.image.width==bright.image.width && dark.image.height==bright.image.height);
    CHECK(Near(dark.record.ratio_maximum,2,0.05) && Near(bright.record.ratio_minimum,0.5,0.05));
    CHECK(bright.image.bgr==again.image.bgr && bright.record.seam_x==again.record.seam_x); // deterministic
    const auto at=[&](const SeamBlendResult& r,unsigned x,unsigned y,unsigned c){return r.image.bgr[(static_cast<size_t>(y)*r.image.width+x)*3+c];};
    const unsigned row=plan.output_height/2,beside=plan.view.seam_column+plan.settings.width_pixels+1;
    // B is brought to A by the global gain, which stays to the right edge, times the residual at the seam, which
    // fades linearly to 1 (#415).
    const auto expected=[&](const SeamBlendResult& r,double b,unsigned x){
        const double global=r.record.color.global_gain[0],residual=r.row_gain[row][0]/global,fade=double(plan.output_width)-plan.view.seam_column;
        return b*global*(residual+(1-residual)*(x-double(plan.view.seam_column))/fade);
    };
    CHECK(Near(dark.row_ratio[row],2,0.05) && Near(bright.row_ratio[row],0.5,0.05));
    CHECK(Near(at(dark,beside,row,0),expected(dark,50,beside),2.5) && Near(at(bright,beside,row,0),expected(bright,200,beside),2.5));
    CHECK(Near(at(dark,plan.view.seam_column+1,row,0),expected(dark,50,plan.view.seam_column+1),2.5) && Near(at(dark,plan.view.seam_column+1,row,0),100,10));
    CHECK(Near(at(dark,plan.output_width-1,row,0),100,6) && Near(at(bright,plan.output_width-1,row,0),100,6));
    CHECK(a.bgr==Flat(400,267,100).bgr); // the inputs are untouched
    // A plan made again from the same file draws the same picture.
    const auto second=ChoosePreviewC(source,MountOrientation::normal,400,267);
    CHECK(second.plan.view.seam_column==plan.view.seam_column && second.plan.output_width==plan.output_width);
    CHECK(RenderFixedPreview(second.plan,a,Flat(400,267,200)).image.bgr==bright.image.bgr);
}

// ---- the colour of the live C against the full-size JPEG when the two cameras differ (#351) ----
// One page, seen by cameras whose exposure (ISO, shutter speed, aperture) or white balance differ, is drawn twice: as a full-size capture
// with the colour match that a capture applies (RenderDocumentFixedSeam, kColorMatchFeathered) and as the live view at two sizes
// (RenderFixedPreview). The difference between the cameras is made by scaling each channel of a camera after the scene is drawn, so
// the scale factors are the expectation: B is brought to A by the ratio of the factors, and the paper on both sides of the seam
// takes A's level. A comparison of the live C with the JPEG alone would pass when both were wrong in the same way.
// The tolerances are provisional (#351): they are set from the first run's printed values and are never widened to make a run pass. The
// one exception is kRetreatRatioRelative below, widened by the owner's decision and used for nothing else.
using BgrScale=std::array<double,3>; // B, G, R
constexpr double kGainRelative=0.02;   // a gain or a ratio, relative
// WIDENED from kGainRelative (2 %) to 3 % on 2026-12-07 (#351), for one check only: the ratio of a live render in the scene where A's
// paper is clipped and the colour match retreats to the luminance ratio (S4), against the expectation and against the JPEG. Every other
// check of S4, the JPEG's own ratio, and every check of S1 to S3 keep kGainRelative and the level tolerances.
// Why: in the 400x267 live view the retreat's ratio came out as 1.78405..1.79426 while the JPEG and the expectation are 1.82143 (255/140),
// at most 2.05 % apart; at 640x427 the live ratio and the JPEG agree. The estimate of the luminance ratio moves more in a small view (the
// likely cause is the fewer pixels it is estimated from; not pinned down). The owner decided on 2026-12-07 to accept that the live view and the photo differ slightly only when
// the left camera's paper is clipped. Do not use this constant for any other check, and do not widen it further without a new decision.
constexpr double kRetreatRatioRelative=0.03;
constexpr double kStepLevels=3;        // paper on the A side against the B side of the seam, 8-bit levels
constexpr double kPaperLevels=3;       // the same paper in the live C and in the JPEG, and against the level that the scale factors give
constexpr double kControlLevels=20;    // what the luminance ratio leaves in one channel of B's paper, the control that the difference is visible
constexpr double kBarMarginMm=3;       // paper windows keep this far from a bar (one cell of the smallest live view and a little)
constexpr double kSeamMarginMm=6;      // and this far from the seam (the blend, the fit's shift of the live seam)
constexpr std::uint64_t kMinimumPaperPixels=20;

struct ColourScene {const char* name;BgrScale a,b;bool a_clipped,luminance_control;};
const std::array<ColourScene,5> kColourScenes{{
    {"S1a brightness only, B x0.5",{1,1,1},{0.5,0.5,0.5},false,false},
    {"S1b brightness only, B x0.7",{1,1,1},{0.7,0.7,0.7},false,false},
    // The gains of tests/seam_color_match_tests.cpp (A yellowish, B bluish); the luminance of the two papers is nearly equal.
    {"S2 colour only",{0.80,0.98,1.06},{1.10,1.02,0.84},false,true},
    {"S3 brightness and colour",{0.90,0.95,1.00},{0.45,0.50,0.60},false,false},
    // A's paper is at 255 in every channel: it cannot be measured, so both renders retreat to the luminance ratio.
    {"S4 A clipped",{2,2,2},{1,1,1},true,false}}};

void ApplyGain(render::BgrImage& image,const BgrScale& gain){
    for(int c=0;c<3;++c){
        std::array<std::uint8_t,256> table{};
        for(int v=0;v<256;++v)table[static_cast<size_t>(v)]=static_cast<std::uint8_t>(std::clamp(std::lround(v*gain[static_cast<size_t>(c)]),0L,255L));
        for(size_t i=static_cast<size_t>(c);i<image.bgr.size();i+=3)image.bgr[i]=table[image.bgr[i]];
    }
}

struct PaperAverage {std::array<double,3> bgr{};std::uint64_t pixels{};};
// The mean colour of the samples between two sheet X in the middle half of the rows, in the pitch of the picture. A sample that is
// black in every channel is not seen by a camera and is left out; with no sample the mean is NaN, which no comparison below accepts.
PaperAverage MeanPaperColour(const render::BgrImage& image,double left_mm,double pitch_mm,double x0_mm,double x1_mm){
    PaperAverage m;
    const unsigned first=image.height/4,last=image.height-image.height/4;
    for(unsigned y=first;y<last;++y)for(unsigned x=0;x<image.width;++x){
        const double mm=left_mm+(x+.5)*pitch_mm;
        if(mm<x0_mm || mm>x1_mm)continue;
        const auto* p=&image.bgr[(static_cast<size_t>(y)*image.width+x)*3];
        if(p[0]==0 && p[1]==0 && p[2]==0)continue;
        for(size_t c=0;c<3;++c)m.bgr[c]+=p[c];
        ++m.pixels;
    }
    for(auto& v:m.bgr)v=m.pixels?v/static_cast<double>(m.pixels):std::numeric_limits<double>::quiet_NaN();
    return m;
}
double MaxChannelDifference(const std::array<double,3>& p,const std::array<double,3>& q){
    double m=0;
    for(size_t c=0;c<3;++c){
        const double d=std::abs(p[c]-q[c]);
        if(std::isnan(d))return std::numeric_limits<double>::infinity();
        m=std::max(m,d);
    }
    return m;
}
bool SameWithin(double p,double q,double relative){return std::abs(p-q)<=relative*std::max(std::abs(p),std::abs(q));}
double Luma(const BgrScale& v){return 0.114*v[0]+0.587*v[1]+0.299*v[2];}
std::string Triple(const std::array<double,3>& v){return std::to_string(v[0]).substr(0,6)+","+std::to_string(v[1]).substr(0,6)+","+std::to_string(v[2]).substr(0,6);}

// The paper on each side of the seam, in sheet millimetres: between the bar of A and the seam, and between the seam and the
// bars of B (the first bar of B and the second leave a gap between them).
struct PaperWindows {double a0,a1,b0,b1;};
PaperWindows WindowsAround(double seam_mm){
    return {kBarA.x1+kBarMarginMm,seam_mm-kSeamMarginMm,std::max(seam_mm+kSeamMarginMm,kBarsB[0].x1+kBarMarginMm),kBarsB[1].x0-kBarMarginMm};
}
struct ColourSide {SeamBlendResult drawn;PaperAverage a_side,b_side;};
ColourSide MeasureSide(SeamBlendResult drawn,double left_mm,double pitch_mm,const PaperWindows& w){
    ColourSide side;
    side.a_side=MeanPaperColour(drawn.image,left_mm,pitch_mm,w.a0,w.a1);
    side.b_side=MeanPaperColour(drawn.image,left_mm,pitch_mm,w.b0,w.b1);
    side.drawn=std::move(drawn);
    return side;
}

// Which render a check reads: the full-size JPEG or a live view (only a live view's retreat ratio takes kRetreatRatioRelative).
enum class ColourRender{jpeg,live};

// What one render must show on its own, against the scale factors of the scene.
void CheckColourSide(const std::string& where,const ColourScene& scene,const ColourSide& side,ColourRender render){
    const auto ok=[&](bool value,const std::string& what){Check(value,(where+": "+what).c_str());};
    const auto& record=side.drawn.record;
    ok(side.a_side.pixels>=kMinimumPaperPixels && side.b_side.pixels>=kMinimumPaperPixels,"the paper windows hold samples");
    if(scene.a_clipped){
        ok(record.color.mode==ColorMatchMode::rgb_paper && !record.color.global_measured && record.color.luminance_fallback && !record.feather.applied,
            "A's paper is clipped, so the colour match retreats to the luminance ratio and the feather is not applied");
        // The ratio that ties B to A is A's clipped level over B's level. The luminance ratio fades to 1 toward the right edge, so the
        // level of B's paper in a window depends on where the seam of each render lies; only A's paper (not changed by B) is compared.
        const double expected=255.0/kBase;
        // The widened tolerance (see kRetreatRatioRelative) for a live view only; the JPEG keeps kGainRelative.
        const double ratio_tolerance=render==ColourRender::live?kRetreatRatioRelative:kGainRelative;
        ok(SameWithin(record.ratio_minimum,expected,ratio_tolerance) && SameWithin(record.ratio_maximum,expected,ratio_tolerance),"the retreat's ratio is A's level over B's level");
        for(size_t c=0;c<3;++c)ok(Near(side.a_side.bgr[c],255,kPaperLevels),"A's paper is at its clipped level, channel "+std::to_string(c));
        return;
    }
    ok(record.color.mode==ColorMatchMode::rgb_paper && record.color.global_measured && !record.color.luminance_fallback,"the colour match is measured, not retreated");
    ok(record.feather.requested && record.feather.applied,"the seam feather is applied");
    for(size_t c=0;c<3;++c){
        const std::string channel=", channel "+std::to_string(c);
        ok(SameWithin(record.color.global_gain[c],scene.a[c]/scene.b[c],kGainRelative),"the global gain is A's scale factor over B's"+channel);
        const double level=std::min(255.0,std::round(kBase*scene.a[c])); // A's paper, whichever side of the seam it is seen on
        ok(Near(side.a_side.bgr[c],level,kPaperLevels) && Near(side.b_side.bgr[c],level,kPaperLevels),"the paper on both sides of the seam is at A's level"+channel);
    }
    ok(MaxChannelDifference(side.a_side.bgr,side.b_side.bgr)<kStepLevels,"no colour step across the seam");
    // The luminance equivalent of the gain, from the scale factors alone.
    const double ratio=Luma(scene.a)/Luma(scene.b);
    ok(ratio>=record.ratio_minimum*(1-kGainRelative) && ratio<=record.ratio_maximum*(1+kGainRelative),"the recorded ratio holds the ratio of the luminances of the scale factors");
}

// What the live C and the JPEG must show alike.
void CheckColourAgreement(const std::string& where,const ColourScene& scene,const ColourSide& live,const ColourSide& jpeg){
    const auto ok=[&](bool value,const std::string& what){Check(value,(where+": "+what).c_str());};
    const auto& l=live.drawn.record;const auto& j=jpeg.drawn.record;
    ok(l.color.global_measured==j.color.global_measured && l.color.luminance_fallback==j.color.luminance_fallback && l.feather.applied==j.feather.applied,
        "the live C and the JPEG take the same path of the colour match");
    if(!scene.a_clipped)
        for(size_t c=0;c<3;++c)ok(SameWithin(l.color.global_gain[c],j.color.global_gain[c],kGainRelative),"the live C and the JPEG measure the same global gain, channel "+std::to_string(c));
    // After a retreat B's paper depends on the seam of each render (see CheckColourSide), so it is compared for the colour match only.
    if(!scene.a_clipped)
        ok(MaxChannelDifference(live.b_side.bgr,jpeg.b_side.bgr)<=kPaperLevels,"B's paper has the same colour in the live C and in the JPEG");
    // After a retreat (S4 only) the widened tolerance, see kRetreatRatioRelative; every other scene keeps kGainRelative.
    const double ratio_tolerance=scene.a_clipped?kRetreatRatioRelative:kGainRelative;
    ok(SameWithin(l.ratio_minimum,j.ratio_minimum,ratio_tolerance) && SameWithin(l.ratio_maximum,j.ratio_maximum,ratio_tolerance),"the live C and the JPEG record the same ratio");
}

void ColorAgreement(const FixedPreviewSource& source){
    Check(source.loaded_v2.has_value(),"colour agreement: a v2 condition is loaded");
    if(!source.loaded_v2)return;
    const auto& loaded=*source.loaded_v2;
    const auto& parameters=loaded.profile.parameters;
    const double jpeg_seam_mm=kRegionLeftMm+(loaded.condition.seam.column+.5)*kJpegPitchMm;
    const auto windows=WindowsAround(jpeg_seam_mm);
    Check(windows.a0<windows.a1 && windows.b0<windows.b1,"colour agreement: the paper windows between the bars and the seam are not empty");
    for(const auto& scene:kColourScenes){
        // The full-size capture of the scene, as a capture draws it (the colour match with the feather).
        ColourSide jpeg,jpeg_control;
        {
            auto full=FullSize(parameters);
            ApplyGain(full.a,scene.a);ApplyGain(full.b,scene.b);
            jpeg=MeasureSide(RenderDocumentFixedSeam(full.a,full.b,parameters,loaded.condition.seam.column,kSeamBlendDesign,kColorMatchFeathered),kRegionLeftMm,kJpegPitchMm,windows);
            if(scene.luminance_control)
                jpeg_control=MeasureSide(RenderDocumentFixedSeam(full.a,full.b,parameters,loaded.condition.seam.column,kSeamBlendDesign,kColorMatchLuminanceRatio),kRegionLeftMm,kJpegPitchMm,windows);
        }
        const std::string jpeg_where=std::string(scene.name)+" JPEG";
        Check(jpeg.drawn.image.width==loaded.condition.raster.width_pixels && jpeg.drawn.image.height==loaded.condition.raster.height_pixels,(jpeg_where+": the size of the raster").c_str());
        CheckColourSide(jpeg_where,scene,jpeg,ColourRender::jpeg);
        if(scene.luminance_control){
            // The control: the luminance ratio leaves B's paper in another colour, so a colour that agrees is not a metric that cannot see colour.
            Check(jpeg_control.drawn.record.color.mode==ColorMatchMode::luminance_ratio && MaxChannelDifference(jpeg_control.b_side.bgr,jpeg.b_side.bgr)>kControlLevels,
                (jpeg_where+": control, the luminance ratio leaves B's paper in another colour").c_str());
        }
        for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{640,427},{400,267}}){
            const std::string where=std::string(scene.name)+" live "+std::to_string(view.first)+"x"+std::to_string(view.second);
            const auto choice=ChoosePreviewC(source,MountOrientation::normal,view.first,view.second);
            Check(choice.mode==PreviewCMode::fixed_composite && static_cast<bool>(choice.plan.mapped),(where+": the live C is drawn").c_str());
            if(choice.mode!=PreviewCMode::fixed_composite || !choice.plan.mapped)continue;
            const auto& plan=choice.plan;
            auto live=LiveView(parameters,view.first,view.second,MountOrientation::normal);
            ApplyGain(live.a,scene.a);ApplyGain(live.b,scene.b);
            const auto drawn=MeasureSide(RenderFixedPreview(plan,live.a,live.b),plan.grid.left_mm,plan.grid.pitch_mm,windows);
            CheckColourSide(where,scene,drawn,ColourRender::live);
            CheckColourAgreement(where,scene,drawn,jpeg);
            if(scene.luminance_control){
                const auto control=MeasureSide(RenderMappedFixedSeam(live.a,live.b,*plan.mapped,plan.view.seam_column,plan.settings,kColorMatchLuminanceRatio),
                    plan.grid.left_mm,plan.grid.pitch_mm,windows);
                Check(control.drawn.record.color.mode==ColorMatchMode::luminance_ratio && MaxChannelDifference(control.b_side.bgr,drawn.b_side.bgr)>kControlLevels,
                    (where+": control, the luminance ratio leaves B's paper in another colour").c_str());
            }
            // The values to read off the first run (#351): the tolerances above are set from these.
            std::cout<<"colour "<<where<<": gain live "<<Triple(drawn.drawn.record.color.global_gain)<<" jpeg "<<Triple(jpeg.drawn.record.color.global_gain)
                <<", ratio live "<<drawn.drawn.record.ratio_minimum<<".."<<drawn.drawn.record.ratio_maximum<<" jpeg "<<jpeg.drawn.record.ratio_minimum<<".."<<jpeg.drawn.record.ratio_maximum
                <<", B paper live "<<Triple(drawn.b_side.bgr)<<" jpeg "<<Triple(jpeg.b_side.bgr)<<", A paper live "<<Triple(drawn.a_side.bgr)<<" jpeg "<<Triple(jpeg.a_side.bgr)
                <<", step live "<<MaxChannelDifference(drawn.a_side.bgr,drawn.b_side.bgr)<<" jpeg "<<MaxChannelDifference(jpeg.a_side.bgr,jpeg.b_side.bgr)<<'\n';
        }
    }
}

void Texts(const FixedPreviewSource& source){
    auto plan=ChoosePreviewC(source,MountOrientation::normal,320,214).plan;
    CHECK(!plan.skip && plan.lens_aware);
    const auto title=FixedPreviewTitle(MountOrientation::normal,plan);
    CHECK(title.find(L"固定の合成条件 v2（レンズの歪みを補正、未承認・表示専用）")!=std::wstring::npos);
    CHECK(title.find(L"未校正")==std::wstring::npos && title.find(L"通常")!=std::wstring::npos);
    CHECK(title.find(std::to_wstring(plan.capture_seam_column))!=std::wstring::npos && title.find(L"帯の中央の仮の値")!=std::wstring::npos && title.find(L"出力ラスタの画素")!=std::wstring::npos);
    CHECK(FixedPreviewTitle(MountOrientation::rotated_180,plan).find(L"180°回転")!=std::wstring::npos);
    plan.seam_origin=FixedSeamOrigin::operator_set;
    CHECK(FixedPreviewTitle(MountOrientation::normal,plan).find(L"人が決めた値")!=std::wstring::npos);
    REJECT(FixedPreviewTitle(static_cast<MountOrientation>(7),plan));
    auto note=FixedPreviewNote(plan);
    CHECK(note.find(L"※未検証")!=std::wstring::npos && note.find(L"#309")!=std::wstring::npos && note.find(L"（S）")!=std::wstring::npos);
    CHECK(note.find(L"校正の写像（draft、未承認）")!=std::wstring::npos && note.find(L"倍率は補正しません")!=std::wstring::npos && note.find(L"保存しません")!=std::wstring::npos);
    CHECK(plan.profile_id && note.find(std::wstring(plan.profile_id->begin(),plan.profile_id->end()))!=std::wstring::npos);
    CHECK(note.find(L"寄せています")==std::wstring::npos);
    plan.seam_shift=-2;
    CHECK(FixedPreviewNote(plan).find(L"2px 左へ寄せています")!=std::wstring::npos);
    plan.seam_shift=1;
    CHECK(FixedPreviewNote(plan).find(L"1px 右へ寄せています")!=std::wstring::npos);
    plan.profile_id.reset();
    CHECK(FixedPreviewNote(plan).find(L"校正の写像（draft、未承認）")!=std::wstring::npos);
    plan.profile_id=std::string("a\xe3\x81\x82\x01z");
    CHECK(FixedPreviewNote(plan).find(L"a????z")!=std::wstring::npos); // only plain characters are shown
    // The v1 texts are as they were.
    FixedPreviewPlan v1;v1.capture_seam_column=7;
    CHECK(FixedPreviewTitle(MountOrientation::normal,v1).find(L"未校正・未承認・表示専用")!=std::wstring::npos);
    CHECK(FixedPreviewNote(v1).find(L"ライブビューと撮影画像の対応は ※未検証（#309）")!=std::wstring::npos && FixedPreviewNote(v1).find(L"校正の写像")==std::wstring::npos);
    // While a condition exists and C is not drawn with it.
    CHECK(FixedPreviewUnavailableTitle(source).find(L"v2")!=std::wstring::npos && FixedPreviewUnavailableTitle(source).find(L"未承認")!=std::wstring::npos);
    CHECK(FixedPreviewUnavailableTitle(FixedPreviewSource{}).find(L"v2")==std::wstring::npos);
    const std::vector<std::wstring> standing{title,note,FixedPreviewPositionRefusal()};
    for(const auto& text:standing)
        CHECK(text.find(L"同期")==std::wstring::npos && text.find(L"同時")==std::wstring::npos && text.find(L"合格")==std::wstring::npos);
}

// Time of one frame of C, for the decision about the coordinate table. Printed, never judged.
double MedianMilliseconds(std::vector<double> v){std::sort(v.begin(),v.end());return v[v.size()/2];}
double MillisecondsSince(std::chrono::steady_clock::time_point t){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();}
void Measure(const FixedPreviewSource& source){
    for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{640,427},{400,267}}){
        const auto begin=std::chrono::steady_clock::now();
        const auto choice=ChoosePreviewC(source,MountOrientation::normal,view.first,view.second);
        const double plan_ms=MillisecondsSince(begin);
        if(choice.mode!=PreviewCMode::fixed_composite){std::cout<<"measure: no plan for "<<view.first<<"x"<<view.second<<'\n';continue;}
        const auto& plan=choice.plan;
        const auto live=LiveView(source.loaded_v2->profile.parameters,view.first,view.second,MountOrientation::normal);
        const auto direct=LiveViewMappedInput(source.loaded_v2->profile.parameters,plan.grid,synthetic_live_view_maps::NominalD810Maps(view.first,view.second),view.first,view.second,false);
        std::vector<double> table_ms,direct_ms,luminance_ms;
        for(int i=0;i<15;++i){
            auto t0=std::chrono::steady_clock::now();
            (void)RenderFixedPreview(plan,live.a,live.b);
            table_ms.push_back(MillisecondsSince(t0));
            t0=std::chrono::steady_clock::now();
            (void)RenderMappedFixedSeam(live.a,live.b,direct,plan.view.seam_column,plan.settings);
            direct_ms.push_back(MillisecondsSince(t0));
            t0=std::chrono::steady_clock::now();
            (void)RenderMappedFixedSeam(live.a,live.b,direct,plan.view.seam_column,plan.settings,kColorMatchLuminanceRatio);
            luminance_ms.push_back(MillisecondsSince(t0));
        }
        std::cout<<"measure "<<view.first<<'x'<<view.second<<": grid "<<plan.output_width<<'x'<<plan.output_height<<" ("<<plan.output_width*plan.output_height<<" px), plan with table "
            <<plan_ms<<" ms, frame with table "<<MedianMilliseconds(table_ms)<<" ms, frame with direct mapping "<<MedianMilliseconds(direct_ms)
            <<" ms (luminance ratio of before #415 "<<MedianMilliseconds(luminance_ms)<<" ms), table "<<(plan.output_width*plan.output_height*sizeof(render::Point)*2)/1024<<" KiB\n";
    }
    // A region of the size of the whole sheet (the fixture cameras reach from 0 to 1175 mm across): the grid of a real rig.
    {
        auto sheet=*source.loaded_v2;
        sheet.condition.raster=render::OutputRaster{render::DocumentRegionUm{20000,20000,1150000,800000},200,8898,6142};
        sheet.condition.seam={4409,FixedSeamOrigin::operator_set};
        for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{640,427},{400,267}}){
            const auto begin=std::chrono::steady_clock::now();
            const auto plan=PlanFixedPreviewV2(sheet,MountOrientation::normal,view.first,view.second);
            const double plan_ms=MillisecondsSince(begin);
            if(plan.skip){std::cout<<"measure sheet "<<view.first<<'x'<<view.second<<": no plan ("<<plan.detail<<")\n";continue;}
            const auto live=LiveView(sheet.profile.parameters,view.first,view.second,MountOrientation::normal);
            const auto direct=LiveViewMappedInput(sheet.profile.parameters,plan.grid,synthetic_live_view_maps::NominalD810Maps(view.first,view.second),view.first,view.second,false);
            std::vector<double> table_ms,direct_ms,luminance_ms;
            for(int i=0;i<7;++i){
                auto t0=std::chrono::steady_clock::now();
                (void)RenderFixedPreview(plan,live.a,live.b);
                table_ms.push_back(MillisecondsSince(t0));
                t0=std::chrono::steady_clock::now();
                (void)RenderMappedFixedSeam(live.a,live.b,direct,plan.view.seam_column,plan.settings);
                direct_ms.push_back(MillisecondsSince(t0));
                t0=std::chrono::steady_clock::now();
                (void)RenderMappedFixedSeam(live.a,live.b,direct,plan.view.seam_column,plan.settings,kColorMatchLuminanceRatio);
                luminance_ms.push_back(MillisecondsSince(t0));
            }
            std::cout<<"measure sheet "<<view.first<<'x'<<view.second<<": grid "<<plan.output_width<<'x'<<plan.output_height<<" ("<<plan.output_width*plan.output_height<<" px), plan with table "
                <<plan_ms<<" ms, frame with table "<<MedianMilliseconds(table_ms)<<" ms, frame with direct mapping "<<MedianMilliseconds(direct_ms)
                <<" ms (luminance ratio of before #415 "<<MedianMilliseconds(luminance_ms)<<" ms), table "<<(plan.output_width*plan.output_height*sizeof(render::Point)*2)/1024<<" KiB, seam shift "<<plan.seam_shift<<'\n';
        }
    }
    // The earlier C for reference.
    const auto v1=PlanFixedPreview(MakeV1Condition(930,9,1840,1228),MountOrientation::normal,640,427);
    if(!v1.skip){
        const auto a=Textured(640,427,1),b=Textured(640,427,2);
        std::vector<double> ms;
        for(int i=0;i<15;++i){const auto t0=std::chrono::steady_clock::now();(void)RenderFixedPreview(v1,a,b);ms.push_back(MillisecondsSince(t0));}
        std::cout<<"measure v1 640x427: output "<<v1.output_width<<'x'<<v1.output_height<<", frame "<<MedianMilliseconds(ms)<<" ms\n";
        // The luminance ratio of before #415 on the same frames, to see what the colour match adds.
        std::vector<double> before;
        for(int i=0;i<15;++i){const auto t0=std::chrono::steady_clock::now();(void)RenderPairFixedSeam(a,b,v1.view.parameters,v1.view.seam_column,v1.settings,kColorMatchLuminanceRatio);before.push_back(MillisecondsSince(t0));}
        std::cout<<"measure v1 640x427 luminance ratio: frame "<<MedianMilliseconds(before)<<" ms\n";
    }
}
}

int main(int argc,char* argv[]){
    try{
        if(argc<2)throw std::invalid_argument("expected the shared rig profile v2 fixture folder");
        const bool measure=argc>=3 && std::string(argv[2])=="--measure";
        const bool print=measure || (argc>=3 && std::string(argv[2])=="--print");
        draft=ReadAll(fs::path(argv[1])/"calibrated-draft.json");
        if(draft.empty())throw std::runtime_error("fixture profile is missing");
        // Both cameras get a lens: radial terms and a small tangential one (a barrel-like distortion of about 1 %).
        lens=ReplaceAll(draft,"\"k1\": 0.0","\"k1\": -0.05");
        lens=ReplaceAll(lens,"\"k2\": 0.0","\"k2\": 0.02");
        lens=ReplaceAll(lens,"\"p1\": 0.0","\"p1\": 0.0005");
        root=TempParent()/("fixed-composite-preview-v2-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(root);

        V1IsPinned();
        SourceOfS();
        Grid();
        const auto normal=MakeFolder("normal",lens,nullptr);
        const auto rotated=MakeFolder("rotated",lens,kRotated);
        Check(normal.made,("normal condition made: "+normal.message).c_str());
        Check(rotated.made,("rotated condition made: "+rotated.message).c_str());
        if(normal.made && rotated.made){
            const auto source=Load(normal.folder),turned=Load(rotated.folder);
            CHECK(source.loaded_v2 && turned.loaded_v2);
            if(source.loaded_v2 && turned.loaded_v2){
                CHECK(source.loaded_v2->condition.seam.column==turned.loaded_v2->condition.seam.column);
                Mapping(source,turned);
                SPerCamera(source,turned);
                const auto full=FullSize(source.loaded_v2->profile.parameters);
                const auto jpeg=FullSizeJpeg(*source.loaded_v2,full);
                if(print)std::cout<<"jpeg: seam "<<jpeg.seam_mm<<" mm, bars A "<<jpeg.where.a<<" B1 "<<jpeg.where.b1<<" B2 "<<jpeg.where.b2<<" mm, seam column "<<source.loaded_v2->condition.seam.column<<'\n';
                for(const auto& view:std::vector<std::pair<unsigned,unsigned>>{{640,427},{512,342},{400,267},{320,214},{640,400},{480,427}}){
                    Geometry("normal",source,MountOrientation::normal,jpeg,view.first,view.second,print);
                    Geometry("rotated-180",turned,MountOrientation::rotated_180,jpeg,view.first,view.second,print);
                }
                Turned(source,turned);
                States(normal.folder,rotated.folder);
                Frames(source);
                LiveFeather(source);
                ColorAgreement(source);
                Texts(source);
                if(measure)Measure(source);
            }
        }
        std::error_code ignored;fs::remove_all(root,ignored);
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
