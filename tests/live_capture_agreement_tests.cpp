// The live mapping and the capture's mapping apply the same surface (#434). The live C draws camera B with the pose and
// LiveAppliedSurfaceOf(the estimated plane); the capture's level draws it with the pose and
// SurfaceAppliedAcrossWidthOfLambda(the estimated plane, the capture's lambda). These tests hold the two paths together on one
// synthetic rig, reading the products' own fields (the capture's lambda, the live outcome's two planes, the live inputs, the level's
// mapping) and never making the lambda or the applied plane again here:
//  - the live outcome's surface is the capture's rule applied to the live estimate, bit for bit;
//  - estimates that differ only in the slope across the width give the same mapping on both paths, and estimates that differ in the
//    slope across the width and have a height stretch the mapping across the width by less than the line;
//  - C draws the mapping the JPEG's maker draws, at the capture's scale and at the live view's;
//  - one estimate given to both paths gives one mapping;
//  - the live estimator (half size, both mounts) and the capture's estimator (raw size), each on its own frames of one scene, give
//    mappings that agree at the seam column and the last column within the line, also with the paper's content moved between the two;
//  - the rule gives the values of an independent implementation (tests/fixtures/surface-applied: synthetic rigs, estimates and poses,
//    and what that implementation made of them), within 1e-6 mm;
//  - S of the live view (#309, T2-min): live frames made from the full-size frames by a reduction that does not go through the product's
//    mapping, with an S that is not the nominal one and differs between the cameras (synthetic), agree with the capture's estimate within
//    the same line when the plan has that S, and do not when the plan has the nominal S;
//  - a position corrected from the photos (#437): the capture path's corrected mapping H, the table the live runtime bakes with it in the
//    session after the shot, the position that runtime then gives the next capture and that capture's mapping are H to the bit, and the
//    live log's position reads as the next capture's record of it;
//  - patterns that disagreed against too few patterns (#456, Q21): the one function that both estimate sites call gives the code, and the live
//    row, the capture's sentence and AssessEvidenceShortage tell the same thing about every estimate of a table of counts.
// Everything is synthetic: the scenes of tests/parallax_scene.hpp on its standard raster (48 dpi) and camera A, with camera B 2 percent
// higher than A, and the synthetic values of the fixture. No camera or window; the one data file read is the fixture (argv[1] is its folder), and the check of the two estimate sites reads two source files.
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/capture_registration.hpp"
#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/m2/experimental/seam_blend.hpp"
#include "a0/phase0/experimental/live_registration_runtime.hpp"
#include "a0/phase0/experimental/live_registration_estimate.hpp"
#include "parallax_scene.hpp"
#include "synthetic_live_view_maps.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;
namespace ex=a0::m2::experimental;
namespace render=a0::m2::render;
namespace cr=a0::m2::experimental::content_registration;
namespace ps=parallax_scene;
using Pose=cr::PoseParameters;

namespace {
int checks=0,failures=0;
void Check(bool ok,const std::string& what,int line){++checks;if(!ok){++failures;std::cerr<<"FAIL line "<<line<<": "<<what<<'\n';}}
#define CHECK(x) Check((x),#x,__LINE__)
void Threw(const char* name,const std::exception& error){Check(false,std::string(name)+" threw: "+error.what(),0);}

// ---- Lines (not moved after a result) ---------------------------------------------------------------------------------------------
// The stretch across the width between two mappings, in drawing mm: the gate's 0.8 px of the product's condition raster. The synthetic
// raster is 48 dpi, where 0.8 px would be about 0.42 mm, so the line is held in drawing mm and the 48 dpi pixels are printed beside it.
constexpr double kStretchLineMm=0.113;
// One estimate through the two paths: the two mappings place every point of the raster within this (drawing mm).
constexpr double kWiringLineMm=1e-9;
// C's pixel against the JPEG maker's pixel at the same drawing point, in live pixels.
constexpr double kLiveConventionLinePx=1e-6;
// The products' functions against the values of the independent implementation (drawing mm).
constexpr double kIndependentLineMm=1e-6;

// ---- Bits ----------------------------------------------------------------------------------------------------------------------------
std::uint64_t BitsOf(double v){std::uint64_t b{};std::memcpy(&b,&v,sizeof b);return b;}
bool SamePlaneBits(const ex::SurfacePlane& a,const ex::SurfacePlane& b){return BitsOf(a.h0_mm)==BitsOf(b.h0_mm) && BitsOf(a.slope_x)==BitsOf(b.slope_x) && BitsOf(a.slope_y)==BitsOf(b.slope_y);}
bool SamePoseBits(const Pose& a,const Pose& b){
    return BitsOf(a.rx_deg)==BitsOf(b.rx_deg) && BitsOf(a.ry_deg)==BitsOf(b.ry_deg) && BitsOf(a.rz_deg)==BitsOf(b.rz_deg) &&
        BitsOf(a.tx_mm)==BitsOf(b.tx_mm) && BitsOf(a.ty_mm)==BitsOf(b.ty_mm) && BitsOf(a.tz_percent)==BitsOf(b.tz_percent);
}
bool SamePoint(const render::Point& a,const render::Point& b){return BitsOf(a.x)==BitsOf(b.x) && BitsOf(a.y)==BitsOf(b.y);}
double TiltDegOf(const ex::SurfacePlane& p){return std::atan(std::hypot(p.slope_x,p.slope_y))*180/ps::kPi;}
void Print(const char* what,const Pose& p,const ex::SurfacePlane& s){
    std::cout<<"    "<<what<<": pose "<<p.rx_deg<<' '<<p.ry_deg<<' '<<p.rz_deg<<' '<<p.tx_mm<<' '<<p.ty_mm<<' '<<p.tz_percent
        <<"; plane "<<s.h0_mm<<' '<<s.slope_x<<' '<<s.slope_y<<'\n';
}

// ---- The rig -------------------------------------------------------------------------------------------------------------------------
// The standard raster and camera A, with camera B 2 percent higher than A: with the two cameras at one height the stretch of a level
// plane across the width cancels, and a rule that is wrong in the height would not show.
ps::Rig AgreementRig(){
    auto rig=ps::StandardRig();
    rig.camera_b=ps::MakeCamera(520,180,714,-0.4,0.2,-0.1);
    return rig;
}
// A pose of camera B that is not zero in any component (synthetic).
const Pose kSyntheticPose{0.15,-0.1,0.3,2.0,-1.5,0.4};

// ---- Live frames (the helpers of tests/live_registration_estimator_tests.cpp, unchanged) -----------------------------------------------
constexpr unsigned kViewWidth=ps::kRawWidth/2,kViewHeight=ps::kRawHeight/2;
constexpr double kScale=0.5;         // live pixels per raw pixel
constexpr double kNoiseSigma=2.0;    // DN

// The raw frame reduced by 2: live pixel (j, k) is the raw frame around (2j, 2k) under the kernel (1 2 1)/4 in both directions,
// so a live coordinate is the raw coordinate times 0.5 with no half-pixel shift (the convention of LiveViewOutputToCamera).
render::BgrImage Reduce(const render::BgrImage& raw){
    render::BgrImage out{raw.width/2,raw.height/2,std::vector<std::uint8_t>(static_cast<size_t>(raw.width/2)*(raw.height/2)*3)};
    const int w=static_cast<int>(raw.width),h=static_cast<int>(raw.height);
    constexpr int weight[3]{1,2,1};
    for(unsigned k=0;k<out.height;++k)for(unsigned j=0;j<out.width;++j)for(int c=0;c<3;++c){
        int sum=0;
        for(int b=-1;b<=1;++b)for(int a=-1;a<=1;++a){
            const int x=std::clamp(static_cast<int>(2*j)+a,0,w-1),y=std::clamp(static_cast<int>(2*k)+b,0,h-1);
            sum+=weight[a+1]*weight[b+1]*raw.bgr[(static_cast<size_t>(y)*raw.width+x)*3+c];
        }
        out.bgr[(static_cast<size_t>(k)*out.width+j)*3+c]=static_cast<std::uint8_t>((sum+8)/16);
    }
    return out;
}
// Noise that is about Gaussian (the sum of four uniform draws), the same for the three channels of a pixel, from a seed.
void AddNoise(render::BgrImage& image,std::uint64_t seed,double sigma){
    ps::Lcg r{seed*0x9E3779B97F4A7C15ull+1};
    for(size_t i=0;i<image.bgr.size();i+=3){
        const double n=(r.Uniform()+r.Uniform()+r.Uniform()+r.Uniform()-2.0)*std::sqrt(3.0)*sigma;
        for(int c=0;c<3;++c)image.bgr[i+c]=static_cast<std::uint8_t>(std::clamp(std::lround(image.bgr[i+c]+n),0L,255L));
    }
}
// The frame turned by 180 degrees (what OrientRenderInput does to the frames of a rig mounted upside down).
render::BgrImage Turned(const render::BgrImage& image){
    auto out=image;
    const size_t n=static_cast<size_t>(image.width)*image.height;
    for(size_t i=0;i<n;++i)for(int c=0;c<3;++c)out.bgr[i*3+c]=image.bgr[(n-1-i)*3+c];
    return out;
}
render::BgrImage Blank(){return render::BgrImage{kViewWidth,kViewHeight,std::vector<std::uint8_t>(static_cast<size_t>(kViewWidth)*kViewHeight*3,128)};}

// ---- The live side ---------------------------------------------------------------------------------------------------------------------
// The limits of the live view and the condition's ranges that tests/live_registration_estimator_tests.cpp runs with (development
// values for the synthetic rig, not product values).
cr::RegistrationLimits LiveLimits(){
    cr::RegistrationLimits l;
    l.brown_lowe_alpha=8;l.brown_lowe_beta=0.3;l.minimum_unique_blocks=3;
    l.maximum_prediction_sigma_px=0.25;l.maximum_residual_rms_px=0.3;l.maximum_residual_p95_px=0.6;l.maximum_bin_bias_px=0.25;
    l.convergence_px=0.05;l.start_agreement_px=0.25;
    return l;
}
LiveRegistrationRanges Ranges(){
    LiveRegistrationRanges r;
    r.envelope.position_mm=10;r.envelope.rotation_deg=2;r.envelope.tilt_deg=1;r.envelope.height_percent=1;
    r.surface_envelope=ex::SurfaceEnvelope{40,8};
    r.omega_margin_px=4;r.guard_px=14;r.band_half_width_px=178;
    r.apply_beyond_envelope=true;
    return r;
}
// S of the live view for these frames: the nominal one (the live frame shows the whole raw frame at half the size), and a synthetic one.
LiveViewMaps NominalMaps(){return synthetic_live_view_maps::NominalMaps({ps::kRawWidth,ps::kRawHeight},{kViewWidth,kViewHeight});}
LiveViewMaps SyntheticMaps(){return synthetic_live_view_maps::SyntheticMaps({ps::kRawWidth,ps::kRawHeight},{kViewWidth,kViewHeight});}

// The plan of a live C at half the raw size, as the estimator's tests build it (LiveRig there), for a given rig and mount.
struct LiveSide {
    ps::Rig rig;
    ps::SeamPlacement seam;
    bool turned{};
    std::shared_ptr<LiveRegistrationContext> context;
    std::shared_ptr<const FixedPreviewPlan> plan;
    LiveSide(const ps::Rig& r,bool turned_mount,const LiveViewMaps& maps=NominalMaps()):rig(r),seam(ps::PlaceSeam(r)),turned(turned_mount){
        const auto parameters=rig.Parameters();
        const auto grid=MakeFixedPreviewGrid(rig.raster,kScale);
        const ex::RegisteredMapping fixed{Pose{},{},std::nullopt};
        context=std::make_shared<LiveRegistrationContext>(parameters,rig.raster,seam.column,grid,maps.camera_b,kViewWidth,kViewHeight,turned,fixed);
        context->live_limits=LiveLimits();
        context->table_a=BakeOutputToCamera(LiveViewOutputToCamera(parameters.camera_a,grid,maps.camera_a,kViewWidth,kViewHeight,turned),grid.width,grid.height);
        context->table_b=BakeOutputToCamera(LiveViewRegisteredOutputToCamera(*context,fixed),grid.width,grid.height);
        FixedPreviewPlan p;
        p.lens_aware=true;p.view_width=kViewWidth;p.view_height=kViewHeight;p.scale_x=p.scale_y=kScale;p.view_maps=maps;
        p.grid=grid;p.output_width=grid.width;p.output_height=grid.height;
        p.capture_seam_column=seam.column;
        p.scaled_seam_column=static_cast<std::uint32_t>(std::floor((seam.column+0.5)*kScale));
        p.view.seam_column=p.scaled_seam_column;
        p.settings=ScaleSeamBlendSettings(ex::kSeamBlendDesign,640.0/7360.0,640.0/7360.0);
        p.mapped=std::make_shared<const ex::MappedFixedSeamInput>(ex::MappedFixedSeamInput{grid.width,grid.height,
            TableOutputToCamera(context->table_a,grid.width,grid.height),TableOutputToCamera(context->table_b,grid.width,grid.height)});
        p.live=context;
        plan=std::make_shared<const FixedPreviewPlan>(std::move(p));
    }
};
// One full job through MakeLiveEstimator with an entrance that keeps the inputs the product prepared from the plan. `estimate` false:
// the entrance answers LiveEstimatorNotConnected and only the inputs are read.
struct LiveRun {
    LiveEstimatorInputs inputs;
    LiveEstimateOutcome outcome;
    bool recorded{};
};
LiveRun RunLive(const LiveSide& live,const render::BgrImage& a,const render::BgrImage& b,bool estimate){
    LiveRun run;
    const auto plan=live.plan;
    LiveEstimatorEntrance entrance=[&run,estimate](const LiveEstimatorInputs& in){
        run.inputs=in;run.recorded=true;
        return estimate?EstimateLiveRegistration(in,kLiveEstimatorDesignDraft):LiveEstimatorNotConnected(in);
    };
    const auto estimator=MakeLiveEstimator([plan]{return plan;},kLiveTrackerDesignDraft,std::move(entrance),Ranges());
    LiveJob job;job.kind=LiveJobKind::full;
    run.outcome=estimator(job,a,b);
    // The job and the frames the inputs pointed at do not outlive the call; the model of B lives in the plan's context.
    run.inputs.job=nullptr;run.inputs.camera_a=nullptr;run.inputs.camera_b=nullptr;run.inputs.stop=nullptr;
    return run;
}
LiveRun InputsOnly(const LiveSide& live){const auto blank=Blank();return RunLive(live,blank,blank,false);}

// ---- The capture side ------------------------------------------------------------------------------------------------------------------
// The settings of tests/capture_registration_tests.cpp (Request, Lines) on this rig, with the seam column given (the live context's).
ex::RegistrationLines Lines(){
    ex::RegistrationLines l;
    l.envelope={10,2,1,5};l.surface_envelope=ex::SurfaceEnvelope{40,8};l.apply_beyond_envelope=true;l.max_lift_mm=1.0;
    l.seam_limit_px=1;l.seam_guard_band_px=0.25;
    return l;
}
ex::CaptureRegistrationRequest Request(const render::DocumentRenderParameters& parameters,const render::BgrImage& a,const render::BgrImage& b,std::uint32_t seam){
    ex::CaptureRegistrationRequest r;
    r.camera_a=&a;r.camera_b=&b;r.parameters=&parameters;
    r.estimator.geometry={seam,8,4,40,200};
    r.estimator.envelope={10.0,2.0,1.0,1.0};
    r.estimator.limits.brown_lowe_alpha=8;r.estimator.limits.brown_lowe_beta=0.3;r.estimator.limits.minimum_unique_blocks=2;
    r.estimator.limits.maximum_prediction_sigma_px=1.0;r.estimator.limits.maximum_residual_rms_px=0.5;r.estimator.limits.maximum_residual_p95_px=1.0;
    r.estimator.limits.maximum_bin_bias_px=0.5;r.estimator.limits.convergence_px=0.02;r.estimator.limits.start_agreement_px=0.3;
    r.estimator.design=cr::kRegistrationDesignDraft;
    r.estimator.design.coarse_block_rows=256;r.estimator.design.coarse_maximum_radius_px=256;r.estimator.design.fine_point_spacing_px=32;
    r.estimator.design.fine_patch_px=48;r.estimator.design.fine_search_radius_px=16;r.estimator.design.fine_maximum_search_radius_px=64;
    r.estimator.design.fine_global_search_radius_px=36;
    r.lines=Lines();r.lines.envelope=r.estimator.envelope;
    r.blend=ex::kSeamBlendDesign;
    r.design=ex::CaptureRegistrationDesignDraft();
    for(auto* d:{&r.design.omega,&r.design.band}){d->global_search_radius_px=128;d->global_minimum_anchors=2;}
    r.cover_check=[parameters,&a,&b,seam](const ex::RegisteredMapping& m){
        const auto pair=ex::RegisteredDocumentMappedFixedSeamInput(parameters,m,seam);
        return ex::MappingCoverCheck{ex::CanRenderMappedFixedSeam(a,b,pair,seam,ex::kSeamBlendDesign),true};
    };
    r.thread_count=4;
    return r;
}
// One capture prepared on the given frames (the stored order, the raw size of the synthetic rig).
struct CaptureSide {
    render::DocumentRenderParameters parameters;
    std::uint32_t seam{};
    render::BgrImage a,b;
    ex::CaptureRegistrationRequest request;
    std::optional<ex::PreparedCaptureRegistration> prepared;
    CaptureSide(const ps::Rig& rig,std::uint32_t seam_column,render::BgrImage frame_a,render::BgrImage frame_b)
        :parameters(rig.Parameters()),seam(seam_column),a(std::move(frame_a)),b(std::move(frame_b)){
        request=Request(parameters,a,b,seam);
        prepared=ex::PrepareCaptureRegistration(request);
    }
    CaptureSide(const CaptureSide&)=delete;
    CaptureSide& operator=(const CaptureSide&)=delete;
    [[nodiscard]] const ex::CaptureRegistration& Capture() const {return prepared->capture;}
};
// The level the capture chooses for a trusted estimate of the given pose and plane: the capture's lambda, its lines and base pose, no layer
// 2, every candidate passing the cheap check.
ex::GeometryLevelDecision CaptureLevelOf(const CaptureSide& capture,const Pose& pose,const ex::SurfacePlane& estimated){
    cr::RegistrationResult e;e.state=cr::RegistrationState::verified;e.has_estimate=true;e.pose=pose;
    ex::SurfaceEstimate surface;surface.state=ex::SurfaceState::estimated;surface.plane=estimated;surface.tilt_deg=TiltDegOf(estimated);
    ex::GeometryLevelInput in;in.registration=&e;in.surface=&surface;in.lines=&capture.request.lines;
    in.base_pose=capture.request.base_pose;in.seam_column=capture.seam;
    in.cover_check=[](const ex::RegisteredMapping&){return ex::MappingCoverCheck{true,true};};
    in.seam_line_lambda=capture.Capture().seam_line_lambda;
    return ex::SelectGeometryLevel(in);
}

// ---- The ruler: two mappings on the condition's raster, by one maker --------------------------------------------------------------------
render::Point DrawingPoint(const render::OutputRaster& raster,double column,double row){
    const auto f=cr::FrameOfRaster(raster);
    return {f.left_mm+(column+0.5)*f.pitch_mm,f.top_mm+(row+0.5)*f.pitch_mm};
}
render::Matrix3 RulerOf(const LiveRegistrationContext& c,const ex::RegisteredMapping& m){
    return cr::RegisteredHomography(c.model_b,c.centre_a,c.origin_mm,m.pose,m.surface);
}
render::Point Moved(const render::Matrix3& h,render::Point x){
    render::Point out{};
    if(!render::TryTransform(h,x,out))throw std::runtime_error("the ruler cannot place a point");
    return out;
}
render::Point Difference(const render::Matrix3& one,const render::Matrix3& other,render::Point x){
    const auto p=Moved(one,x),q=Moved(other,x);
    return {p.x-q.x,p.y-q.y};
}
// Over every row: the largest |delta| at the seam column and at the last column, and the largest |delta(last) - delta(seam)| (the
// stretch across the width), where delta is where one mapping puts B's drawing point minus where the other puts it (mm).
struct Spread {double seam_mm{},last_mm{},stretch_mm{};std::uint32_t rows{};};
Spread SpreadOf(const LiveRegistrationContext& c,const ex::RegisteredMapping& one,const ex::RegisteredMapping& other){
    const auto h1=RulerOf(c,one),h2=RulerOf(c,other);
    const double last=static_cast<double>(c.raster.width_pixels)-1;
    Spread s;
    for(std::uint32_t y=0;y<c.raster.height_pixels;++y){
        const auto at_seam=Difference(h1,h2,DrawingPoint(c.raster,c.seam_column,y)),at_last=Difference(h1,h2,DrawingPoint(c.raster,last,y));
        s.seam_mm=std::max(s.seam_mm,std::hypot(at_seam.x,at_seam.y));
        s.last_mm=std::max(s.last_mm,std::hypot(at_last.x,at_last.y));
        s.stretch_mm=std::max(s.stretch_mm,std::hypot(at_last.x-at_seam.x,at_last.y-at_seam.y));
        ++s.rows;
    }
    return s;
}
// The largest |delta| over every column and every row of the raster (mm).
double WholeGapMm(const LiveRegistrationContext& c,const ex::RegisteredMapping& one,const ex::RegisteredMapping& other){
    const auto h1=RulerOf(c,one),h2=RulerOf(c,other);
    double worst=0;
    for(std::uint32_t y=0;y<c.raster.height_pixels;++y)for(std::uint32_t x=0;x<c.raster.width_pixels;++x){
        const auto d=Difference(h1,h2,DrawingPoint(c.raster,x,y));
        worst=std::max(worst,std::hypot(d.x,d.y));
    }
    return worst;
}
double PitchMm(const render::OutputRaster& raster){return cr::FrameOfRaster(raster).pitch_mm;}

// ---- Scenes ----------------------------------------------------------------------------------------------------------------------------
struct Paper {
    std::shared_ptr<ps::SceneModel> model;
    render::BgrImage raw_a,raw_b;
};
// The raw frames of a paper on the rig: the height field, B's real pose, and the paper's content moved along x by shift_x_mm.
Paper Draw(const ps::Rig& rig,const ps::SeamPlacement& seam,const ps::HeightField& field,const Pose& b_pose,double shift_x_mm){
    ps::SceneSpec spec;spec.name="agreement";spec.field=field;spec.b_pose=b_pose;
    Paper paper;
    paper.model=std::make_shared<ps::SceneModel>(rig,seam,spec);
    if(shift_x_mm!=0){
        const auto base=paper.model->sheet;
        paper.model->sheet=[base,shift_x_mm](double x,double y){return base(x-shift_x_mm,y);};
    }
    paper.raw_a=ps::RenderRaw(*paper.model,ps::Camera::a);
    paper.raw_b=ps::RenderRaw(*paper.model,ps::Camera::b);
    return paper;
}
render::BgrImage LiveFrame(const render::BgrImage& raw,std::uint64_t seed,bool turned){
    auto frame=Reduce(raw);
    AddNoise(frame,seed,kNoiseSigma);
    return turned?Turned(frame):frame;
}
render::BgrImage CaptureFrame(const render::BgrImage& raw,std::uint64_t seed){auto frame=raw;AddNoise(frame,seed,kNoiseSigma);return frame;}

// The scene of the comparisons of the estimates: the sheet of tests/capture_registration_tests.cpp (TiltedSheet: 6 mm up at the seam,
// 2 degrees across the width, 0.5 degrees along the height), B at its calibrated pose, seen by the live view (normal mount) and by the
// capture. Made once.
struct TiltedScene {
    ps::Rig rig;
    ps::SeamPlacement seam;
    Paper paper;
    LiveSide live;
    LiveRun live_run;
    std::unique_ptr<CaptureSide> capture;
    explicit TiltedScene(const ps::Rig& r)
        :rig(r),seam(ps::PlaceSeam(r)),paper(Draw(r,seam,[&]{ps::HeightField f;f.plane=ps::PlaneOver(seam,6.0,2.0,0.5);return f;}(),Pose{},0)),live(r,false){
        live_run=RunLive(live,LiveFrame(paper.raw_a,21,false),LiveFrame(paper.raw_b,22,false),true);
        capture=std::make_unique<CaptureSide>(rig,seam.column,CaptureFrame(paper.raw_a,31),CaptureFrame(paper.raw_b,32));
    }
};
const TiltedScene& Tilted(){
    static std::unique_ptr<TiltedScene> scene;
    if(!scene)scene=std::make_unique<TiltedScene>(AgreementRig());
    return *scene;
}

// ---- T26 (a): the live surface is the capture's rule on the live estimate ---------------------------------------------------------------
void LiveSurfaceIsTheCaptureRule(){
    std::cout<<"the live surface is the capture's rule on the live estimate\n";
    const auto& s=Tilted();
    const auto& o=s.live_run.outcome;
    const auto& c=s.capture->Capture();
    std::cout<<std::setprecision(17)<<"    live usable "<<o.usable<<", capture level "<<ex::GeometryLevelCode(c.level.level)<<", lambda "
        <<(c.seam_line_lambda?*c.seam_line_lambda:0.0)<<'\n';
    Print("live estimate",o.pose,o.estimated_surface);
    Print("live applied",o.pose,o.surface);
    Print("capture estimate",c.registration.pose,c.surface.plane);
    Print("capture level",c.level.mapping.pose,c.level.mapping.surface);
    // The premise: both paths estimated a plane on this scene, and the slope across the width and the height tell the planes apart.
    const bool live_estimated=o.usable && s.live_run.recorded && std::abs(o.estimated_surface.slope_x)>0.01 && std::abs(o.estimated_surface.h0_mm)>1;
    const bool capture_estimated=(c.level.level==ex::GeometryLevel::g1 || c.level.level==ex::GeometryLevel::g2) && c.seam_line_lambda.has_value();
    CHECK(live_estimated);
    CHECK(capture_estimated);
    if(!live_estimated || !capture_estimated)return;
    const auto rule=cr::SurfaceAppliedAcrossWidthOfLambda(o.estimated_surface,*c.seam_line_lambda);
    CHECK(SamePlaneBits(o.surface,rule));
    CHECK(BitsOf(o.surface.slope_x)==BitsOf(0.0) && BitsOf(o.surface.h0_mm)!=BitsOf(o.estimated_surface.h0_mm));
}

// ---- T26 (b1): the slope across the width alone does not change the mapping, on either path ----------------------------------------------
void SlopeAcrossAloneLeavesTheMapping(){
    std::cout<<"the slope across the width alone leaves the mapping\n";
    const LiveSide live(AgreementRig(),false);
    const auto run=InputsOnly(live);
    CHECK(run.recorded && !run.outcome.usable);
    const auto& capture=*Tilted().capture;
    const ex::SurfacePlane e1{0,-0.04,0},e2{0,-0.01,0};
    for(const Pose& pose:{Pose{},kSyntheticPose}){
        const auto d1=CaptureLevelOf(capture,pose,e1),d2=CaptureLevelOf(capture,pose,e2);
        CHECK(d1.level==ex::GeometryLevel::g2 && d2.level==ex::GeometryLevel::g2);
        CHECK(SamePoseBits(d1.mapping.pose,d2.mapping.pose) && SamePlaneBits(d1.mapping.surface,d2.mapping.surface));
        const auto s1=LiveAppliedSurfaceOf(run.inputs,e1),s2=LiveAppliedSurfaceOf(run.inputs,e2);
        CHECK(SamePlaneBits(s1,s2));
        const auto m1=LiveViewRegisteredOutputToCamera(*live.context,ex::RegisteredMapping{pose,s1,std::nullopt});
        const auto m2=LiveViewRegisteredOutputToCamera(*live.context,ex::RegisteredMapping{pose,s2,std::nullopt});
        bool same=true;std::uint32_t n=0;
        for(std::uint32_t y=0;y<live.plan->output_height;++y)for(std::uint32_t x=0;x<live.plan->output_width;++x){
            render::Point a{},b{};
            const bool oa=m1({double(x),double(y)},a),ob=m2({double(x),double(y)},b);
            same=same && oa==ob && (!oa || SamePoint(a,b));++n;
        }
        CHECK(same && n==live.plan->output_width*live.plan->output_height && n>0);
    }
}

// ---- T26 (b2): a slope across the width with a height stretches the mapping across the width less than the line ---------------------------
void StretchAcrossTheWidth(){
    std::cout<<"the stretch across the width of two slopes across the width\n";
    const LiveSide live(AgreementRig(),false);
    const auto run=InputsOnly(live);
    const auto& capture=*Tilted().capture;
    const auto& ruler=*live.context;
    const double pitch=PitchMm(ruler.raster);
    const std::pair<double,double> heights[]{{0,0.009},{-3,0.009},{-40,0.009}};
    for(const Pose& pose:{Pose{},kSyntheticPose})for(const auto& [h0,gy]:heights){
        const ex::SurfacePlane e1{h0,-0.04,gy},e2{h0,-0.01,gy};
        const auto d1=CaptureLevelOf(capture,pose,e1),d2=CaptureLevelOf(capture,pose,e2);
        CHECK(d1.level==ex::GeometryLevel::g2 && d2.level==ex::GeometryLevel::g2);
        const auto on_capture=SpreadOf(ruler,d1.mapping,d2.mapping);
        const auto on_live=SpreadOf(ruler,ex::RegisteredMapping{pose,LiveAppliedSurfaceOf(run.inputs,e1),std::nullopt},
            ex::RegisteredMapping{pose,LiveAppliedSurfaceOf(run.inputs,e2),std::nullopt});
        std::cout<<std::setprecision(6)<<"    pose "<<(pose.IsZero()?"zero":"synthetic")<<", h0 "<<h0<<", gy "<<gy<<": capture stretch "<<on_capture.stretch_mm
            <<" mm ("<<on_capture.stretch_mm/pitch<<" px at 48 dpi), seam "<<on_capture.seam_mm<<" mm; live stretch "<<on_live.stretch_mm<<" mm ("
            <<on_live.stretch_mm/pitch<<" px at 48 dpi), seam "<<on_live.seam_mm<<" mm; rows "<<on_capture.rows<<'\n';
        CHECK(on_capture.rows==ruler.raster.height_pixels && on_live.rows==ruler.raster.height_pixels);
        CHECK(on_capture.stretch_mm<=kStretchLineMm);
        CHECK(on_live.stretch_mm<=kStretchLineMm);
    }
}

// ---- T26 (c): C draws the mapping that the JPEG's maker draws ------------------------------------------------------------------------------
void LiveDrawsTheJpegMapping(){
    std::cout<<"C draws the JPEG's mapping\n";
    const auto rig=AgreementRig();
    const LiveSide live(rig,false);
    const auto run=InputsOnly(live);
    const auto& capture=*Tilted().capture;
    const ex::SurfacePlane estimated{-40,-0.035,0.009};
    const auto d=CaptureLevelOf(capture,kSyntheticPose,estimated);
    CHECK(d.level==ex::GeometryLevel::g2);
    const ex::RegisteredMapping jpeg_mapping=d.mapping;
    const ex::RegisteredMapping live_mapping{kSyntheticPose,LiveAppliedSurfaceOf(run.inputs,estimated),std::nullopt};
    const auto parameters=rig.Parameters();
    const cr::PoseModel model(parameters.camera_b);
    const auto jpeg=ex::RegisteredDocumentOutputToCamera(rig.raster,parameters.camera_a,parameters.camera_b,model,jpeg_mapping,live.seam.column);
    // (c1) At the capture's scale, the live context's mapping is the maker's, bit for bit.
    {
        const auto grid=MakeFixedPreviewGrid(rig.raster,1.0);
        const LiveRegistrationContext context(parameters,rig.raster,live.seam.column,grid,
            NominalLiveViewMap({ps::kRawWidth,ps::kRawHeight},{ps::kRawWidth,ps::kRawHeight}),ps::kRawWidth,ps::kRawHeight,false,
            ex::RegisteredMapping{Pose{},{},std::nullopt});
        const auto mine=LiveViewRegisteredOutputToCamera(context,live_mapping);
        bool same=true;int n=0;
        for(std::uint32_t y=0;y<grid.height;y+=7)for(std::uint32_t x=0;x<grid.width;x+=5){
            render::Point a{},b{};
            const bool oa=mine({double(x),double(y)},a),ob=jpeg({double(x),double(y)},b);
            same=same && oa==ob && (!oa || SamePoint(a,b));++n;
        }
        std::cout<<"    capture scale: "<<n<<" points\n";
        CHECK(same && n>1000);
    }
    // (c2) At the live view's scale, C's pixel is the maker's output at the same drawing point, scaled (both mounts).
    for(const bool turned:{false,true}){
        const LiveSide view(rig,turned);
        const auto& plan=*view.plan;
        const auto mine=LiveViewRegisteredOutputToCamera(*plan.live,live_mapping);
        const double s=plan.scale_x,pitch_jpeg=25.4/rig.raster.dpi,pitch_live=pitch_jpeg/s;
        const double left_mm=rig.raster.region_um.left/1000.0,top_mm=rig.raster.region_um.top/1000.0;
        double worst=0;int n=0;
        for(std::uint32_t y=0;y<plan.output_height;y+=3)for(std::uint32_t x=0;x<plan.output_width;x+=3){
            const render::Point drawing{left_mm+(x+.5)*pitch_live,top_mm+(y+.5)*pitch_live};
            const render::Point at{(drawing.x-left_mm)/pitch_jpeg-.5,(drawing.y-top_mm)/pitch_jpeg-.5};
            render::Point raw{},seen{};
            if(!jpeg(at,raw) || !mine({double(x),double(y)},seen))continue;
            render::Point want{raw.x*s,raw.y*plan.scale_y};
            if(turned)want={(plan.view_width-1.0)-want.x,(plan.view_height-1.0)-want.y};
            worst=std::max(worst,std::hypot(want.x-seen.x,want.y-seen.y));++n;
        }
        std::cout<<std::setprecision(6)<<"    live scale, "<<(turned?"turned":"normal")<<": "<<n<<" points, largest difference "<<worst<<" live px\n";
        CHECK(n>100 && worst<kLiveConventionLinePx);
    }
    // (c2, with S) The same with the made-up S of each camera (A's and B's differ in every number, and the offsets are not 0): C's pixel for camera B (the registered
    // mapping) and for camera A (the baked table) is the lens's raw pixel put through that camera's own S, and then, on the turned mount, flipped. The expected value
    // is written here, in the order that the mapping is defined in (S first, the flip after, in the frame of the whole live view), and does not call the product's
    // LiveViewOfRaw: a flip that comes before the offset, or an S of the other camera, shows.
    for(const bool turned:{false,true}){
        const auto maps=SyntheticMaps();
        const LiveSide view(rig,turned,maps);
        const auto& plan=*view.plan;
        const auto mine_b=LiveViewRegisteredOutputToCamera(*plan.live,live_mapping);
        const auto mine_a=TableOutputToCamera(view.context->table_a,plan.output_width,plan.output_height);
        const double pitch_jpeg=25.4/rig.raster.dpi,pitch_live=pitch_jpeg/plan.scale_x;
        const double left_mm=rig.raster.region_um.left/1000.0,top_mm=rig.raster.region_um.top/1000.0;
        const double vw=plan.view_width,vh=plan.view_height;
        const auto expected=[&](const a0::m2::experimental::StillToLiveMapping& s,render::Point raw){
            render::Point want{raw.x*s.scale_x+s.offset_x,raw.y*s.scale_y+s.offset_y};
            if(turned)want={(vw-1.0)-want.x,(vh-1.0)-want.y};
            return want;
        };
        double worst_a=0,worst_b=0;int n_a=0,n_b=0;
        for(std::uint32_t y=0;y<plan.output_height;y+=3)for(std::uint32_t x=0;x<plan.output_width;x+=3){
            const render::Point drawing{left_mm+(x+.5)*pitch_live,top_mm+(y+.5)*pitch_live};
            const render::Point at{(drawing.x-left_mm)/pitch_jpeg-.5,(drawing.y-top_mm)/pitch_jpeg-.5};
            render::Point raw_b{},seen_b{},raw_a{},seen_a{};
            if(jpeg(at,raw_b) && mine_b({double(x),double(y)},seen_b)){
                const auto want=expected(maps.camera_b,raw_b);
                worst_b=std::max(worst_b,std::hypot(want.x-seen_b.x,want.y-seen_b.y));++n_b;
            }
            if(render::TryProjectDocument(parameters.camera_a,drawing,raw_a) && mine_a({double(x),double(y)},seen_a)){
                const auto want=expected(maps.camera_a,raw_a);
                worst_a=std::max(worst_a,std::hypot(want.x-seen_a.x,want.y-seen_a.y));++n_a;
            }
        }
        std::cout<<std::setprecision(6)<<"    live scale with S, "<<(turned?"turned":"normal")<<": B "<<n_b<<" points, largest difference "<<worst_b<<" live px; A "<<n_a
            <<" points, largest difference "<<worst_a<<" live px\n";
        CHECK(n_b>100 && worst_b<kLiveConventionLinePx);
        CHECK(n_a>100 && worst_a<kLiveConventionLinePx);
    }
}

// ---- T28 (a): one estimate through the two paths gives one mapping ------------------------------------------------------------------------
void OneEstimateOneMapping(){
    std::cout<<"one estimate through the live path and the capture path\n";
    const LiveSide live(AgreementRig(),false);
    const auto run=InputsOnly(live);
    const auto& capture=*Tilted().capture;
    const std::pair<Pose,ex::SurfacePlane> estimates[]{
        {kSyntheticPose,{-40,-0.035,0.009}},{Pose{},{-40,0.035,-0.009}},{kSyntheticPose,{6,0.0,0.009}},{kSyntheticPose,{6,-0.0,0.009}}};
    for(const auto& [pose,estimated]:estimates){
        const auto d=CaptureLevelOf(capture,pose,estimated);
        CHECK(d.level==ex::GeometryLevel::g2);
        const ex::RegisteredMapping on_live{pose,LiveAppliedSurfaceOf(run.inputs,estimated),std::nullopt};
        const double gap=WholeGapMm(*live.context,on_live,d.mapping);
        std::cout<<std::setprecision(6)<<"    estimate "<<estimated.h0_mm<<' '<<estimated.slope_x<<' '<<estimated.slope_y<<": largest gap "<<gap<<" mm over "
            <<live.context->raster.width_pixels<<" x "<<live.context->raster.height_pixels<<'\n';
        CHECK(gap<=kWiringLineMm);
    }
}

// ---- T28 (b0)(b1)(b2): the live estimator and the capture's estimator on one scene ----------------------------------------------------------
std::string Join(const std::vector<std::string>& codes){std::string s;for(const auto& c:codes)s+=(s.empty()?"":",")+c;return s.empty()?"none":s;}
// How far a mapping is from the truth along the seam column (drawing mm, every fourth row of the condition's raster): where it puts B's
// drawing point minus where that point has to be for B to show the paper point that A shows there (SeamErrorOf of the estimator's tests,
// measured on the condition's raster). Printed only.
double TruthSeamErrorMm(const LiveRegistrationContext& c,const ps::SceneModel& model,const ex::RegisteredMapping& mapping){
    const auto h=RulerOf(c,mapping);
    double worst=0;
    for(std::uint32_t y=0;y<c.raster.height_pixels;y+=4){
        const auto document=DrawingPoint(c.raster,c.seam_column,y);
        render::Point raw_a{},raw_b{},wanted{},placed{};
        if(!render::TryProjectDocument(model.rig.camera_a,document,raw_a) || !ps::InsideFrame(raw_a))continue;
        const auto surface=ps::SolveSurface(model.spec.field,model.geometry_a,document);
        if(!render::TryProjectDocument(model.camera_b_true,ps::TablePointOfSurface(model.geometry_b_true,surface),raw_b) || !ps::InsideFrame(raw_b))continue;
        if(!model.b_calibrated_to_table(raw_b.x,raw_b.y,wanted) || !render::TryTransform(h,document,placed))continue;
        worst=std::max(worst,std::hypot(wanted.x-placed.x,wanted.y-placed.y));
    }
    return worst;
}
void PrintDifferences(const LiveEstimateOutcome& o,const ex::CaptureRegistration& c){
    const auto& p=o.pose;const auto& q=c.registration.pose;
    std::cout<<"    pose live - capture: "<<p.rx_deg-q.rx_deg<<' '<<p.ry_deg-q.ry_deg<<' '<<p.rz_deg-q.rz_deg<<' '<<p.tx_mm-q.tx_mm<<' '<<p.ty_mm-q.ty_mm<<' '
        <<p.tz_percent-q.tz_percent<<"; estimated plane "<<o.estimated_surface.h0_mm-c.surface.plane.h0_mm<<' '<<o.estimated_surface.slope_x-c.surface.plane.slope_x<<' '
        <<o.estimated_surface.slope_y-c.surface.plane.slope_y<<"; applied plane "<<o.surface.h0_mm-c.level.mapping.surface.h0_mm<<' '
        <<o.surface.slope_x-c.level.mapping.surface.slope_x<<' '<<o.surface.slope_y-c.level.mapping.surface.slope_y<<'\n';
}
// The two estimates of one scene, each on its own frames: the live outcome's mapping against the capture level's (without layer 2, which C
// does not draw), at the seam column and the last column on every row of the condition's raster.
void CompareEstimators(const std::string& label,const LiveSide& live,const LiveRun& run,const ps::SceneModel& live_model,const CaptureSide& capture,
    const ps::SceneModel& capture_model){
    const auto& o=run.outcome;
    const auto& c=capture.Capture();
    const bool capture_estimated=c.level.level==ex::GeometryLevel::g1 || c.level.level==ex::GeometryLevel::g2;
    std::cout<<std::setprecision(6)<<"  "<<label<<": live usable "<<o.usable<<" (reasons "<<Join(o.reasons)<<"), capture level "<<ex::GeometryLevelCode(c.level.level)<<'\n';
    Check(o.usable && capture_estimated,label+": both paths estimated the scene",__LINE__);
    if(!o.usable || !capture_estimated)return;
    const ex::RegisteredMapping on_live{o.pose,o.surface,std::nullopt},on_capture{c.level.mapping.pose,c.level.mapping.surface,std::nullopt};
    const auto& ruler=*live.context;
    const double pitch=PitchMm(ruler.raster);
    const auto s=SpreadOf(ruler,on_live,on_capture);
    std::cout<<"    largest |delta|: seam column "<<s.seam_mm<<" mm ("<<s.seam_mm/pitch<<" px at 48 dpi), last column "<<s.last_mm<<" mm ("<<s.last_mm/pitch
        <<" px at 48 dpi); line "<<kStretchLineMm<<" mm, 0.8 px at 48 dpi is "<<0.8*pitch<<" mm; rows "<<s.rows<<'\n';
    PrintDifferences(o,c);
    std::cout<<"    truth along the seam: live "<<TruthSeamErrorMm(ruler,live_model,on_live)<<" mm, capture "<<TruthSeamErrorMm(ruler,capture_model,on_capture)<<" mm\n";
    Check(s.seam_mm<=kStretchLineMm && s.last_mm<=kStretchLineMm,label+": the two estimates' mappings agree within the line",__LINE__);
}
// (b0) The tilted sheet, estimated by the live view (half size, both mounts) and by the capture (raw size).
void TwoEstimatorsOneScene(){
    std::cout<<"the live estimator and the capture's estimator on one scene\n";
    const auto& s=Tilted();
    CompareEstimators("tilted sheet, normal mount",s.live,s.live_run,*s.paper.model,*s.capture,*s.paper.model);
    const LiveSide turned(s.rig,true);
    const auto run=RunLive(turned,LiveFrame(s.paper.raw_a,23,true),LiveFrame(s.paper.raw_b,24,true),true);
    CompareEstimators("tilted sheet, turned mount",turned,run,*s.paper.model,*s.capture,*s.paper.model);
}
// (b1)(b2) A flat paper and B at a mixed pose, drawn twice with the paper's content moved by shift_mm along x between the two (X and Y,
// noise of other seeds): X through the live view and Y through the capture, and the other way round.
const Pose kMixedPose{0.2,0.1,-0.6,3.0,-2.0,0.4};
void ShiftedContent(double shift_mm,std::uint64_t seed){
    const auto rig=AgreementRig();
    const auto seam=ps::PlaceSeam(rig);
    const auto x=Draw(rig,seam,ps::HeightField{},kMixedPose,0),y=Draw(rig,seam,ps::HeightField{},kMixedPose,shift_mm);
    const LiveSide live(rig,false);
    const auto live_x=RunLive(live,LiveFrame(x.raw_a,seed,false),LiveFrame(x.raw_b,seed+1,false),true);
    const auto live_y=RunLive(live,LiveFrame(y.raw_a,seed+2,false),LiveFrame(y.raw_b,seed+3,false),true);
    const CaptureSide capture_x(rig,seam.column,CaptureFrame(x.raw_a,seed+4),CaptureFrame(x.raw_b,seed+5));
    const CaptureSide capture_y(rig,seam.column,CaptureFrame(y.raw_a,seed+6),CaptureFrame(y.raw_b,seed+7));
    const std::string moved="content moved "+std::to_string(shift_mm)+" mm";
    CompareEstimators(moved+", live X and capture Y",live,live_x,*x.model,capture_y,*y.model);
    CompareEstimators(moved+", live Y and capture X",live,live_y,*y.model,capture_x,*x.model);
}
void ShiftedContentHalfMillimetre(){std::cout<<"the two estimators on content moved by 0.5 mm\n";ShiftedContent(0.5,300);}
void ShiftedContentFiveMillimetres(){std::cout<<"the two estimators on content moved by 5 mm\n";ShiftedContent(5.0,400);}

// ---- T2-min: S of the live view (#309) -----------------------------------------------------------------------------------------------------
// The live frame of S: the content that is at raw index r of the full-size frame is at live index s*r+o, so live pixel j shows the raw
// frame around (j-o)/s. It is made here by a tent kernel of the width of one live pixel in raw pixels (the area of a live pixel, without
// the half-pixel shift that the S convention does not have), per axis, with the raw indices clamped at the edge. This is not the product's
// mapping (no lens, no LiveViewOfRaw, no table): it is the definition of S written out as an image operation. With the nominal S at half
// size it is the (1 2 1)/4 reduction of Reduce above, byte for byte (checked below).
struct Taps {std::vector<std::vector<std::pair<int,double>>> at;};
Taps TapsOf(unsigned live_size,unsigned raw_size,double scale,double offset){
    Taps taps;
    taps.at.resize(live_size);
    const double radius=1.0/scale;
    for(unsigned j=0;j<live_size;++j){
        const double centre=(static_cast<double>(j)-offset)/scale;
        double sum=0;
        std::vector<std::pair<int,double>> row;
        for(int i=static_cast<int>(std::floor(centre-radius))+1;i<=static_cast<int>(std::ceil(centre+radius))-1;++i){
            const double weight=1.0-std::abs(static_cast<double>(i)-centre)/radius;
            if(weight<=0)continue;
            row.emplace_back(std::clamp(i,0,static_cast<int>(raw_size)-1),weight);sum+=weight;
        }
        for(auto& tap:row)tap.second/=sum;
        taps.at[j]=std::move(row);
    }
    return taps;
}
render::BgrImage ReduceWithS(const render::BgrImage& raw,const a0::m2::experimental::StillToLiveMapping& map){
    const auto columns=TapsOf(map.live.width,raw.width,map.scale_x,map.offset_x),rows=TapsOf(map.live.height,raw.height,map.scale_y,map.offset_y);
    render::BgrImage out{map.live.width,map.live.height,std::vector<std::uint8_t>(static_cast<size_t>(map.live.width)*map.live.height*3)};
    for(unsigned k=0;k<out.height;++k)for(unsigned j=0;j<out.width;++j)for(int c=0;c<3;++c){
        double sum=0;
        for(const auto& [y,wy]:rows.at[k])for(const auto& [x,wx]:columns.at[j])sum+=wy*wx*raw.bgr[(static_cast<size_t>(y)*raw.width+x)*3+c];
        out.bgr[(static_cast<size_t>(k)*out.width+j)*3+c]=static_cast<std::uint8_t>(std::clamp(static_cast<long>(std::floor(sum+0.5)),0L,255L));
    }
    return out;
}

// One frame pair for a plan with S: the reduction with S of each camera, then the noise of the other frames.
struct SFrames {render::BgrImage a,b;};
SFrames FramesOfS(const Paper& paper,const LiveViewMaps& maps,std::uint64_t seed){
    SFrames frames{ReduceWithS(paper.raw_a,maps.camera_a),ReduceWithS(paper.raw_b,maps.camera_b)};
    AddNoise(frames.a,seed,kNoiseSigma);AddNoise(frames.b,seed+1,kNoiseSigma);
    return frames;
}

// How far the live outcome's mapping is from the capture's level (the spread of CompareEstimators, without a verdict).
struct Gap {bool both_estimated{};double seam_mm{},last_mm{};};
Gap GapToCapture(const LiveSide& live,const LiveRun& run,const CaptureSide& capture){
    const auto& o=run.outcome;
    const auto& c=capture.Capture();
    Gap gap;
    gap.both_estimated=o.usable && (c.level.level==ex::GeometryLevel::g1 || c.level.level==ex::GeometryLevel::g2);
    if(!gap.both_estimated)return gap;
    const auto s=SpreadOf(*live.context,ex::RegisteredMapping{o.pose,o.surface,std::nullopt},ex::RegisteredMapping{c.level.mapping.pose,c.level.mapping.surface,std::nullopt});
    gap.seam_mm=s.seam_mm;gap.last_mm=s.last_mm;
    return gap;
}

void LiveFramesWithS(){
    std::cout<<"live frames with an S that is not the nominal one (T2-min)\n";
    const auto& tilted=Tilted();
    const auto maps=SyntheticMaps(),nominal=NominalMaps();
    // The reduction is the definition of S: at the nominal S it is the reduction of the other tests, byte for byte, and with the synthetic S
    // it differs from it (so the frames below do carry S).
    CHECK(ReduceWithS(tilted.paper.raw_a,nominal.camera_a).bgr==Reduce(tilted.paper.raw_a).bgr);
    CHECK(ReduceWithS(tilted.paper.raw_b,nominal.camera_b).bgr==Reduce(tilted.paper.raw_b).bgr);
    CHECK(ReduceWithS(tilted.paper.raw_a,maps.camera_a).bgr!=Reduce(tilted.paper.raw_a).bgr);
    CHECK(ReduceWithS(tilted.paper.raw_b,maps.camera_b).bgr!=ReduceWithS(tilted.paper.raw_b,maps.camera_a).bgr);
    CHECK(maps.camera_a.scale_x!=maps.camera_b.scale_x && maps.camera_a.offset_x!=maps.camera_b.offset_x && maps.camera_a.scale_x!=nominal.camera_a.scale_x);
    const auto frames=FramesOfS(tilted.paper,maps,61);
    const LiveSide with_s(tilted.rig,false,maps),without_s(tilted.rig,false,nominal);
    CHECK(with_s.plan->view_maps.source==LiveViewMapSource::measured && without_s.plan->view_maps.source==LiveViewMapSource::nominal);
    const auto run_s=RunLive(with_s,frames.a,frames.b,true);
    const auto run_nominal=RunLive(without_s,frames.a,frames.b,true);
    // With the plan that has S, the live estimate and the capture's agree within the line, as they do for frames of the nominal S.
    CompareEstimators("tilted sheet, frames and plan of S",with_s,run_s,*tilted.paper.model,*tilted.capture,*tilted.paper.model);
    // Control: the same frames through a plan that assumes the nominal S are not the nominal frames, and the estimate leaves the line (or is
    // not usable): the test is sensitive to S.
    const auto good=GapToCapture(with_s,run_s,*tilted.capture),bad=GapToCapture(without_s,run_nominal,*tilted.capture);
    std::cout<<std::setprecision(6)<<"    plan with S: seam "<<good.seam_mm<<" mm, last column "<<good.last_mm<<" mm; plan with the nominal S: "
        <<(bad.both_estimated?"seam "+std::to_string(bad.seam_mm)+" mm, last column "+std::to_string(bad.last_mm)+" mm":std::string("no usable estimate"))
        <<"; line "<<kStretchLineMm<<" mm\n";
    CHECK(good.both_estimated && good.seam_mm<=kStretchLineMm && good.last_mm<=kStretchLineMm);
    CHECK(!bad.both_estimated || bad.seam_mm>kStretchLineMm || bad.last_mm>kStretchLineMm);
}

// ---- T26 (f): the rule against the values of an independent implementation ----------------------------------------------------------------
namespace pj=a0::common::protocol_json;
struct FixtureFailure {
    [[noreturn]] static void Fail(std::string_view code,std::string_view detail){
        throw std::invalid_argument("fixture: "+std::string(code)+": "+std::string(detail));
    }
};
const pj::JsonValue& Field(const pj::JsonValue& object,std::string_view name,pj::JsonKind kind){return pj::RequireFieldWith<FixtureFailure>(object,name,kind);}
// The reader keeps a number's lexeme; it is read here by std::strtod, the whole lexeme and nothing else, to a finite double.
double NumberOf(const pj::JsonValue& value){
    if(value.kind!=pj::JsonKind::number)throw std::invalid_argument("fixture: a number is expected");
    char* end=nullptr;
    errno=0;
    const double number=std::strtod(value.string.c_str(),&end);
    if(end!=value.string.c_str()+value.string.size() || errno==ERANGE || !std::isfinite(number))throw std::invalid_argument("fixture: a number is not read whole");
    return number;
}
double NumberField(const pj::JsonValue& object,std::string_view name){return NumberOf(Field(object,name,pj::JsonKind::number));}
std::vector<double> Numbers(const pj::JsonValue& array,std::size_t count){
    if(array.kind!=pj::JsonKind::array || array.array.size()!=count)throw std::invalid_argument("fixture: an array of numbers has another length");
    std::vector<double> numbers;
    for(const auto& v:array.array)numbers.push_back(NumberOf(v));
    return numbers;
}
// A whole number field (the raster's edges in micrometres, its size, a column or a row).
std::int64_t WholeField(const pj::JsonValue& object,std::string_view name){
    const double v=NumberField(object,name);
    if(v!=std::floor(v) || std::abs(v)>4294967295.0)throw std::invalid_argument("fixture: a whole number is expected");
    return static_cast<std::int64_t>(v);
}
std::uint32_t Unsigned(std::int64_t v){if(v<0)throw std::invalid_argument("fixture: a count is negative");return static_cast<std::uint32_t>(v);}
// A camera of the fixture: its intrinsics and document-to-image matrix, no lens distortion (the fixture has none).
render::CameraProjection CameraOf(const pj::JsonValue& camera){
    const auto& i=Field(camera,"intrinsics",pj::JsonKind::object);
    const auto& rows=Field(camera,"documentToImage",pj::JsonKind::array);
    if(rows.array.size()!=3)throw std::invalid_argument("fixture: documentToImage has another number of rows");
    render::Matrix3 h{};
    for(std::size_t r=0;r<3;++r){const auto row=Numbers(rows.array[r],3);for(std::size_t c=0;c<3;++c)h[3*r+c]=row[c];}
    return render::CameraProjection(render::CameraIntrinsics(NumberField(i,"fxPixels"),NumberField(i,"fyPixels"),NumberField(i,"cxPixels"),NumberField(i,"cyPixels")),
        render::LensDistortion{0,0,0,0,0},h);
}
std::string ReadFixture(const std::string& path){
    std::ifstream in(path,std::ios::binary);
    if(!in)throw std::runtime_error("fixture: the file cannot be opened");
    return std::string(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());
}

// What the product makes of one rig of the fixture: camera A's centre, the plane origin, and B's model.
struct FixtureRig {
    double left_mm{},top_mm{},pitch_mm{};
    cr::CameraCentre centre;
    render::Point origin{};
    std::shared_ptr<const cr::PoseModel> model_b;
};
struct FixtureTotals {
    int cases{},refused{},points{};
    double centre_mm{},origin_mm{},h0_mm{},point_mm{},lambda{},slope_y{};
};
// (f2) and (f3) for one case: the applied plane, and the drawing point that the registered mapping gives each listed sample.
void CheckFixtureCase(const pj::JsonValue& item,const FixtureRig& rig,FixtureTotals& totals){
    const auto p=Numbers(Field(item,"pose",pj::JsonKind::array),6);
    const Pose pose{p[0],p[1],p[2],p[3],p[4],p[5]};
    const auto e=Numbers(Field(item,"estimated",pj::JsonKind::array),3);
    const ex::SurfacePlane estimated{e[0],e[1],e[2]};
    ++totals.cases;
    if(Field(item,"refused",pj::JsonKind::boolean).boolean){
        ++totals.refused;
        bool refused=false;
        try{(void)cr::SurfaceAppliedAcrossWidth(estimated,rig.centre,rig.origin);}catch(const std::invalid_argument&){refused=true;}
        CHECK(refused);
        CHECK(!item.object.count("applied") && !item.object.count("points"));
        return;
    }
    const auto applied=cr::SurfaceAppliedAcrossWidth(estimated,rig.centre,rig.origin);
    const auto a=Numbers(Field(item,"applied",pj::JsonKind::array),3);
    const double h0_gap=std::abs(applied.h0_mm-a[0]);
    totals.h0_mm=std::max(totals.h0_mm,h0_gap);
    const double slope_y_gap=std::abs(applied.slope_y-a[2]);
    totals.slope_y=std::max(totals.slope_y,slope_y_gap);
    CHECK(h0_gap<=kIndependentLineMm && slope_y_gap<=kIndependentLineMm && BitsOf(applied.slope_x)==BitsOf(0.0));
    const auto h=cr::RegisteredHomography(*rig.model_b,rig.centre,rig.origin,pose,applied);
    double worst=0;int n=0;
    for(const auto& point:Field(item,"points",pj::JsonKind::array).array){
        const double column=static_cast<double>(Unsigned(WholeField(point,"column"))),row=static_cast<double>(Unsigned(WholeField(point,"row")));
        const auto mm=Numbers(Field(point,"mm",pj::JsonKind::array),2);
        const auto placed=Moved(h,render::Point{rig.left_mm+(column+0.5)*rig.pitch_mm,rig.top_mm+(row+0.5)*rig.pitch_mm});
        worst=std::max(worst,std::hypot(placed.x-mm[0],placed.y-mm[1]));++n;
    }
    totals.point_mm=std::max(totals.point_mm,worst);totals.points+=n;
    CHECK(n>0 && worst<=kIndependentLineMm);
}
// (f1) for one rig, then its cases.
void CheckFixtureRig(const pj::JsonValue& item,FixtureTotals& totals){
    const auto& r=Field(item,"raster",pj::JsonKind::object);
    const std::int64_t left=WholeField(r,"leftUm"),top=WholeField(r,"topUm"),right=WholeField(r,"rightUm"),bottom=WholeField(r,"bottomUm");
    const auto dpi=Unsigned(WholeField(r,"dpi"));
    const render::OutputRaster raster(render::DocumentRegionUm(left,top,right,bottom),dpi,Unsigned(WholeField(r,"widthPx")),Unsigned(WholeField(r,"heightPx")));
    const auto seam=Unsigned(WholeField(item,"seamColumn"));
    FixtureRig rig;
    rig.left_mm=static_cast<double>(left)/1000.0;rig.top_mm=static_cast<double>(top)/1000.0;rig.pitch_mm=25.4/dpi;
    rig.centre=cr::PoseModel(CameraOf(Field(item,"cameraA",pj::JsonKind::object))).Centre({});
    rig.origin=cr::SurfaceOriginMm(raster,seam);
    rig.model_b=std::make_shared<const cr::PoseModel>(CameraOf(Field(item,"cameraB",pj::JsonKind::object)));
    const auto c=Numbers(Field(item,"centreA",pj::JsonKind::array),3);
    const auto o=Numbers(Field(item,"originMm",pj::JsonKind::array),2);
    const double centre_gap=std::max({std::abs(rig.centre.x_mm-c[0]),std::abs(rig.centre.y_mm-c[1]),std::abs(rig.centre.height_mm-c[2])});
    const double origin_gap=std::max(std::abs(rig.origin.x-o[0]),std::abs(rig.origin.y-o[1]));
    totals.centre_mm=std::max(totals.centre_mm,centre_gap);totals.origin_mm=std::max(totals.origin_mm,origin_gap);
    CHECK(centre_gap<=kIndependentLineMm && origin_gap<=kIndependentLineMm);
    // lambda has no unit; it is held to the same bound as the lengths.
    const double lambda_gap=std::abs(cr::SeamLineLambda(rig.centre,rig.origin)-NumberField(item,"lambda"));
    totals.lambda=std::max(totals.lambda,lambda_gap);
    CHECK(lambda_gap<=kIndependentLineMm);
    for(const auto& one:Field(item,"cases",pj::JsonKind::array).array)CheckFixtureCase(one,rig,totals);
}
void AgreesWithAnIndependentImplementation(const char* folder){
    std::cout<<"the rule against the values of an independent implementation\n";
    // The reader keeps the sign of a zero and an exponent, and the number is std::strtod's.
    {
        const auto tree=pj::BasicJsonParser<FixtureFailure>("[-0.0,-2.489965219686127e-06,0.035]").Parse();
        CHECK(tree.array.size()==3 && tree.array[0].string=="-0.0" && std::signbit(NumberOf(tree.array[0])) && NumberOf(tree.array[0])==0);
        CHECK(tree.array.size()==3 && BitsOf(NumberOf(tree.array[1]))==BitsOf(std::strtod("-2.489965219686127e-06",nullptr)) &&
            BitsOf(NumberOf(tree.array[2]))==BitsOf(0.035));
    }
    const auto text=ReadFixture(std::string(folder)+"/surface-applied-agreement.json");
    const auto root=pj::BasicJsonParser<FixtureFailure>(text).Parse();
    CHECK(Field(root,"kind",pj::JsonKind::string).string=="surface-applied-agreement");
    FixtureTotals totals;
    const auto& rigs=Field(root,"rigs",pj::JsonKind::array).array;
    for(const auto& rig:rigs)CheckFixtureRig(rig,totals);
    std::cout<<std::setprecision(6)<<"    "<<rigs.size()<<" rigs, "<<totals.cases<<" cases ("<<totals.refused<<" refused), "<<totals.points<<" points; largest differences: centre "
        <<totals.centre_mm<<" mm, origin "<<totals.origin_mm<<" mm, applied h0 "<<totals.h0_mm<<" mm, point "<<totals.point_mm<<" mm, lambda "
        <<totals.lambda<<", applied slope along the height "<<totals.slope_y<<'\n';
    CHECK(!rigs.empty() && totals.cases>totals.refused && totals.refused>0 && totals.points>0);
}

// ---- A position corrected from the photos (#437): the live table, the position the next capture is given, and its mapping --------------------
// Design 11.32.1 and invariant 26 of 11.32.3: when a capture corrects the position from its photos, the live view takes the corrected mapping H,
// draws it in the session that the window starts right after the shot, and only then makes it P (source after-capture, serial s+1); the next
// pair capture is given that P. The window hands the record's level and mapping to the runtime as they are, so this is written on the runtime
// and the capture path, with the products' own functions and no window:
//  - H is made by the capture path (PrepareCaptureRegistration, MeasureCaptureRegistrationGate, ApplyPhotoCorrection) on the frames of the tilted
//    sheet, given the position P that the live runtime placed and handed out (P is the estimate's mapping moved across the seam by a made-up
//    distance). When the capture path does not correct on this rig, H is the G2 mapping the capture chose without layer 2 (the estimate's hit),
//    and the line printed says so;
//  - the runtime that handed P out takes H (ApplyCapture at the level photo-corrected, with the serial s it handed out), and the runtime of the
//    next session of the same condition, made from its machine as the window carries it, draws H with no estimate;
//  - the table it bakes for camera B, on a plan at the capture's scale (C's grid is the condition's raster), is the JPEG maker's mapping of H
//    bit for bit, and so are the pairs the capture path drew its JPEGs with;
//  - the next capture is given what the runtime hands out and makes its JPEG with H, bit for bit, at a seam difference of 0;
//  - the live log's position and the next capture's record of its position read the same, and read back to H's numbers.
// The expected values come from the capture's records, the design and memcmp, not from what the runtime says of itself.

// The made-up numbers of this scene (not product values): the condition's SHA-256, the photo correction's lower limit of the seam difference
// (output px), and how far P is moved across the seam from the estimate's mapping (mm, B's frame).
const std::string kAgreementSha(64,'a');
constexpr double kMadeUpLowerLimitPx=2.5;
constexpr double kMadeUpOffsetMm=4.0;

// The nine numbers of a position compared as bytes (memcmp): -0 and +0 differ here.
bool NineBits(const ex::RegisteredMapping& a,const ex::RegisteredMapping& b){
    const double x[9]{a.pose.rx_deg,a.pose.ry_deg,a.pose.rz_deg,a.pose.tx_mm,a.pose.ty_mm,a.pose.tz_percent,a.surface.h0_mm,a.surface.slope_x,a.surface.slope_y};
    const double y[9]{b.pose.rx_deg,b.pose.ry_deg,b.pose.rz_deg,b.pose.tx_mm,b.pose.ty_mm,b.pose.tz_percent,b.surface.h0_mm,b.surface.slope_x,b.surface.slope_y};
    return std::memcmp(x,y,sizeof x)==0;
}
// The nine numbers of a log line (`rx_deg=` to `slope_y=`, each after a space, in this order) read back with std::strtod, the whole number and
// nothing else. Written here from the keys, not with the product's formatter.
std::optional<std::array<double,9>> NineOfLine(const std::string& line){
    static constexpr const char* keys[9]{" rx_deg="," ry_deg="," rz_deg="," tx_mm="," ty_mm="," tz_percent="," h0_mm="," slope_x="," slope_y="};
    std::array<double,9> out{};
    size_t from=0;
    for(size_t i=0;i<9;++i){
        const std::string key(keys[i]);
        const size_t at=line.find(key,from);
        if(at==std::string::npos)return std::nullopt;
        const char* begin=line.c_str()+at+key.size();
        char* end=nullptr;
        errno=0;
        out[i]=std::strtod(begin,&end);
        if(end==begin || errno==ERANGE || (*end!=' ' && *end!='\0'))return std::nullopt;
        from=static_cast<size_t>(end-line.c_str());
    }
    return out;
}
// The numbers read back equal the position's (by value: the log writes no negative zero).
bool SameValues(const std::array<double,9>& v,const ex::RegisteredMapping& m){
    return v[0]==m.pose.rx_deg && v[1]==m.pose.ry_deg && v[2]==m.pose.rz_deg && v[3]==m.pose.tx_mm && v[4]==m.pose.ty_mm && v[5]==m.pose.tz_percent &&
        v[6]==m.surface.h0_mm && v[7]==m.surface.slope_x && v[8]==m.surface.slope_y;
}
size_t LinesStartingWith(const std::vector<std::string>& log,const std::string& prefix){
    size_t n=0;
    for(const auto& line:log)if(line.rfind(prefix,0)==0)++n;
    return n;
}
std::optional<std::string> FirstLineStartingWith(const std::vector<std::string>& log,const std::string& prefix){
    for(const auto& line:log)if(line.rfind(prefix,0)==0)return line;
    return std::nullopt;
}

// Two mappings on every pixel of a grid: both place the pixel or neither does, and where they do, at the same point to the bit.
struct GridAgreement {bool same{true};std::uint64_t points{},placed{};};
GridAgreement AgreeOnGrid(const render::OutputToCamera& one,const render::OutputToCamera& other,std::uint32_t width,std::uint32_t height){
    GridAgreement g;
    for(std::uint32_t y=0;y<height;++y)for(std::uint32_t x=0;x<width;++x){
        render::Point a{},b{};
        const bool oa=one({double(x),double(y)},a),ob=other({double(x),double(y)},b);
        g.same=g.same && oa==ob && (!oa || SamePoint(a,b));
        ++g.points;if(oa)++g.placed;
    }
    return g;
}

// A plan of the live C at the capture's own scale, built the way LiveSide builds its plan: C's grid is the condition's raster (scale 1), the
// live view is the full-size frame with the nominal S (scale 1, no offset), the mount is normal and the blend is the capture's own
// (kSeamBlendDesign), so that C's pixel (x, y) and the JPEG's pixel (x, y) are one drawing point and C's B pixel is the raw pixel itself.
struct CaptureScaleLive {
    std::shared_ptr<LiveRegistrationContext> context;
    std::shared_ptr<const FixedPreviewPlan> plan;
    CaptureScaleLive(const ps::Rig& rig,std::uint32_t seam_column){
        const auto parameters=rig.Parameters();
        const auto grid=MakeFixedPreviewGrid(rig.raster,1.0);
        const auto maps=synthetic_live_view_maps::NominalMaps({ps::kRawWidth,ps::kRawHeight},{ps::kRawWidth,ps::kRawHeight});
        const ex::RegisteredMapping fixed{Pose{},{},std::nullopt};
        context=std::make_shared<LiveRegistrationContext>(parameters,rig.raster,seam_column,grid,maps.camera_b,ps::kRawWidth,ps::kRawHeight,false,fixed);
        context->live_limits=LiveLimits();
        context->table_a=BakeOutputToCamera(LiveViewOutputToCamera(parameters.camera_a,grid,maps.camera_a,ps::kRawWidth,ps::kRawHeight,false),grid.width,grid.height);
        context->table_b=BakeOutputToCamera(LiveViewRegisteredOutputToCamera(*context,fixed),grid.width,grid.height);
        FixedPreviewPlan p;
        p.lens_aware=true;p.view_width=ps::kRawWidth;p.view_height=ps::kRawHeight;p.scale_x=p.scale_y=1.0;p.view_maps=maps;
        p.grid=grid;p.output_width=grid.width;p.output_height=grid.height;
        p.capture_seam_column=seam_column;p.scaled_seam_column=seam_column;p.view.seam_column=seam_column;
        p.settings=ex::kSeamBlendDesign;
        p.mapped=std::make_shared<const ex::MappedFixedSeamInput>(ex::MappedFixedSeamInput{grid.width,grid.height,
            TableOutputToCamera(context->table_a,grid.width,grid.height),TableOutputToCamera(context->table_b,grid.width,grid.height)});
        p.live=context;
        plan=std::make_shared<const FixedPreviewPlan>(std::move(p));
    }
};
render::BgrImage BlankRaw(){return render::BgrImage{ps::kRawWidth,ps::kRawHeight,std::vector<std::uint8_t>(static_cast<size_t>(ps::kRawWidth)*ps::kRawHeight*3,128)};}

// One live runtime of the scene's condition (base pose 0, the live estimate on, the mount normal), with its log, the frames of the plan's view
// size and an estimator that counts its calls. `answer`: the position the estimate decides; empty: the estimate is not to be called (it answers
// an outcome that cannot be used). `carried`: the machine of the session before, as the window carries it.
struct SceneRuntime {
    std::vector<std::string> log;
    int estimates{};
    LiveFrameSource frames;
    LiveEstimator estimator;
    std::unique_ptr<LiveRegistrationRuntime> runtime;
    SceneRuntime(const render::DocumentRenderParameters& profile,std::optional<LivePlacementMachine> carried,std::optional<ex::RegisteredMapping> answer){
        LiveRegistrationRuntime::Config config;
        config.live_enabled=true;config.condition_sha256=kAgreementSha;config.placement=std::move(carried);
        config.log=[this](const std::string& line){log.push_back(line);};
        frames.ready=[]{return true;};
        frames.snapshot=[](render::BgrImage& a,render::BgrImage& b){a=BlankRaw();b=BlankRaw();return true;};
        estimator=[this,answer](const LiveJob&,const render::BgrImage&,const render::BgrImage&){
            ++estimates;
            LiveEstimateOutcome outcome;
            if(answer){outcome.usable=true;outcome.pose=answer->pose;outcome.surface=answer->surface;}
            else outcome.reasons.emplace_back("not-to-be-called");
            return outcome;
        };
        runtime=std::make_unique<LiveRegistrationRuntime>(std::move(config),profile);
    }
    SceneRuntime(const SceneRuntime&)=delete;
    SceneRuntime& operator=(const SceneRuntime&)=delete;
    LivePassResult Pass(){return runtime->RunPass(frames,estimator);}
};

// What a pair capture is given, made from what the runtime hands out (the source by its code, which the live view and the capture share).
ex::ConfirmedPosition PositionOfGrant(const LivePlacementGrant& grant){
    ex::ConfirmedPosition p;
    p.mapping=ex::RegisteredMapping{grant.mapping.pose,grant.mapping.surface,std::nullopt};
    p.source=ex::ParseConfirmedPositionSource(LivePlacementSourceCode(grant.source)).value();
    p.serial=grant.serial;p.condition_sha256=grant.condition_sha256;
    return p;
}
// One capture through the capture path, kept on the heap; `estimates` is how many times it ran the pose estimate.
struct CaptureRun {
    std::unique_ptr<ex::PreparedCaptureRegistration> prepared;
    std::uint64_t estimates{};
};
CaptureRun RunCapture(const ex::CaptureRegistrationRequest& request){
    CaptureRun run;
    const auto before=ex::CaptureEstimateRunsForTest();
    run.prepared=std::make_unique<ex::PreparedCaptureRegistration>(ex::PrepareCaptureRegistration(request));
    ex::MeasureCaptureRegistrationGate(request,*run.prepared);
    ex::ApplyPhotoCorrection(request,*run.prepared);
    run.estimates=ex::CaptureEstimateRunsForTest()-before;
    return run;
}
std::string OutcomeOf(const ex::CaptureRegistration& c){return c.photo_correction?c.photo_correction->outcome:std::string("none");}

void CorrectedPositionIsDrawnAndGivenToTheNextCapture(){
    std::cout<<"a position corrected from the photos: the live table, the next position and the next capture\n";
    const auto& scene=Tilted();
    const auto& base=*scene.capture;   // the capture of the tilted sheet with no position: its frames, its request and the estimate's hit
    const auto parameters=scene.rig.Parameters();
    CHECK(base.Capture().level.estimate_hit.has_value());
    if(!base.Capture().level.estimate_hit)return;
    const auto hit=ex::RegisteredMapping{base.Capture().level.estimate_hit->pose,base.Capture().level.estimate_hit->surface,std::nullopt};
    // C's grid at scale 1 has the raster's left, top and pitch, and the whole pixels of the region (the raster may have one more column or row).
    const CaptureScaleLive live(scene.rig,base.seam);
    std::cout<<"    C's grid "<<live.plan->output_width<<" x "<<live.plan->output_height<<", raster "<<scene.rig.raster.width_pixels<<" x "<<scene.rig.raster.height_pixels<<'\n';
    CHECK(live.plan->output_width<=scene.rig.raster.width_pixels && live.plan->output_height<=scene.rig.raster.height_pixels);

    // The live view places P (its start estimate decides it) and draws it: serial s. A pair capture is given P.
    auto p=hit;p.pose.tx_mm+=kMadeUpOffsetMm;
    auto first=std::make_unique<SceneRuntime>(parameters,std::nullopt,p);
    first->runtime->PublishBase(*live.plan);
    (void)first->Pass();
    const auto placed=first->runtime->Status().placement;
    CHECK(first->estimates==1 && NineBits(placed.mapping,p) && placed.source==LivePlacementSource::auto_start && !placed.photo_corrected_wanted);
    if(!NineBits(placed.mapping,p))return;
    const std::uint64_t s=placed.serial;
    const auto begin=first->runtime->BeginCapture(first->runtime->CurrentPlan());
    CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant && begin.grant->serial==s && NineBits(begin.grant->mapping,p));
    if(!begin.grant)return;

    // (1) H. The capture of the same frames, given P, with the lower limit and a caller whose live view takes a corrected position.
    auto request=base.request;
    request.condition_sha256=kAgreementSha;request.photo_correction_minimum_difference_px=kMadeUpLowerLimitPx;request.live_takes_photo_correction=true;
    request.confirmed_position=PositionOfGrant(*begin.grant);
    const auto shot=RunCapture(request);
    const auto& c=shot.prepared->capture;
    const bool made=OutcomeOf(c)=="corrected";
    std::cout<<std::setprecision(6)<<"    the capture given P: outcome "<<OutcomeOf(c)<<", level "<<ex::GeometryLevelCode(c.level.level)<<", seam difference "
        <<(c.photo_correction && c.photo_correction->seam_difference_px?*c.photo_correction->seam_difference_px:-1.0)<<" px, first gate "
        <<(c.photo_correction && c.photo_correction->given_gate.maximum_px?*c.photo_correction->given_gate.maximum_px:-1.0)<<" px, remade gate "
        <<(c.photo_correction && c.photo_correction->remade_gate && c.photo_correction->remade_gate->maximum_px?*c.photo_correction->remade_gate->maximum_px:-1.0)<<" px\n";
    CHECK(shot.estimates==1);
    ex::RegisteredMapping h_mapping;
    if(made){
        CHECK(c.level.level==ex::GeometryLevel::photo_corrected && !c.level.mapping.parallax);
        CHECK(c.photo_correction->corrected_mapping && NineBits(*c.photo_correction->corrected_mapping,c.level.mapping) && !c.photo_correction->corrected_mapping->parallax);
        CHECK(c.confirmed_position && c.confirmed_position->serial==s && NineBits(c.confirmed_position->mapping,p));
        // The corrected mapping is the one the estimate on the originals found: the same frames give the same hit with or without a position.
        CHECK(c.level.estimate_hit && NineBits(*c.level.estimate_hit,hit) && NineBits(c.level.mapping,hit));
        h_mapping=ex::RegisteredMapping{c.level.mapping.pose,c.level.mapping.surface,std::nullopt};
        std::cout<<"    H is the mapping of the capture path's corrected capture\n";
    }else{
        h_mapping=hit;
        std::cout<<"    the capture path did not correct on this rig: H is the G2 mapping the capture chose, without layer 2\n";
    }
    // The surface of H is the estimated plane turned about the seam line (design 11.32.1, the shape of G2), made here with the live context's
    // centre of A and plane origin: the rule of the live view and the rule of the capture give one plane.
    {
        const auto& from=made?c:base.Capture();
        const ex::SurfacePlane estimated=from.surface.state==ex::SurfaceState::estimated?from.surface.plane:ex::SurfacePlane{};
        CHECK(SamePlaneBits(cr::SurfaceAppliedAcrossWidth(estimated,live.context->centre_a,live.context->origin_mm),h_mapping.surface));
    }

    // (2) The runtime that handed P out takes H at the level the record says, with the serial the capture recorded it was given.
    const std::string code(ex::GeometryLevelCode(ex::GeometryLevel::photo_corrected));
    CHECK(code==kLiveCapturePhotoCorrectedLevel);
    CHECK(first->runtime->ApplyCapture(h_mapping,code,kAgreementSha,std::nullopt,s));
    {
        const std::string prefix="C live_photo_correction taken=1 answer=accepted given_serial="+std::to_string(s)+" ";
        const auto line=FirstLineStartingWith(first->log,prefix);
        CHECK(LinesStartingWith(first->log,"C live_photo_correction taken=")==1 && line);
        if(line){
            const size_t end=line->find(" condition_sha256=");
            CHECK(end!=std::string::npos && line->substr(prefix.size(),end-prefix.size())==LivePlacementFields(h_mapping));
            CHECK(line->substr(end==std::string::npos?0:end)==" condition_sha256="+kAgreementSha+" quality_accepted=0");
            const auto numbers=NineOfLine(*line);
            CHECK(numbers && SameValues(*numbers,h_mapping));
        }
        const auto waiting=first->runtime->Status().placement;
        CHECK(waiting.photo_corrected_wanted && NineBits(*waiting.photo_corrected_wanted,h_mapping) && waiting.serial==s && NineBits(waiting.mapping,p));
    }

    // (3) The window starts Live again: the runtime of the next session of the same condition is made from the machine, and its first pass bakes H
    // with no estimate.
    auto carried=first->runtime->PlacementMachine();
    first.reset();
    auto next=std::make_unique<SceneRuntime>(parameters,std::move(carried),std::nullopt);
    next->runtime->PublishBase(*live.plan);
    const auto pass=next->Pass();
    CHECK(!pass.job_ran && pass.rebaked && !pass.rebake_failed && next->estimates==0);
    const auto drawn=next->runtime->CurrentPlan();
    CHECK(drawn && drawn->live && NineBits(drawn->live->baked,h_mapping));
    const auto now=next->runtime->Status().placement;
    CHECK(NineBits(now.mapping,h_mapping) && now.source==LivePlacementSource::after_capture && now.serial==s+1);
    CHECK(!now.photo_corrected_wanted && !now.photo_corrected_not_drawn && LinesStartingWith(next->log,"C live_photo_correction_dropped")==0);
    if(!drawn || !drawn->live || !drawn->mapped)return;

    // (4) The table baked for B is the JPEG maker's mapping of H, bit for bit, on every pixel of C's grid at the capture's scale; and so are the
    // pair that the corrected capture drew its JPEG with (when the capture path corrected) and the pair the next capture draws with (below).
    const cr::PoseModel model(parameters.camera_b);
    const auto maker=ex::RegisteredDocumentOutputToCamera(scene.rig.raster,parameters.camera_a,parameters.camera_b,model,h_mapping,base.seam);
    const auto table=TableOutputToCamera(drawn->live->table_b,drawn->output_width,drawn->output_height);
    {
        const auto g=AgreeOnGrid(table,maker,drawn->output_width,drawn->output_height);
        const auto in_use=AgreeOnGrid(drawn->mapped->camera_b,maker,drawn->output_width,drawn->output_height);
        std::cout<<"    baked table of B against the maker of H: "<<g.points<<" pixels, "<<g.placed<<" placed\n";
        CHECK(g.same && g.points==std::uint64_t{drawn->output_width}*drawn->output_height && g.placed>0);
        CHECK(in_use.same && in_use.placed==g.placed);
        if(made){
            const auto& jpeg_pair=shot.prepared->mapped;
            CHECK(jpeg_pair.width>=drawn->output_width && jpeg_pair.height>=drawn->output_height);
            const auto jpeg=AgreeOnGrid(table,jpeg_pair.camera_b,drawn->output_width,drawn->output_height);
            CHECK(jpeg.same && jpeg.placed==g.placed);
        }
    }

    // (5) A pair capture is admitted now, and is given H with the serial s+1 and the source after-capture.
    const auto granted=next->runtime->BeginCapture(drawn);
    CHECK(granted.admission==LiveCaptureAdmission::accepted && granted.grant);
    if(!granted.grant)return;
    CHECK(NineBits(granted.grant->mapping,h_mapping) && granted.grant->serial==s+1 && granted.grant->source==LivePlacementSource::after_capture &&
        granted.grant->condition_sha256==kAgreementSha);

    // (6) The next capture, given that position (the same frames: the estimate finds H again): the level confirmed with H to the bit, a seam
    // difference of 0, kept within the band, nothing remade; its JPEG's pair is the live table.
    auto again=request;
    again.confirmed_position=PositionOfGrant(*granted.grant);
    const auto following=RunCapture(again);
    const auto& d=following.prepared->capture;
    std::cout<<"    the next capture: outcome "<<OutcomeOf(d)<<", level "<<ex::GeometryLevelCode(d.level.level)<<'\n';
    CHECK(following.estimates==1);
    CHECK(d.level.level==ex::GeometryLevel::confirmed && NineBits(d.level.mapping,h_mapping) && !d.level.mapping.parallax);
    CHECK(d.photo_correction && d.photo_correction->outcome=="kept-difference-within-band" && d.photo_correction->seam_difference_px==std::optional<double>(0.0) &&
        !d.photo_correction->remade_gate && !d.photo_correction->corrected_mapping);
    CHECK(d.confirmed_check && d.confirmed_check->used && d.confirmed_check->seam_difference_px==std::optional<double>(0.0));
    CHECK(d.confirmed_position && d.confirmed_position->serial==s+1 && d.confirmed_position->source==ex::ConfirmedPositionSource::after_capture &&
        NineBits(d.confirmed_position->mapping,h_mapping));
    {
        const auto& jpeg_pair=following.prepared->mapped;
        CHECK(jpeg_pair.width>=drawn->output_width && jpeg_pair.height>=drawn->output_height);
        const auto jpeg=AgreeOnGrid(table,jpeg_pair.camera_b,drawn->output_width,drawn->output_height);
        CHECK(jpeg.same && jpeg.placed>0);
    }

    // (7) The line of P drawn (once) carries the nine numbers in the very characters of the next capture's record of its position, and they read back
    // to H's numbers.
    {
        const std::string prefix="C live_placement serial="+std::to_string(s+1)+" source=after-capture ";
        const auto line=FirstLineStartingWith(next->log,prefix);
        CHECK(LinesStartingWith(next->log,"C live_placement serial=")==1 && line);
        if(line){
            const size_t end=line->find(" condition_sha256=");
            CHECK(end!=std::string::npos && line->substr(prefix.size(),end-prefix.size())==LivePlacementFields(d.level.mapping));
            const std::string condition=" condition_sha256="+kAgreementSha+" drawn=1 ";
            CHECK(end!=std::string::npos && line->compare(end,condition.size(),condition)==0);
            const auto numbers=NineOfLine(*line);
            CHECK(numbers && SameValues(*numbers,h_mapping));
        }
    }
}

// "The patterns were there and disagreed" against "there were too few patterns" (#456, Q21). One function decides it from the counts in memory
// (cr::ReasonsWithPatternsNote, which both estimate sites call right after the estimate); the live row and the capture's result read only the code
// it adds. Every estimate below is given to that function once, and the live sentence, the capture's sentence and AssessEvidenceShortage (the one place
// that decides a lack of marks) must tell the same thing about it.
std::string ReadSourceFile(const char* relative_to_repository){
    // __FILE__ is this file (tests/live_capture_agreement_tests.cpp): the repository is two levels up.
    std::string path=__FILE__;
    const auto cut=path.find_last_of("/\\");
    if(cut==std::string::npos)return {};
    path.resize(cut);
    const auto parent=path.find_last_of("/\\");
    if(parent==std::string::npos)return {};
    path.resize(parent+1);
    std::ifstream in(path+relative_to_repository,std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());
}
void PatternsDisagreeLiveAndCaptureAgree(){
    std::cout<<"the live row and the capture's result tell patterns that disagreed from too few patterns alike\n";
    cr::RegistrationLimits limits;
    limits.brown_lowe_alpha=8.0;limits.brown_lowe_beta=0.3;limits.minimum_unique_blocks=3;
    struct Case{const char* name;std::vector<std::string> reasons;std::uint32_t u,c,a,ca,r,outer;};
    const Case cases[]={
        {"unique-blocks, S1 (the coarse stage stopped on the number of blocks)",{"unique-blocks"},2,0,1,0,0,1},
        {"unique-blocks, S2 (V2 failed on the number of anchors alone)",{"unique-blocks"},6,6,1,1,0,1},
        {"unique-blocks, more than half of the blocks disagree",{"unique-blocks"},8,3,8,3,0,1},
        {"unique-blocks, the only anchor was dropped",{"unique-blocks"},6,5,1,0,0,1},
        {"unique-blocks, an anchor pointed to another place",{"unique-blocks"},6,6,2,2,1,1},
        {"unique-blocks, no vote carried",{"unique-blocks"},6,6,1,1,std::numeric_limits<std::uint32_t>::max(),1},
        {"too-few-points, nothing counted on the first measurement (T0)",{"too-few-points"},0,0,0,0,0,1},
        {"too-few-points, the blocks agree (T1)",{"too-few-points"},8,8,8,8,0,1},
        {"too-few-points, stopped on the second measurement",{"too-few-points"},8,8,8,8,0,2},
        {"too-few-points, more than half of the blocks disagree",{"too-few-points"},8,3,8,3,0,1},
        {"too-few-points, an anchor pointed to another place",{"too-few-points"},6,6,2,2,1,1},
        {"a doubt first, then unique-blocks",{"residual-shape","unique-blocks"},6,6,1,1,0,1},
        {"a shortage first, then a doubt",{"unique-blocks","residual-shape"},6,6,1,1,0,1},
        {"coarse-no-unique-blocks",{"coarse-no-unique-blocks"},0,0,0,0,0,1},
        {"repeating-only",{"repeating-only"},0,0,0,0,0,1},
        {"time-budget",{"time-budget"},0,0,0,0,0,1},
    };
    const std::string disagreed_live="模様が食い違いました";
    const std::string disagreed_capture="位置を決める手がかりの模様どうしが食い違いました";
    int told_apart_shortage=0,told_apart_disagreement=0,too_few_points_cases=0;
    for(const auto& k:cases){
        cr::RegistrationResult result;
        result.state=cr::RegistrationState::undetermined;
        result.reasons=k.reasons;
        auto& d=result.diagnostics;
        d.unique_blocks=k.u;d.consistent_blocks=k.c;d.anchor_blocks=k.a;d.consistent_anchor_blocks=k.ca;d.coarse_vote.rival_anchor_support=k.r;d.outer_iterations=k.outer;
        // What both sites store: the estimator's reasons and, after counting, the code. Nothing else about the result is changed.
        const auto stored=cr::ReasonsWithPatternsNote(result,limits);
        auto live_view=result;live_view.reasons=stored;
        auto capture_view=result;capture_view.reasons=stored;
        // Only unique-blocks can be told as patterns that disagreed: too-few-points keeps its sentence whatever its counts say.
        const bool front_is_family=k.reasons.front()=="unique-blocks";
        const bool front_is_too_few_points=k.reasons.front()=="too-few-points";
        // The decision, read once more by hand from the one place that decides a lack of marks (the first reason alone).
        const bool shortage=cr::AssessEvidenceShortage(std::vector<std::string>{k.reasons.front()},cr::EvidenceCountsOf(result.diagnostics),limits).shortage_only;
        const bool disagreed=front_is_family && !shortage;
        const std::string live=LiveEstimateReasonText(stored);
        const std::string capture=RegistrationPoseSummaryText(capture_view,RegistrationTextContext{});
        if(!(cr::PatternsDisagreed(result,limits)==disagreed && cr::HasPatternsDisagreeReason(stored)==disagreed))std::cerr<<"case: "<<k.name<<std::endl;
        CHECK(cr::PatternsDisagreed(result,limits)==disagreed);
        CHECK(cr::HasPatternsDisagreeReason(stored)==disagreed);
        // The code is added after the estimator's reasons and changes none of them, nor what AssessEvidenceShortage says about the list.
        CHECK(stored.size()==k.reasons.size()+(disagreed?1:0) && std::equal(k.reasons.begin(),k.reasons.end(),stored.begin()));
        CHECK(cr::AssessEvidenceShortage(live_view,limits).shortage_only==cr::AssessEvidenceShortage(result,limits).shortage_only &&
            cr::AssessEvidenceShortage(live_view,limits).doubt==cr::AssessEvidenceShortage(result,limits).doubt);
        // Asked again with the code already there, the answer is the same list (the live path may be given a list the caller already counted).
        CHECK(cr::ReasonsWithPatternsNote(live_view,limits)==stored);
        // Both sentences say "disagreed" exactly when the function does, and for no other reason.
        if(front_is_family){
            CHECK((live==disagreed_live)==disagreed);
            CHECK((capture.find(disagreed_capture)!=std::string::npos)==disagreed);
        }else{
            CHECK(live!=disagreed_live && capture.find(disagreed_capture)==std::string::npos);
        }
        // The live row and the capture's sentence agree with each other.
        CHECK((live==disagreed_live)==(capture.find(disagreed_capture)!=std::string::npos));
        (disagreed?told_apart_disagreement:told_apart_shortage)+=front_is_family?1:0;
        if(front_is_too_few_points){
            // Whatever the counts say (also the ones AssessEvidenceShortage calls a doubt), a stop for want of points says what it said before:
            // no code is kept, and the live row and the capture's sentence are the ones of "too few".
            ++too_few_points_cases;
            CHECK(!cr::PatternsDisagreed(result,limits) && !cr::HasPatternsDisagreeReason(stored) && stored==k.reasons);
            CHECK(live=="模様が足りません" && capture.find("測れた点が足りません")!=std::string::npos);
        }
    }
    // The table had both kinds of unique-blocks, and every kind of too-few-points.
    CHECK(told_apart_disagreement>=4 && told_apart_shortage>=3 && too_few_points_cases>=5);
    // The two estimate sites call that one function (a source check: the estimators themselves are not run here).
    const auto capture_site=ReadSourceFile("src/m2/capture_registration.cpp");
    const auto live_site=ReadSourceFile("src/phase0/include/a0/phase0/experimental/live_registration_estimate.hpp");
    CHECK(!capture_site.empty() && capture_site.find("ReasonsWithPatternsNote(")!=std::string::npos);
    CHECK(!live_site.empty() && live_site.find("ReasonsWithPatternsNote(")!=std::string::npos);
}
}

int main(int argc,char** argv){
    try{PatternsDisagreeLiveAndCaptureAgree();}catch(const std::exception& e){Threw("PatternsDisagreeLiveAndCaptureAgree",e);}
    try{LiveSurfaceIsTheCaptureRule();}catch(const std::exception& e){Threw("LiveSurfaceIsTheCaptureRule",e);}
    try{SlopeAcrossAloneLeavesTheMapping();}catch(const std::exception& e){Threw("SlopeAcrossAloneLeavesTheMapping",e);}
    try{StretchAcrossTheWidth();}catch(const std::exception& e){Threw("StretchAcrossTheWidth",e);}
    try{LiveDrawsTheJpegMapping();}catch(const std::exception& e){Threw("LiveDrawsTheJpegMapping",e);}
    try{OneEstimateOneMapping();}catch(const std::exception& e){Threw("OneEstimateOneMapping",e);}
    try{TwoEstimatorsOneScene();}catch(const std::exception& e){Threw("TwoEstimatorsOneScene",e);}
    try{ShiftedContentHalfMillimetre();}catch(const std::exception& e){Threw("ShiftedContentHalfMillimetre",e);}
    try{ShiftedContentFiveMillimetres();}catch(const std::exception& e){Threw("ShiftedContentFiveMillimetres",e);}
    try{LiveFramesWithS();}catch(const std::exception& e){Threw("LiveFramesWithS",e);}
    try{CorrectedPositionIsDrawnAndGivenToTheNextCapture();}catch(const std::exception& e){Threw("CorrectedPositionIsDrawnAndGivenToTheNextCapture",e);}
    // The fixture's folder is required: without it the test fails, it is not skipped.
    Check(argc>=2,"the folder of the fixture is given",__LINE__);
    if(argc>=2)try{AgreesWithAnIndependentImplementation(argv[1]);}catch(const std::exception& e){Threw("AgreesWithAnIndependentImplementation",e);}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures==0?0:1;
}
