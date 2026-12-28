// The worker of the live C's registration (#417 LC, #437 stage 1): what runs beside the window. The estimate when one was asked for, the bake of
// camera B's table whenever the position is to be replaced, the swap of the plan that C draws with, and the status that the window shows,
// with a scripted estimator. The rig is two pinhole cameras built here from known poses; no file, camera, clock or window.
#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/phase0/experimental/live_registration_runtime.hpp"
#include "a0/phase0/experimental/live_registration_estimate.hpp"
#include "rig_turn_cases.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;
namespace ex=a0::m2::experimental;
namespace render=a0::m2::render;
namespace cr=a0::m2::experimental::content_registration;
using Pose=cr::PoseParameters;
using namespace std::chrono_literals;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)
template<class Call> bool ThrowsInvalid(Call call){
    try{call();}catch(const std::invalid_argument&){return true;}
    return false;
}
#define REJECT(expr) Check(ThrowsInvalid([&]{(void)(expr);}),"rejects: " #expr)
bool Contains(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
constexpr double kPi=3.14159265358979323846;

using Mat=std::array<double,9>;
Mat Mul(const Mat& a,const Mat& b){
    Mat r{};
    for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)r[i*3+j]+=a[i*3+k]*b[k*3+j];
    return r;
}
Mat Rx(double deg){const double c=std::cos(deg*kPi/180),s=std::sin(deg*kPi/180);return {1,0,0,0,c,-s,0,s,c};}
Mat Rz(double deg){const double c=std::cos(deg*kPi/180),s=std::sin(deg*kPi/180);return {c,-s,0,s,c,0,0,0,1};}
constexpr double kFx=6000,kFy=6000,kCx=3680,kCy=2456;
// A pinhole camera over the table at (x0, y0) mm and `height` mm up, turned by R. image_turned: mounted upside down.
render::CameraProjection Camera(const Mat& r,double x0,double y0,double height,bool image_turned){
    const std::array<double,3> t{-(r[0]*x0+r[1]*y0+r[2]*(-height)),-(r[3]*x0+r[4]*y0+r[5]*(-height)),-(r[6]*x0+r[7]*y0+r[8]*(-height))};
    Mat cam{r[0],r[1],t[0],r[3],r[4],t[1],r[6],r[7],t[2]};
    Mat k{kFx,0,kCx,0,kFy,kCy,0,0,1};
    Mat h=Mul(k,cam);
    if(image_turned)h=Mul(Mat{-1,0,2*kCx,0,-1,2*kCy,0,0,1},h);
    for(auto& v:h)v/=h[8];
    return render::CameraProjection(render::CameraIntrinsics(kFx,kFy,kCx,kCy),render::LensDistortion(0,0,0,0,0),h);
}

render::BgrImage Textured(unsigned w,unsigned h,unsigned seed){
    render::BgrImage image{w,h,std::vector<std::uint8_t>(static_cast<size_t>(w)*h*3)};
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const unsigned base=60+(x*3+y*2+seed*17)%90;
        const bool bar=(x/9+y/13+seed)%5==0;
        for(unsigned c=0;c<3;++c)image.bgr[(static_cast<size_t>(y)*w+x)*3+c]=static_cast<std::uint8_t>(std::min(255u,base+(bar?70u:0u)+c*5));
    }
    return image;
}

// A condition v3 on the synthetic rig. Both cameras see the whole raster, so any seam column is inside the overlap.
ex::LoadedFixedCompositeConditionV3 MakeCondition(bool live,const Pose& base,ex::MountOrientation mount){
    const render::OutputRaster raster{render::DocumentRegionUm{450000,60000,650000,160000},254,2000,1000};
    const bool turned=mount==ex::MountOrientation::rotated_180;
    const render::DocumentRenderParameters parameters{raster,Camera(Rx(0),520,110,1100,turned),Camera(Mul(Rz(1.0),Rx(0.5)),580,110,1100,turned),
        a0::m2::StitchLayout::camera_a_left_camera_b_right,render::Resampling::bilinear};
    ex::FixedCompositeConditionV3 c;
    c.created_utc="2026-01-01T00:00:00Z";
    c.revision.sequence=1;
    c.source.profile_file="profile.json";
    c.source.profile_file_sha256=std::string(64,'a');c.source.profile_fingerprint_sha256=std::string(64,'b');c.source.policy_sha256=std::string(64,'c');
    c.orientation=mount;c.raster=raster;c.seam.column=1000;c.seam.origin=ex::FixedSeamOrigin::operator_set;
    c.base_pose=base;
    c.registration.envelope.position_mm=10;c.registration.envelope.rotation_deg=2;c.registration.envelope.tilt_deg=1;c.registration.envelope.height_percent=5;
    c.registration.geometry={8,72,256};
    c.registration.surface_envelope=ex::SurfaceEnvelope{20,4};
    c.registration.apply_beyond_envelope=true;
    c.registration.parallax=ex::FixedCompositeConditionV3::Registration::Parallax{1};
    if(live){
        ex::FixedCompositeConditionV3::Registration::Live l;
        l.limits.brown_lowe_alpha=8;l.limits.brown_lowe_beta=0.3;l.limits.minimum_unique_blocks=3;
        c.registration.live=l;
    }
    c.seam_gate.limit_px=1;c.seam_gate.guard_band_px=0.2;
    return ex::LoadedFixedCompositeConditionV3{c,std::string(64,'d'),ex::FixedCompositeProfileBinding{parameters,std::string("synthetic"),std::string(64,'e'),std::string(64,'f')}};
}


constexpr unsigned kW=400,kH=267;
const std::string kSha(64,'d');   // the sha of the condition that MakeCondition returns

LiveEstimateOutcome Estimate(const Pose& pose,const ex::SurfacePlane& surface={}){
    LiveEstimateOutcome o;
    o.usable=true;o.pose=pose;o.surface=surface;
    o.band_brightness=100;
    return o;
}
LiveEstimateOutcome Unusable(const char* reason){LiveEstimateOutcome o;o.reasons.emplace_back(reason);return o;}

// Everything one case needs: a runtime, frames, and a scripted estimator that remembers what it was asked.
struct Rig {
    bool ready{true};
    unsigned frame_width{kW},frame_height{kH};
    render::BgrImage a{Textured(kW,kH,1)},b{Textured(kW,kH,2)};
    std::deque<LiveEstimateOutcome> script;
    std::vector<LiveJob> jobs;
    std::vector<std::string> log;
    ex::LoadedFixedCompositeConditionV3 condition;
    std::unique_ptr<LiveRegistrationRuntime> runtime;
    FixedPreviewPlan plan;
    LiveFrameSource frames;
    LiveEstimator estimator;
    // The checks that a test connects (#437 stage 2): a hand step's, and an estimate's position's before it is drawn. Empty: refused / none.
    LiveHandChecker hand_check;
    LiveMappingChecker mapping_check;
    std::vector<std::pair<ex::RegisteredMapping,ex::HandCounts>> hand_checks;
    // `carry`: the machine of the session before. `sha`: the condition's sha; it is the condition's own unless a case says otherwise.
    // `rig_placement`: the cameras on each side, for the names in the line of the live position (empty: not set, as every case before).
    explicit Rig(bool live=true,const Pose& base=Pose{},ex::MountOrientation mount=ex::MountOrientation::normal,
        std::optional<LivePlacementMachine> carry=std::nullopt,const std::string& sha=kSha,bool photo_correction_offered=false,
        std::optional<ex::RigPlacement> rig_placement=std::nullopt)
        :condition(MakeCondition(live,base,mount)){
        LiveRegistrationRuntime::Config config;
        config.base_pose=base;config.live_enabled=live;config.mount=mount;config.photo_correction_offered=photo_correction_offered;
        config.condition_sha256=sha;config.placement=std::move(carry);config.rig_placement=rig_placement;
        config.log=[this](const std::string& line){log.push_back(line);};
        config.hand_check=[this](const ex::RegisteredMapping& base,const ex::HandCounts& total){
            if(!hand_check)throw std::runtime_error("no check of hand steps");
            return hand_check(base,total);
        };
        config.mapping_check=[this](const ex::RegisteredMapping& mapping){return mapping_check?mapping_check(mapping):std::vector<std::string>{};};
        runtime=std::make_unique<LiveRegistrationRuntime>(config,condition.profile.parameters);
        plan=PlanFixedPreviewV3(condition,mount,kW,kH);
        frames.ready=[this]{return ready;};
        frames.snapshot=[this](render::BgrImage& x,render::BgrImage& y){
            x=frame_width==kW?a:Textured(frame_width,frame_height,1);y=frame_width==kW?b:Textured(frame_width,frame_height,2);return true;
        };
        estimator=[this](const LiveJob& job,const render::BgrImage&,const render::BgrImage&){
            jobs.push_back(job);
            if(script.empty())return Unusable("script-empty");
            auto outcome=script.front();script.pop_front();return outcome;
        };
    }
    LivePassResult Pass(){return runtime->RunPass(frames,estimator);}
    // The estimate of the first session, run and drawn.
    void PlaceFirst(const Pose& pose,const ex::SurfacePlane& surface={}){
        runtime->PublishBase(plan);
        script={Estimate(pose,surface)};
        (void)Pass();
    }
    std::string LogText() const {std::string all;for(const auto& line:log)all+=line+"\n";return all;}
    size_t Lines(const char* part) const {size_t n=0;for(const auto& line:log)if(Contains(line,part))++n;return n;}
};

bool Usable(const Rig& rig){return !rig.plan.skip && rig.plan.live;}
// The machine of a session before (the condition kSha, base pose 0) whose start estimate placed P at `mapping`: a runtime that begins from it keeps P
// and has no table for it yet. (A shot does not move P, #437, so this is how a test begins with a P of its choice.)
LivePlacementMachine EstimatedAt(const ex::RegisteredMapping& mapping){
    LivePlacementMachine machine;
    machine.BeginSession(kSha,Pose{},true);
    const auto job=machine.BeginJob();
    if(!job || machine.Accept(*job,Estimate(mapping.pose,mapping.surface))!=LivePlacementMachine::AcceptKind::pending_draw)throw std::logic_error("the estimate was not taken");
    machine.Committed();
    return machine;
}
bool SameNine(const ex::RegisteredMapping& a,const ex::RegisteredMapping& b){return LivePlacementSameMapping(a,b);}

void Design(){
    ValidateLiveTrackerSettings(kLiveTrackerDesignDraft.tracker);   // the draft is still a valid design for the tracker, which no runtime uses now
    LiveRegistrationRuntime::Config config;
    CHECK(config.condition_sha256.empty() && !config.placement && !config.live_enabled);
}

void RigIsUsable(){
    for(const auto mount:{ex::MountOrientation::normal,ex::MountOrientation::rotated_180}){
        Rig rig(true,Pose{},mount);
        Check(Usable(rig),("the synthetic rig is planned: "+rig.plan.detail).c_str());
    }
}

// Not connected: the connection returns an estimate that cannot be used. C stays on the condition's position, the sentence says so, B's
// direction is not measured, A's is the calibration's. Nothing is baked, and nothing is asked for again.
void NotConnected(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    rig.estimator=MakeLiveEstimator([&]{return rig.runtime->BasePlan();},rig.runtime->Design(),ConnectedLiveEstimatorEntrance());
    auto status=rig.runtime->Status();
    CHECK(status.live_enabled && status.placement.activity==LivePlacementActivity::requested && status.placement.source==LivePlacementSource::fixed_condition);
    CHECK(status.state_text=="自動合成中です…");
    const auto first=rig.Pass();
    CHECK(first.job_ran && first.kind==LiveJobKind::full && first.accept==LiveAcceptKind::kept_previous && !first.rebaked);
    status=rig.runtime->Status();
    CHECK(status.placement.outcome==LivePlacementOutcomeKind::not_decided && status.placement.activity==LivePlacementActivity::idle);
    CHECK(Contains(status.state_text,"映像からは位置を合わせ直せませんでした") && Contains(status.state_text,"未接続") && Contains(status.state_text,"条件の位置"));
    CHECK(Contains(status.state_text,"［自動調整］") && !Contains(status.state_text,"自動位置合わせ"));
    CHECK(Contains(status.orientation.b_short,"B: 向きを測れていません"));
    CHECK(Contains(status.orientation.a_short,"A（校正時）: 回転なし") || Contains(status.orientation.a_short,"A（校正時）: 右回りに") || Contains(status.orientation.a_short,"A（校正時）: 左回りに"));
    CHECK(Contains(status.orientation_line,"Aに対する今の値") && Contains(status.orientation_line,"A（校正時）") && Contains(status.orientation_line,"B: 向きを測れていません"));
    CHECK(!rig.runtime->CurrentPlan() && status.rebakes==0 && !status.bake_failed);
    CHECK(Contains(rig.LogText(),"reason=session-start") && Contains(rig.LogText(),"live-estimator-unavailable"));
    // No retry: any number of passes later nothing was asked for again.
    for(int k=0;k<200;++k)CHECK(!rig.Pass().job_ran);
    CHECK(rig.Lines("C live_registration job=")==1);
    // The button asks again, for its own reason. The connection is one function: an entrance that the test supplies receives every input
    // the entrance of S2 is to get.
    bool seen=false;
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    rig.estimator=MakeLiveEstimator([&]{return rig.runtime->BasePlan();},rig.runtime->Design(),[&](const LiveEstimatorInputs& in){
        seen=true;
        CHECK(in.camera_a==&rig.a || in.camera_a->width==kW);
        CHECK(in.camera_b!=nullptr && in.camera_b->width==kW && in.camera_b->height==kH);
        CHECK(in.grid.width==rig.plan.grid.width && in.grid.height==rig.plan.grid.height && in.grid.pitch_mm==rig.plan.grid.pitch_mm &&
            in.grid.left_mm==rig.plan.grid.left_mm && in.grid.top_mm==rig.plan.grid.top_mm);
        CHECK(in.raster.width_pixels==rig.condition.condition.raster.width_pixels && in.seam_column==rig.condition.condition.seam.column);
        CHECK(in.limits.has_value() && in.limits->minimum_unique_blocks==3);
        CHECK(in.job!=nullptr && in.job->kind==LiveJobKind::full && in.job->full_reason==LiveFullReason::button && in.job->base_pose.IsZero());
        render::Point at{},fixed_b{};
        CHECK(in.camera_a_on_grid && in.camera_a_on_grid({10,10},at));
        CHECK(in.camera_b_on_grid && in.camera_b_on_grid(ex::RegisteredMapping{})({10,10},fixed_b));
        render::Point table_b{};
        CHECK(rig.plan.mapped->camera_b({10,10},table_b) && table_b.x==fixed_b.x && table_b.y==fixed_b.y);   // the fixed mapping is the plan's table
        return LiveEstimatorNotConnected(in);
    });
    (void)rig.Pass();
    CHECK(seen && rig.Lines("C live_registration job=")==2 && Contains(rig.LogText(),"reason=button"));
    // Without a plan the estimate cannot be made.
    LiveEstimator no_plan=MakeLiveEstimator([]{return std::shared_ptr<const FixedPreviewPlan>();},rig.runtime->Design(),ConnectedLiveEstimatorEntrance());
    LiveJob job;
    const auto outcome=no_plan(job,rig.a,rig.b);
    CHECK(!outcome.usable && !outcome.reasons.empty() && outcome.reasons[0]=="no-registered-plan");
}

// An estimate is run twice in a session at the most, whatever the clock and the frames do: once at the start and once for each press of
// the button. 600 passes with frames that change every time, frames that come and go and a scene that "moves" make no job of their own.
void AskedOnlyByRequest(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    const Pose first{0.3,-0.2,0.5,1.5,-1.0,0.0},second{0.2,-0.1,0.4,2.5,-1.5,0.1},third{0.25,-0.15,0.45,3.5,-2.0,0.2};
    rig.script={Estimate(first)};
    const auto run=[&](int passes,unsigned seed){
        for(int k=0;k<passes;++k){
            rig.ready=k%7!=3;
            rig.a=Textured(kW,kH,seed+static_cast<unsigned>(k)*2+1);rig.b=Textured(kW,kH,seed+static_cast<unsigned>(k)*2+2);
            (void)rig.Pass();
        }
        rig.ready=true;
    };
    run(10,100);
    CHECK(rig.jobs.size()==1 && rig.jobs[0].full_reason==LiveFullReason::session_start);
    auto status=rig.runtime->Status();
    const auto serial=status.placement.serial;
    CHECK(status.placement.source==LivePlacementSource::auto_start && SameNine(status.placement.mapping,ex::RegisteredMapping{first,{},std::nullopt}));
    run(600,200);
    status=rig.runtime->Status();
    CHECK(rig.jobs.size()==1 && status.placement.serial==serial && SameNine(status.placement.mapping,ex::RegisteredMapping{first,{},std::nullopt}) && status.rebakes==1);
    CHECK(status.placement.counters.jobs==1);
    // Each press is one job, and only a press.
    rig.script={Estimate(second)};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::busy);   // a second press while the first waits is not another job
    run(10,300);
    CHECK(rig.jobs.size()==2 && rig.jobs[1].full_reason==LiveFullReason::button);
    run(600,400);
    status=rig.runtime->Status();
    CHECK(rig.jobs.size()==2 && SameNine(status.placement.mapping,ex::RegisteredMapping{second,{},std::nullopt}) && status.placement.source==LivePlacementSource::auto_button);
    rig.script={Estimate(third)};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    run(10,500);
    run(600,600);
    status=rig.runtime->Status();
    CHECK(rig.jobs.size()==3 && SameNine(status.placement.mapping,ex::RegisteredMapping{third,{},std::nullopt}) && status.rebakes==3 && status.placement.counters.jobs==3);
    // #467: the diagnostic lines of the estimate, words only: what a press came to at the machine, and what put a position in place.
    {
        const auto count=[&](const std::string& wanted){int n=0;for(const auto& line:rig.log)if(line==wanted)++n;return n;};
        CHECK(count("live_estimate_placed ask=start source=auto-start")==1);
        CHECK(count("live_estimate_placed ask=button source=auto-button")==2);
        CHECK(count("live_estimate_press result=accepted")==2 && count("live_estimate_press result=busy")==1);
        CHECK(count("live_estimate_press result=capturing")==0 && count("live_estimate_press result=disabled")==0);
        for(const auto& line:rig.log)if(line.rfind("live_estimate_",0)==0)CHECK(line.find_first_of("0123456789/\\:.")==std::string::npos);
    }
    // A job that has the frames of the start is not a job of its own either: the estimator saw the frames of the pass that began it.
    for(const auto& job:rig.jobs)CHECK(job.kind==LiveJobKind::full && job.base_pose.IsZero() && job.start_pose.IsZero() && job.start_surface.IsZero());
}

// A usable estimate: the worker bakes B's table, the plan that C draws with is swapped, P is replaced after that, and the status and the
// direction follow. P is baked for every replacement, however small the move.
void PlacesAfterTheDraw(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    const Pose first{0.3,-0.2,0.5,1.5,-1.0,0.0};
    rig.script={Estimate(first)};
    const auto before=rig.runtime->Status();
    CHECK(before.placement.serial>0 && before.placement.source==LivePlacementSource::fixed_condition);
    const auto pass=rig.Pass();
    CHECK(pass.job_ran && pass.accept==LiveAcceptKind::applied && pass.rebaked && !pass.rebake_failed);
    const auto status=rig.runtime->Status();
    CHECK(status.placement.source==LivePlacementSource::auto_start && status.placement.serial==before.placement.serial+1 && status.rebakes==1);
    CHECK(status.placement.outcome==LivePlacementOutcomeKind::placed && Contains(status.state_text,"位置を確定しました（自動・開始時）") && !Contains(status.state_text,"基準内"));
    const auto current=rig.runtime->CurrentPlan();
    Check(current && current->live && current->live->baked.pose.tx_mm==1.5 && current->live->baked.pose.rx_deg==0.3,"the plan in force is baked for the estimate");
    // What is drawn is P itself, to the bit.
    CHECK(current && SameNine(current->live->baked,status.placement.mapping));
    // The base plan is untouched (a frame being drawn with it keeps its picture); the swapped plan draws B differently.
    CHECK(rig.runtime->BasePlan() && rig.runtime->BasePlan()->live->baked.pose.IsZero());
    if(current){
        const auto fixed_picture=RenderFixedPreview(rig.plan,rig.a,rig.b);
        const auto moved_picture=RenderFixedPreview(*current,rig.a,rig.b);
        CHECK(fixed_picture.image.width==moved_picture.image.width && fixed_picture.image.height==moved_picture.image.height);
        CHECK(fixed_picture.image.bgr!=moved_picture.image.bgr);
        CHECK(current->view.seam_column==rig.plan.view.seam_column && current->output_width==rig.plan.output_width);
    }
    // B's direction is now measured, and it differs from the sentence before.
    CHECK(!Contains(status.orientation.b_short,"測れていません") && status.orientation_line!=before.orientation_line);
    CHECK(Contains(status.orientation.b_short,"B: ") && status.orientation.a_short==before.orientation.a_short);
    // The log has P in the one form, once, after the bake that drew it.
    CHECK(rig.Lines("C live_placement serial=")==1);
    CHECK(Contains(rig.LogText(),"C live_placement serial="+std::to_string(status.placement.serial)+" source=auto-start "+LivePlacementFields(status.placement.mapping)+
        " condition_sha256="+kSha+" drawn=1"));

    // A move far below the line of a bake that used to be (0.5 C px = 0.9 mm here) is baked all the same: what C draws is P, not something
    // near it.
    Pose nudged=first;nudged.tx_mm+=0.001;
    rig.script={Estimate(nudged)};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto small=rig.Pass();
    CHECK(small.job_ran && small.accept==LiveAcceptKind::applied && small.rebaked);
    CHECK(rig.runtime->CurrentPlan()!=current && rig.runtime->CurrentPlan()->live->baked.pose.tx_mm==nudged.tx_mm && rig.runtime->Status().rebakes==2);
    CHECK(rig.runtime->Status().placement.source==LivePlacementSource::auto_button && Contains(rig.runtime->Status().state_text,"（自動・ボタン）"));
    // The old plan is still valid for whoever holds it.
    CHECK(current->live->baked.pose.tx_mm==1.5);
    // The same position again: P is replaced (a new serial, a new source) and nothing is baked again.
    const auto held=rig.runtime->CurrentPlan();
    const auto serial=rig.runtime->Status().placement.serial;
    rig.script={Estimate(nudged)};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto same=rig.Pass();
    CHECK(same.job_ran && same.accept==LiveAcceptKind::applied && !same.rebaked && rig.runtime->CurrentPlan()==held && rig.runtime->Status().rebakes==2);
    CHECK(rig.runtime->Status().placement.serial==serial+1 && rig.runtime->Status().placement.outcome==LivePlacementOutcomeKind::placed);
}

// The distance at the seam and over the whole of C: a lean of B moves the ends of C far more than the seam.
void SeamAndWhole(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    const ex::RegisteredMapping zero{},leaning{Pose{0.3,-0.3,0,0,0,0.3},{},std::nullopt},shifted{Pose{0,0,0,0.5,0,0},{},std::nullopt};
    // The one measure of the seam (SeamDifferencePx), in the JPEG's pixels; the whole of C is in C's pixels.
    const double seam=LiveSeamMappingDifferenceOutputPx(rig.plan,zero,leaning),whole=LiveMappingDifferencePx(rig.plan,zero,leaning,9);
    const double ratio=rig.plan.grid.pitch_mm/(25.4/rig.plan.live->raster.dpi);
    std::cerr<<"info a lean of B (0.3 degrees each way): "<<seam<<" px (the JPEG's) at the seam, "<<whole<<" px (C's) over C\n";
    CHECK(ratio>1 && seam>0 && whole*ratio>seam);
    CHECK(LiveSeamMappingDifferenceOutputPx(rig.plan,zero,zero)==0 && LiveSeamMappingDifferenceOutputPx(rig.plan,leaning,leaning)==0);
    CHECK(LiveSeamMappingDifferenceOutputPx(rig.plan,zero,shifted)>0);
    CHECK(LiveSeamMappingDifferenceOutputPx(rig.plan,zero,leaning)==LiveSeamMappingDifferenceOutputPx(rig.plan,leaning,zero));
    // The number is the one function's, not another lattice's: the same call on the context's own pieces.
    {
        const auto& c=*rig.plan.live;
        CHECK(seam==ex::SeamDifferencePx(c.model_b,c.centre_a,c.origin_mm,ex::content_registration::FrameOfRaster(c.raster),zero,leaning,c.seam_column,c.raster.height_pixels));
    }
    REJECT(LiveSeamMappingDifferenceOutputPx(FixedPreviewPlan{},zero,leaning));
    REJECT(LiveSeamMappingDifferenceOutputPx(rig.plan,zero,ex::RegisteredMapping{Pose{std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0},{},std::nullopt}));
}

// The sentence of an undecided position says what the shot does after the capture: a position corrected from the photos only where the condition has
// the lower limit of that correction, which the runtime is told by its configuration (#445).
void NotDecidedSaysWhatTheShotDoesAfterTheCapture(){
    for(const bool offered:{false,true}){
        Rig rig(true,Pose{},ex::MountOrientation::normal,std::nullopt,kSha,offered);
        if(!Usable(rig)){Check(false,"plan");return;}
        rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
        rig.script={Unusable("too-dark")};
        CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        (void)rig.Pass();
        const auto text=rig.runtime->Status().state_text;
        CHECK(Contains(text,"映像からは位置を合わせ直せませんでした（理由: 暗すぎます）"));
        CHECK(Contains(text,"写真から位置を直します")==offered);
        CHECK(Contains(text,"写真でつなぎ目のずれを測って結果に出します")==!offered);
        CHECK(Contains(text,"［自動調整］を押すと、もう一度合わせます"));
    }
}

// An estimate that decides nothing: P and the plan stay, the sentence says why, nothing is asked for again, and the next press is a new try.
void NotDecided(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    const Pose first{0.3,-0.2,0.5,1.5,-1.0,0.0};
    rig.PlaceFirst(first);
    const auto held=rig.runtime->CurrentPlan();
    const auto before=rig.runtime->Status();
    rig.script={Unusable("too-dark")};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    CHECK(rig.runtime->Status().state_text=="自動合成中です…");
    const auto pass=rig.Pass();
    CHECK(pass.job_ran && pass.accept==LiveAcceptKind::kept_previous && !pass.rebaked);
    auto status=rig.runtime->Status();
    CHECK(rig.runtime->CurrentPlan()==held && SameNine(status.placement.mapping,before.placement.mapping) && status.placement.serial==before.placement.serial);
    CHECK(Contains(status.state_text,"映像からは位置を合わせ直せませんでした（理由: 暗すぎます）") && Contains(status.state_text,"いまの位置のまま撮影できます（出どころ: 開始時の自動）"));
    CHECK(Contains(rig.LogText(),"accept=kept-previous failure=too-dark"));
    for(int k=0;k<100;++k)CHECK(!rig.Pass().job_ran);
    CHECK(rig.jobs.size()==2);
    // Another reason, another sentence; a tie between hypotheses is not "too few marks" and does not blame the pattern.
    rig.script={Unusable("coarse-ambiguous")};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    (void)rig.Pass();
    CHECK(Contains(rig.runtime->Status().state_text,"（理由: 映像からは、位置を一つに決めきれませんでした）"));
    CHECK(!Contains(rig.runtime->Status().state_text,"繰り返"));
    // A beyond-the-range estimate that the condition does not apply is a reason too.
    rig.script={Unusable("out-of-envelope")};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    (void)rig.Pass();
    CHECK(Contains(rig.runtime->Status().state_text,"許容の範囲の外の値でした"));
    // The press after a failure is a new try, and it places.
    rig.script={Estimate(Pose{0.2,0,0.4,2.0,0,0})};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    CHECK(rig.runtime->Status().placement.outcome==LivePlacementOutcomeKind::none);
    const auto placed=rig.Pass();
    CHECK(placed.accept==LiveAcceptKind::applied && placed.rebaked && rig.runtime->Status().placement.outcome==LivePlacementOutcomeKind::placed);
}

// A position that cannot be drawn (B pushed out of the overlap): said on screen, P and the last plan stay, and the same mapping is not baked
// again on every pass; a later estimate that can be drawn clears it.
void BakeFails(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.PlaceFirst(Pose{0,0,0.4,2.0,0.0,0.0});
    const auto held=rig.runtime->CurrentPlan();
    Check(held!=nullptr,"a plan is in force");
    const auto before=rig.runtime->Status();
    rig.script={Estimate(Pose{0,0,0.4,3000.0,0.0,0.0})};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto bad=rig.Pass();
    CHECK(bad.job_ran && bad.accept==LiveAcceptKind::applied && !bad.rebaked && bad.rebake_failed);
    auto status=rig.runtime->Status();
    CHECK(status.rebake_failures==1 && Contains(status.state_text,"映像からは位置を合わせ直せませんでした") && Contains(status.state_text,"描けませんでした") && Contains(status.state_text,"いまの位置のまま"));
    CHECK(status.placement.serial==before.placement.serial && SameNine(status.placement.mapping,before.placement.mapping) && status.placement.last_failure==std::vector<std::string>{"bake-failed"});
    CHECK(rig.runtime->CurrentPlan()==held && !status.bake_failed);
    CHECK(Contains(rig.LogText(),"ok=0"));
    // The next passes have no job due and nothing wanted that is not drawn: no second bake.
    for(int k=0;k<50;++k){const auto again=rig.Pass();CHECK(!again.job_ran && !again.rebaked && !again.rebake_failed);}
    CHECK(rig.runtime->Status().rebake_failures==1);
    // A position that can be drawn clears the message.
    rig.script={Estimate(Pose{0,0,0.4,6.0,0.0,0.0})};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto good=rig.Pass();
    CHECK(good.rebaked && rig.runtime->CurrentPlan()!=held && Contains(rig.runtime->Status().state_text,"位置を確定しました（自動・ボタン）"));
}

// Frames: none ready means no job and the request waits; a job that cannot get its frames (another size, a throwing snapshot) asked nothing of
// the estimator and is asked for again; a throwing estimator is an estimate that decided nothing, with no retry.
void Frames(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    rig.script={Estimate(Pose{0,0,0.4,2.0,0.0,0.0})};
    rig.ready=false;
    for(int k=0;k<20;++k)CHECK(!rig.Pass().job_ran);
    CHECK(rig.jobs.empty() && rig.runtime->Status().placement.activity==LivePlacementActivity::requested && rig.runtime->Status().state_text=="自動合成中です…");
    rig.ready=true;rig.frame_width=100;rig.frame_height=60;
    for(int k=0;k<5;++k){const auto small=rig.Pass();CHECK(!small.job_ran);}   // the estimator is not asked, and the request stays
    CHECK(rig.jobs.empty() && rig.runtime->Status().placement.activity==LivePlacementActivity::requested);
    CHECK(rig.runtime->Status().placement.outcome==LivePlacementOutcomeKind::none && rig.runtime->Status().placement.counters.released==5);
    rig.frames.snapshot=[](render::BgrImage&,render::BgrImage&)->bool{throw std::runtime_error("no frames");};
    rig.frame_width=kW;rig.frame_height=kH;
    CHECK(!rig.Pass().job_ran && rig.jobs.empty() && rig.runtime->Status().placement.activity==LivePlacementActivity::requested);
    rig.frames.snapshot=[&](render::BgrImage& x,render::BgrImage& y){x=rig.a;y=rig.b;return true;};
    const auto ran=rig.Pass();
    CHECK(ran.job_ran && ran.accept==LiveAcceptKind::applied && rig.jobs.size()==1 && rig.runtime->Status().placement.source==LivePlacementSource::auto_start);
    // A throwing estimator: an estimate that decided nothing; P stays; no retry.
    rig.estimator=[&](const LiveJob&,const render::BgrImage&,const render::BgrImage&)->LiveEstimateOutcome{throw std::runtime_error("scripted failure");};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto thrown=rig.Pass();
    CHECK(thrown.job_ran && thrown.accept==LiveAcceptKind::kept_previous);
    CHECK(Contains(rig.LogText(),"estimator-exception") && Contains(rig.LogText(),"scripted failure"));
    CHECK(Contains(rig.runtime->Status().state_text,"映像からは位置を合わせ直せませんでした（理由: 推定の処理が途中で失敗しました）"));
    for(int k=0;k<20;++k)CHECK(!rig.Pass().job_ran);
}

// ---- Quarter turns by side (#463 stage 2) ----
// T-B6: the counts in effect are Config::turns when it is set and the mount's otherwise. A's direction at calibration is read with the count of
// the left side only: a camera A whose body is turned by k (TurnCameraAboutPrincipalPoint) with the left count k reads as the upright camera
// with the count 0, and the right side's count changes nothing of it. The frames of an estimate are of each side's turned size.
std::string ALineOf(const render::CameraProjection& camera_a,ex::MountOrientation mount,std::optional<ex::SideTurns> turns){
    const render::OutputRaster raster{render::DocumentRegionUm{450000,60000,650000,160000},254,2000,1000};
    const render::DocumentRenderParameters profile{raster,camera_a,Camera(Rx(0),580,110,1100,false),a0::m2::StitchLayout::camera_a_left_camera_b_right,
        render::Resampling::bilinear};
    LiveRegistrationRuntime::Config config;
    config.live_enabled=false;config.mount=mount;config.turns=turns;config.condition_sha256=kSha;
    const LiveRegistrationRuntime runtime(config,profile);
    return runtime.Status().orientation.a_short;
}
void QuarterTurnsOfTheRuntime(){
    const auto upright=Camera(Mul(Rz(2.0),Rx(0.5)),520,110,1100,false);
    const auto line0=ALineOf(upright,ex::MountOrientation::normal,std::nullopt);
    CHECK(Contains(line0,"A（校正時）: ") && !Contains(line0,"測れていません"));
    CHECK(ALineOf(upright,ex::MountOrientation::normal,ex::SideTurns{})==line0);
    // The mount alone, and the counts that say the same: the counts win over the mount when they are set.
    const auto upside=Camera(Mul(Rz(2.0),Rx(0.5)),520,110,1100,true);
    const auto half=ex::QuarterTurns::Check(2);
    CHECK(ALineOf(upside,ex::MountOrientation::rotated_180,std::nullopt)==line0);
    CHECK(ALineOf(upside,ex::MountOrientation::normal,ex::SideTurns{half,half})==line0);
    CHECK(ALineOf(upside,ex::MountOrientation::rotated_180,ex::SideTurns{})!=line0);
    for(int k=1;k<4;++k){
        const auto count=ex::QuarterTurns::Check(k);
        const auto turned=ex::TurnCameraAboutPrincipalPoint(upright,count);
        for(int right=0;right<4;++right)
            Check(ALineOf(turned,ex::MountOrientation::normal,ex::SideTurns{count,ex::QuarterTurns::Check(right)})==line0,"the left count, not the right one");
        Check(ALineOf(turned,ex::MountOrientation::normal,ex::SideTurns{ex::QuarterTurns{},count})!=line0,"a body turned and counted on the other side reads as a turn");
    }

    // The frames of an estimate for the placement A 1 / B 3: each side's frame is its turned size.
    const auto placement=kTwelvePlacements[8];
    const auto turns=ex::SideTurnsOf(placement);
    auto condition=MakeCondition(true,Pose{},ex::MountOrientation::normal);
    condition.condition.placement=placement;
    const auto plan=PlanFixedPreviewV3(condition,turns,kW,kH);
    Check(!plan.skip && plan.live,("the plan of A 1 / B 3: "+plan.detail).c_str());
    if(plan.skip || !plan.live)return;
    CHECK(plan.live->turns==turns && plan.view_width==kW && plan.view_height==kH);
    LiveRegistrationRuntime::Config config;
    config.live_enabled=true;config.mount=ex::MountOrientation::normal;config.turns=turns;config.condition_sha256=kSha;
    config.hand_check=[](const ex::RegisteredMapping&,const ex::HandCounts&)->LiveHandCheck{throw std::runtime_error("no check of hand steps");};
    config.mapping_check=[](const ex::RegisteredMapping&){return std::vector<std::string>{};};
    LiveRegistrationRuntime runtime(config,condition.profile.parameters);
    runtime.PublishBase(plan);
    bool turned_frames=false;
    std::vector<std::pair<unsigned,unsigned>> sizes;
    LiveFrameSource frames;
    frames.ready=[]{return true;};
    frames.snapshot=[&](render::BgrImage& x,render::BgrImage& y){
        x=Textured(kW,kH,1);y=Textured(kW,kH,2);
        if(turned_frames){x=ex::TurnImage(x,turns.left);y=ex::TurnImage(y,turns.right);}
        return true;
    };
    const LiveEstimator estimator=[&](const LiveJob&,const render::BgrImage& a,const render::BgrImage& b){
        sizes.push_back({a.width,b.width});
        return Estimate(Pose{0,0,0.2,1.0,0.0,0.0});
    };
    // Frames in the stored order are not the frames of a side with an odd count: nothing is estimated, and the request stays.
    CHECK(!runtime.RunPass(frames,estimator).job_ran && sizes.empty() && runtime.Status().placement.activity==LivePlacementActivity::requested);
    turned_frames=true;
    const auto ran=runtime.RunPass(frames,estimator);
    CHECK(ran.job_ran && sizes.size()==1 && sizes[0].first==kH && sizes[0].second==kH);
}

// A worker that is stopped while a job runs: the job did not estimate anything, so the request is asked for again and no failure is recorded.
void Stopped(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    int calls=0;
    rig.estimator=[&](const LiveJob&,const render::BgrImage&,const render::BgrImage&){
        ++calls;
        if(calls==1)return Unusable(std::string(kLiveEstimateStoppedReason).c_str());
        return Estimate(Pose{0,0,0.4,2.0,0.0,0.0});
    };
    const auto stopped=rig.runtime->RunPass(rig.frames,rig.estimator,[]{return true;});
    CHECK(stopped.job_ran && stopped.accept==LiveAcceptKind::discarded_stale && !stopped.rebaked);
    auto status=rig.runtime->Status();
    CHECK(status.placement.activity==LivePlacementActivity::requested && status.placement.outcome==LivePlacementOutcomeKind::none && status.placement.counters.not_decided==0);
    CHECK(rig.Lines("C live_registration job=")==0);
    const auto next=rig.Pass();
    CHECK(next.job_ran && next.accept==LiveAcceptKind::applied && next.rebaked && calls==2);
}

// A condition without registration.live: nothing is estimated and the button is refused, the sentence says so, A's direction still shows; a shot
// keeps the position that C is drawn with.
void Disabled(){
    Rig rig(false);
    if(!Usable(rig)){Check(false,"plan");return;}
    CHECK(!rig.runtime->Enabled());
    rig.runtime->PublishBase(rig.plan);
    rig.script={Estimate(Pose{0,0,0.4,2.0,0.0,0.0})};
    const auto pass=rig.Pass();
    CHECK(!pass.job_ran && rig.jobs.empty() && !rig.runtime->CurrentPlan());
    const auto status=rig.runtime->Status();
    CHECK(!status.live_enabled && Contains(status.state_text,"無効") && Contains(status.orientation.b_short,"測れていません") && Contains(status.orientation.a_short,"A（校正時）: "));
    CHECK(!Contains(status.orientation.a_short,"測れていません"));
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::disabled);
    for(int k=0;k<50;++k)CHECK(!rig.Pass().job_ran);
    CHECK(rig.runtime->Status().placement.activity==LivePlacementActivity::idle && rig.runtime->Status().state_text==status.state_text);
    // A shot keeps the condition's position (#437): a result at another level is refused, the one made with it is said.
    const ex::RegisteredMapping jpeg{Pose{0.2,0,0.3,1.0,0.5,0},{},std::nullopt};
    const auto serial=rig.runtime->Status().placement.serial;
    CHECK(!rig.runtime->ApplyCapture(jpeg,"G2",kSha) && rig.runtime->Status().placement.serial==serial);
    CHECK(rig.runtime->ApplyCapture(ex::RegisteredMapping{Pose{},{},std::nullopt},"G4",kSha));
    const auto shot=rig.Pass();
    CHECK(!shot.job_ran && rig.runtime->Status().placement.serial==serial && rig.runtime->Status().placement.source==LivePlacementSource::fixed_condition);
    CHECK(Contains(rig.runtime->Status().state_text,"ライブで見ていた条件の位置で JPEG を作りました（自動では測れませんでした）。ライブの位置は変えていません") && rig.jobs.empty());
    // The button is refused for this condition, so the sentence does not tell the person to press it.
    CHECK(!Contains(rig.runtime->Status().state_text,"「自動調整」") && !Contains(rig.runtime->Status().state_text,"［自動調整］"));
}

// A new plan for another frame size drops the baked plan; P stays and is baked into the new plan, and no estimate is asked for.
void Republish(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    const Pose first{0,0,0.4,2.0,0.0,0.0};
    rig.PlaceFirst(first);
    CHECK(rig.runtime->CurrentPlan()!=nullptr);
    const auto serial=rig.runtime->Status().placement.serial;
    const auto other=PlanFixedPreviewV3(rig.condition,ex::MountOrientation::normal,320,214);
    Check(!other.skip && other.live,"a plan for another size");
    if(other.skip || !other.live)return;
    rig.runtime->PublishBase(other);
    CHECK(!rig.runtime->CurrentPlan() && rig.runtime->BasePlan()->view_width==320);
    CHECK(rig.runtime->Status().placement.activity==LivePlacementActivity::idle && rig.runtime->Status().placement.serial==serial);
    rig.frame_width=320;rig.frame_height=214;
    const auto again=rig.Pass();
    CHECK(!again.job_ran && again.rebaked && rig.runtime->CurrentPlan() && rig.runtime->CurrentPlan()->view_width==320 && rig.jobs.size()==1);
    CHECK(SameNine(rig.runtime->CurrentPlan()->live->baked,ex::RegisteredMapping{first,{},std::nullopt}) && rig.runtime->Status().placement.serial==serial);
    CHECK(Contains(rig.runtime->Status().state_text,"位置を確定しました（自動・開始時）"));
    rig.runtime->ClearBase();
    CHECK(!rig.runtime->BasePlan() && !rig.runtime->CurrentPlan());
    CHECK(!rig.Pass().job_ran);
}

// The position carries to the next session; a condition that differs starts again from the condition's position and asks once.
void NextSession(){
    Rig first;
    if(!Usable(first)){Check(false,"plan");return;}
    const Pose pose{0.3,-0.2,0.5,1.5,-1.0,0.0};
    first.PlaceFirst(pose);
    const auto carried=first.runtime->PlacementMachine();
    CHECK(carried.Serial()==first.runtime->Status().placement.serial && carried.Source()==LivePlacementSource::auto_start);
    // The same condition: P is what it was, drawn into the new plan, with no estimate.
    {
        Rig next(true,Pose{},ex::MountOrientation::normal,carried);
        next.runtime->PublishBase(next.plan);
        auto status=next.runtime->Status();
        CHECK(status.placement.activity==LivePlacementActivity::idle && status.placement.serial==carried.Serial() && status.placement.source==LivePlacementSource::auto_start);
        CHECK(Contains(status.state_text,"位置を確定しました（自動・開始時）") && !Contains(status.orientation.b_short,"測れていません"));
        const auto pass=next.Pass();
        CHECK(!pass.job_ran && pass.rebaked && next.jobs.empty() && next.runtime->CurrentPlan() && SameNine(next.runtime->CurrentPlan()->live->baked,ex::RegisteredMapping{pose,{},std::nullopt}));
        for(int k=0;k<50;++k)CHECK(!next.Pass().job_ran);
        CHECK(next.Lines("C live_placement serial=")==1 && next.jobs.empty());
        // The session after that carries it on.
        const auto again=next.runtime->PlacementMachine();
        CHECK(again.Serial()==carried.Serial() && SameNine(again.Placement(),carried.Placement()));
    }
    // Another condition: the condition's position, one estimate, for that reason.
    {
        Rig other(true,Pose{0.1,0,0,0,0,0},ex::MountOrientation::normal,carried,std::string(64,'9'));
        other.runtime->PublishBase(other.plan);
        const auto status=other.runtime->Status();
        CHECK(status.placement.source==LivePlacementSource::fixed_condition && status.placement.activity==LivePlacementActivity::requested && status.placement.mapping.pose.rx_deg==0.1);
        other.script={Estimate(Pose{0.1,0,0.2,1.0,0,0})};
        const auto pass=other.Pass();
        CHECK(pass.job_ran && other.jobs.size()==1 && other.jobs[0].full_reason==LiveFullReason::condition_reloaded);
    }
    // A runtime cannot be made without the condition's sha.
    bool threw=false;
    try{Rig bad(true,Pose{},ex::MountOrientation::normal,std::nullopt,std::string());}catch(const std::invalid_argument&){threw=true;}
    CHECK(threw);
}

// What a shot does (#437): it does not move P. The JPEG was made with P (level confirmed) or, when the cheap check refused P, with the condition's
// own position (G4); P, its source and its serial stay, the live C stays drawn with P, nothing is asked for, and the sentence and the log say the
// record's difference at the seam. A result at a level whose mapping the live C did not draw (G1 to G3), or of another condition, is refused.
void AfterCapture(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    const Pose live_pose{0.3,-0.2,0.5,1.5,-1.0,0.0};
    rig.PlaceFirst(live_pose);
    const auto live=rig.runtime->Status();
    const auto before_plan=rig.runtime->CurrentPlan();
    const ex::RegisteredMapping p{live_pose,{},std::nullopt};
    ex::RegisteredMapping jpeg{Pose{0.31,-0.12,0.52,2.25,-1.125,0.0},ex::SurfacePlane{3.5,0.0015,-0.0025},std::nullopt};
    ex::ParallaxProfile profile;
    profile.q_px={0.0,0.5,0.0};profile.row_spacing_px=10;profile.a_px=4;profile.l_px=8;
    jpeg.parallax=profile;
    CHECK(!rig.runtime->ApplyCapture(p,"confirmed",std::string(64,'9'),0.5));   // not for this condition
    for(const char* level:{"G1","G2","G3"})CHECK(!rig.runtime->ApplyCapture(jpeg,level,kSha,0.5));
    CHECK(rig.runtime->Status().placement.serial==live.placement.serial && rig.runtime->Status().placement.source==LivePlacementSource::auto_start &&
        !rig.runtime->Status().placement.capture && rig.Lines("C live_placement_after_capture ")==0);
    CHECK(rig.runtime->ApplyCapture(p,"confirmed",kSha,std::nullopt,live.placement.serial,0.5));
    auto status=rig.runtime->Status();
    CHECK(status.placement.source==LivePlacementSource::auto_start && status.placement.serial==live.placement.serial && SameNine(status.placement.mapping,p));
    CHECK(status.placement.capture && status.placement.capture->made_with_placement && status.placement.capture->difference_px==0.5 && !status.placement.capture->layer_two_dropped);
    CHECK(Contains(status.state_text,"ライブで決めていた位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 0.5 px 違います）。ライブの位置は変えていません") &&
        !Contains(status.state_text,"撮影の後の自動調整") && !Contains(status.state_text,"移しました") && !Contains(status.state_text,"局所の補正") &&
        Contains(status.state_text,"［自動調整］"));
    // The table on the screen stays P's: no new bake and nothing asked for.
    CHECK(rig.runtime->CurrentPlan()==before_plan && rig.runtime->DrawnWithPlacement(before_plan) && rig.jobs.size()==1);
    for(int k=0;k<100;++k){const auto idle=rig.Pass();CHECK(!idle.job_ran && !idle.rebaked);}
    CHECK(rig.runtime->CurrentPlan()==before_plan && rig.jobs.size()==1 && rig.runtime->Status().placement.serial==live.placement.serial);
    // The live C's mapping IS the JPEG's: B's table of the plan in force is the maker's mapping (the one the JPEG is made with) for P, scaled to the
    // live view, at every sample of C.
    {
        const auto drawn=rig.runtime->CurrentPlan();
        const auto& condition=rig.condition.condition;
        const auto& parameters=rig.condition.profile.parameters;
        const cr::PoseModel model(parameters.camera_b);
        const auto maker=ex::RegisteredDocumentOutputToCamera(condition.raster,parameters.camera_a,parameters.camera_b,model,p,condition.seam.column);
        const double pitch=25.4/condition.raster.dpi;
        double worst=0;int n=0,moved=0;
        if(drawn)for(std::uint32_t y=0;y<drawn->output_height;y+=3)for(std::uint32_t x=0;x<drawn->output_width;x+=3){
            const render::Point at{(drawn->grid.left_mm+(x+.5)*drawn->grid.pitch_mm-condition.raster.region_um.left/1000.0)/pitch-.5,
                (drawn->grid.top_mm+(y+.5)*drawn->grid.pitch_mm-condition.raster.region_um.top/1000.0)/pitch-.5};
            render::Point raw{},got{},fixed_b{};
            if(!maker(at,raw) || !drawn->mapped->camera_b({double(x),double(y)},got))continue;
            const render::Point want{raw.x*drawn->scale_x,raw.y*drawn->scale_y};
            worst=std::max(worst,std::hypot(want.x-got.x,want.y-got.y));++n;
            if(rig.plan.mapped->camera_b({double(x),double(y)},fixed_b) && std::hypot(fixed_b.x-got.x,fixed_b.y-got.y)>0.5)++moved;
        }
        std::cerr<<"info the live C's table against the JPEG's maker: "<<n<<" samples, worst "<<worst<<" C px, "<<moved<<" samples away from the condition's table\n";
        CHECK(n>100 && worst<1e-6 && moved>100);
    }
    // The log: what the shot did, once, with P, the level and the record's difference; P is not logged again (it did not change).
    CHECK(rig.Lines("C live_placement_after_capture ")==1 && Contains(rig.LogText(),"C live_placement_after_capture serial="+std::to_string(live.placement.serial)+" level=confirmed ") &&
        Contains(rig.LogText(),"before_source=auto-start") && Contains(rig.LogText(),LivePlacementFields(p,"before_")) &&
        Contains(rig.LogText(),LivePlacementLayerTwoFields(false,std::nullopt)+" seam_difference_px="+LivePlacementNumber(0.5)+" "));
    CHECK(rig.Lines("C live_placement serial=")==1);
    // G4: the cheap check refused P, the JPEG has the condition's own position; the live C keeps P and says so, with the difference.
    const ex::RegisteredMapping condition_position{Pose{},{},std::nullopt};
    CHECK(rig.runtime->ApplyCapture(condition_position,"G4",kSha,std::nullopt,std::nullopt,1.25));
    (void)rig.Pass();
    status=rig.runtime->Status();
    CHECK(Contains(status.state_text,"JPEG は条件の位置で作りました。ライブは決めた位置のままです（ライブの位置は、撮った写真から測った位置と継ぎ目で最大 1.25 px 違います）") &&
        !Contains(status.state_text,"移しました") && !Contains(status.state_text,"局所の補正"));
    CHECK(SameNine(rig.runtime->CurrentPlan()->live->baked,p) && SameNine(status.placement.mapping,p) && status.placement.serial==live.placement.serial && rig.jobs.size()==1);
    CHECK(Contains(rig.LogText(),"level=G4 ") && Contains(rig.LogText(),"layer_two_dropped=0 layer_two_max_px=0 seam_difference_px="+LivePlacementNumber(1.25)+" "));
    // A record with no difference: the sentence says the estimate could not be used, and the log has no number.
    CHECK(rig.runtime->ApplyCapture(p,"confirmed",kSha));
    CHECK(Contains(rig.runtime->Status().state_text,"ライブで決めていた位置で JPEG を作りました（自動では測れませんでした）"));
    // What the runtime is given reaches the machine's note and the sentence: the estimate was beyond the condition's ranges (so that no difference is
    // given), and the pitch of the JPEG's pixels (for the mm).
    CHECK(rig.runtime->ApplyCapture(p,"confirmed",kSha,std::nullopt,std::nullopt,std::nullopt,0.0,true));
    CHECK(rig.runtime->Status().placement.capture && rig.runtime->Status().placement.capture->difference_beyond_range && !rig.runtime->Status().placement.capture->difference_px);
    CHECK(Contains(rig.runtime->Status().state_text,"ライブで決めていた位置で JPEG を作りました（撮った写真から測った位置は条件の範囲の外で、継ぎ目の差は出していません）。ライブの位置は変えていません") &&
        !Contains(rig.runtime->Status().state_text,"自動では測れませんでした"));
    CHECK(rig.runtime->ApplyCapture(p,"confirmed",kSha,std::nullopt,std::nullopt,2.0,0.25,false));
    CHECK(rig.runtime->Status().placement.capture && !rig.runtime->Status().placement.capture->difference_beyond_range && rig.runtime->Status().placement.capture->difference_pitch_mm==0.25);
    CHECK(Contains(rig.runtime->Status().state_text,"ライブで決めていた位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 2 px、約 0.5 mm 違います）。ライブの位置は変えていません"));
    // The button after a shot is a new estimate; it replaces P and what was said of the shot.
    rig.script={Estimate(Pose{0.2,0,0.4,2.0,0,0})};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    (void)rig.Pass();
    CHECK(rig.runtime->Status().placement.source==LivePlacementSource::auto_button && !rig.runtime->Status().placement.capture);
}

// A shot before any plan exists keeps P; a runtime that begins from the carried machine draws P into its own plan, with no estimate, and still says
// what the shot did.
void AfterCaptureCarried(){
    Rig first;
    if(!Usable(first)){Check(false,"plan");return;}
    const ex::RegisteredMapping condition{Pose{},{},std::nullopt};
    CHECK(first.runtime->ApplyCapture(condition,"G4",kSha,std::nullopt,std::nullopt,0.5));
    auto status=first.runtime->Status();
    CHECK(status.placement.capture && status.placement.capture->difference_px==0.5 && status.placement.source==LivePlacementSource::fixed_condition &&
        Contains(status.state_text,"ライブで見ていた条件の位置で JPEG を作りました（撮った写真から測った位置とは、継ぎ目で最大 0.5 px 違います）"));
    const auto carried=first.runtime->PlacementMachine();
    Rig next(true,Pose{},ex::MountOrientation::normal,carried);
    CHECK(next.runtime->Status().placement.source==LivePlacementSource::fixed_condition && next.runtime->Status().placement.activity==LivePlacementActivity::idle);
    next.runtime->PublishBase(next.plan);
    status=next.runtime->Status();
    CHECK(status.placement.capture && status.placement.capture->difference_px==0.5 && Contains(status.state_text,"最大 0.5 px 違います"));
    const auto pass=next.Pass();
    CHECK(!pass.job_ran && next.jobs.empty() && SameNine(next.runtime->Status().placement.mapping,condition));
}

// A position carried from a session before that cannot be drawn into this plan: the sentence says so and the plan in force stays; no retry.
void CaptureCannotBeDrawn(){
    Rig rig(true,Pose{},ex::MountOrientation::normal,EstimatedAt(ex::RegisteredMapping{Pose{0,0,0.4,3000.0,0.0,0.0},{},std::nullopt}));
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    const auto bad=rig.Pass();
    CHECK(!bad.job_ran && !bad.rebaked && bad.rebake_failed);
    const auto status=rig.runtime->Status();
    CHECK(status.bake_failed && Contains(status.state_text,"推定した位置ではCを描けませんでした") && !rig.runtime->CurrentPlan());
    for(int k=0;k<50;++k){const auto again=rig.Pass();CHECK(!again.rebaked && !again.rebake_failed);}
    CHECK(rig.runtime->Status().rebake_failures==1);
    // The next estimate clears it.
    rig.script={Estimate(Pose{0,0,0.4,2.0,0.0,0.0})};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    CHECK(rig.Pass().rebaked && !rig.runtime->Status().bake_failed);
}

// ---- Hand steps, the freeze of a pair capture and the order of a pass (#437 stage 2) ----
ex::HandCounts H(int a=0,int b=0,int c=0){return ex::HandCounts{a,b,c};}   // (a brace list does not go through the CHECK macro)
// The check of a hand step in the test's own arithmetic (d px along the seam is d / 16 mm of tx; the real checks are tested in m2_confirmed_position_contracts).
ex::RegisteredMapping SolvedByHand(const ex::RegisteredMapping& base,const ex::HandCounts& total){
    const auto v=ex::HandValuesOf(total);
    ex::RegisteredMapping out=base;
    out.pose.tx_mm=base.pose.tx_mm+v.seam_dx_px/16.0;
    out.pose.ty_mm=base.pose.ty_mm+v.seam_dy_px/16.0;
    out.pose.rz_deg=base.pose.rz_deg+v.rotation_deg;
    return out;
}
void ConnectTestChecks(Rig& rig){
    rig.hand_check=[&rig](const ex::RegisteredMapping& base,const ex::HandCounts& total){
        rig.hand_checks.emplace_back(base,total);
        LiveHandCheck out;out.status=LiveHandCheck::Status::accepted;out.mapping=SolvedByHand(base,total);return out;
    };
}
std::shared_ptr<const FixedPreviewPlan> Drawn(const Rig& rig){return rig.runtime->CurrentPlan()?rig.runtime->CurrentPlan():rig.runtime->BasePlan();}

// A hand press on the runtime: the position waits, the worker bakes it, P becomes it once drawn, and the screen's table is P itself. The sum is solved from
// the position before the first press; a press before the one before was drawn replaces it; a sum that comes back to 0 goes back to what it was.
void HandStepOnTheRuntime(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    ConnectTestChecks(rig);
    const Pose estimate{0.3,-0.2,0.5,1.5,-1.0,0.0};
    rig.PlaceFirst(estimate);
    const auto estimated=rig.runtime->Status().placement;
    CHECK(rig.runtime->DrawnWithPlacement(Drawn(rig)));
    const auto jobs=rig.jobs.size();
    // The press: accepted, and P is not moved until it has been drawn.
    auto result=rig.runtime->HandStep(H(12,0,0),Drawn(rig),true);
    CHECK(result.outcome==LiveHandOutcome::accepted && result.total==H(12,0,0) && !result.withdrew_estimate);
    auto status=rig.runtime->Status();
    CHECK(SameNine(status.placement.mapping,estimated.mapping) && status.placement.serial==estimated.serial && status.placement.hand_wanted==H(12,0,0));
    CHECK(rig.hand_checks.size()==1 && SameNine(rig.hand_checks[0].first,estimated.mapping) && rig.hand_checks[0].second==H(12,0,0));
    const auto held=rig.runtime->CurrentPlan();
    // A press before the one before it was drawn: the sum of both, solved from the same base.
    CHECK(rig.runtime->HandStep(H(4,0,0),Drawn(rig),true).outcome==LiveHandOutcome::accepted);
    CHECK(rig.hand_checks.size()==2 && SameNine(rig.hand_checks[1].first,estimated.mapping) && rig.hand_checks[1].second==H(16,0,0));
    auto pass=rig.Pass();
    CHECK(!pass.job_ran && pass.rebaked && rig.jobs.size()==jobs && rig.runtime->CurrentPlan()!=held);
    status=rig.runtime->Status();
    const auto by_hand=SolvedByHand(estimated.mapping,H(16,0,0));
    CHECK(status.placement.source==LivePlacementSource::manual && SameNine(status.placement.mapping,by_hand) && status.placement.serial==estimated.serial+1);
    CHECK(status.placement.hand_entered==H(16,0,0) && status.placement.base_source==LivePlacementSource::auto_start && !status.placement.hand_wanted);
    CHECK(rig.runtime->CurrentPlan() && SameNine(rig.runtime->CurrentPlan()->live->baked,by_hand));   // what C draws is P itself, to the bit
    CHECK(rig.runtime->DrawnWithPlacement(Drawn(rig)) && !rig.runtime->DrawnWithPlacement(held));
    CHECK(Contains(rig.LogText(),"C live_placement serial="+std::to_string(status.placement.serial)+" source=manual "+LivePlacementFields(by_hand)+" condition_sha256="+kSha+
        " drawn=1 "+LivePlacementCameraFields()+" base_source=auto-start "+LivePlacementManualFields(H(16,0,0))+" quality_accepted=0"));
    CHECK(Contains(rig.LogText(),"C live_hand_step result=accepted delta_seam_dx_counts=4"));
    // The screen was not drawn with P (the plan that was drawn before the bake): the press is refused, and so is a press while Live is stopped.
    const auto before=rig.runtime->Status().placement;
    CHECK(rig.runtime->HandStep(H(4,0,0),held,true).outcome==LiveHandOutcome::refused_not_drawn);
    CHECK(rig.runtime->HandStep(H(4,0,0),Drawn(rig),false).outcome==LiveHandOutcome::refused_stopped);
    CHECK(rig.runtime->HandStep(H(4,0,0),nullptr,true).outcome==LiveHandOutcome::refused_not_drawn);
    CHECK(rig.runtime->HandStep(H(),Drawn(rig),true).outcome==LiveHandOutcome::refused_zero);
    status=rig.runtime->Status();
    CHECK(status.placement.serial==before.serial && SameNine(status.placement.mapping,before.mapping) && !status.placement.hand_wanted && rig.hand_checks.size()==2);
    CHECK(Contains(rig.LogText(),"C live_hand_step result=not-drawn") && Contains(rig.LogText(),"C live_hand_step result=stopped"));
    // The sum comes back to 0: P goes back to the estimate it was, with its source, and no hand mark stays; nothing is checked for it.
    const auto checked=rig.hand_checks.size();
    result=rig.runtime->HandStep(H(-16,0,0),Drawn(rig),true);
    CHECK(result.outcome==LiveHandOutcome::accepted && result.returned_to_base && rig.hand_checks.size()==checked);
    pass=rig.Pass();
    CHECK(pass.rebaked);
    status=rig.runtime->Status();
    CHECK(status.placement.source==LivePlacementSource::auto_start && SameNine(status.placement.mapping,estimated.mapping) && !status.placement.hand_entered && status.placement.hand_returned);
    CHECK(SameNine(rig.runtime->CurrentPlan()->live->baked,estimated.mapping) && status.placement.serial==estimated.serial+2);
    // Many passes with the frames changing do not move a hand position.
    CHECK(rig.runtime->HandStep(H(0,0,4),Drawn(rig),true).outcome==LiveHandOutcome::accepted);
    (void)rig.Pass();
    const auto fixed=rig.runtime->Status().placement;
    for(int k=0;k<300;++k){
        rig.a=Textured(kW,kH,static_cast<unsigned>(k)*2+1);rig.b=Textured(kW,kH,static_cast<unsigned>(k)*2+2);
        (void)rig.Pass();
    }
    status=rig.runtime->Status();
    CHECK(status.placement.serial==fixed.serial && SameNine(status.placement.mapping,fixed.mapping) && rig.jobs.size()==jobs && status.placement.source==LivePlacementSource::manual);
}

// A press withdraws what was asked for: before the first estimate of the session ran, and while an estimate runs.
void HandStepWithdrawsTheEstimateOnTheRuntime(){
    {
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        ConnectTestChecks(rig);
        rig.runtime->PublishBase(rig.plan);
        CHECK(rig.runtime->Status().placement.activity==LivePlacementActivity::requested);
        const auto result=rig.runtime->HandStep(H(12,0,0),rig.runtime->BasePlan(),true);
        CHECK(result.outcome==LiveHandOutcome::accepted && result.withdrew_estimate);
        rig.script={Estimate(Pose{0.9,0,0,0,0,0})};
        for(int k=0;k<5;++k)(void)rig.Pass();
        const auto status=rig.runtime->Status();
        CHECK(rig.jobs.empty() && status.placement.source==LivePlacementSource::manual && status.placement.base_source==LivePlacementSource::fixed_condition);
        CHECK(status.placement.activity==LivePlacementActivity::idle && status.placement.counters.jobs==0);
        // The button asks again.
        CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto again=rig.Pass();
        CHECK(again.job_ran && rig.jobs.size()==1 && rig.runtime->Status().placement.source==LivePlacementSource::auto_button && !rig.runtime->Status().placement.hand_entered);
    }
    {
        // An estimate that runs while the press is made: its result is dropped.
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        ConnectTestChecks(rig);
        rig.runtime->PublishBase(rig.plan);
        std::shared_ptr<const FixedPreviewPlan> drawn=rig.runtime->BasePlan();
        LiveHandResult during{};
        rig.estimator=[&](const LiveJob& job,const render::BgrImage&,const render::BgrImage&){
            rig.jobs.push_back(job);
            during=rig.runtime->HandStep(H(12,0,0),drawn,true);
            return Estimate(Pose{0.9,0,0,0,0,0});
        };
        const auto pass=rig.Pass();
        CHECK(pass.job_ran && pass.accept==LiveAcceptKind::discarded_stale && during.outcome==LiveHandOutcome::accepted && during.withdrew_estimate);
        const auto status=rig.runtime->Status();
        CHECK(status.placement.source==LivePlacementSource::manual && status.placement.mapping.pose.rx_deg==0.0 && status.placement.counters.placed==0);
        CHECK(status.placement.activity==LivePlacementActivity::idle);
    }
}

// A press whose check runs while the estimate's position is checked, accepted and baked (the window's gate lets the estimate's check in first and the
// press's after it): the press still wins. While the press is checked, the estimate's position is neither baked nor drawn; the press is accepted against
// P, withdraws the estimate, and P becomes P and the one step. The pass runs inside the check of the press, the order the gate gives. A press that is
// refused (outside the envelope, a check that throws, a pair capture that came meanwhile) leaves the estimate to the passes after it: it is not held
// for ever.
void HandStepWinsOverTheEstimateThatIsChecked(){
    const Pose first{0.3,-0.2,0.5,1.5,-1.0,0.0},second{0.31,-0.2,0.5,1.0,-1.0,0.0};
    const ex::RegisteredMapping estimated{second,{},std::nullopt};
    enum class Answer {accept,refuse,thrown,capture};
    const auto race=[&](Answer answer){
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        rig.PlaceFirst(first);
        const auto before=rig.runtime->Status().placement;
        const auto held=rig.runtime->CurrentPlan();
        CHECK(held && SameNine(held->live->baked,before.mapping));
        CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        rig.script={Estimate(second)};
        int inside=0;
        LivePassResult inner;
        std::optional<LiveCaptureBegin> begin;
        rig.hand_check=[&](const ex::RegisteredMapping& base,const ex::HandCounts& total){
            ++inside;
            inner=rig.runtime->RunPass(rig.frames,rig.estimator);   // the estimate is checked and accepted while the press is checked
            if(answer==Answer::capture)begin=rig.runtime->BeginCapture(Drawn(rig));
            if(answer==Answer::thrown)throw std::runtime_error("the check of the press failed");
            LiveHandCheck out;
            if(answer==Answer::refuse){out.status=LiveHandCheck::Status::refused_envelope;out.exceeded={"position"};return out;}
            out.status=LiveHandCheck::Status::accepted;out.mapping=SolvedByHand(base,total);return out;
        };
        const auto result=rig.runtime->HandStep(H(12,0,0),Drawn(rig),true);
        CHECK(inside==1 && inner.job_ran && inner.accept==LiveAcceptKind::applied);
        // While the press was checked, the estimate's position was not baked and P did not move.
        CHECK(!inner.rebaked && rig.runtime->CurrentPlan()==held && rig.runtime->Status().placement.serial==before.serial);
        if(answer==Answer::accept){
            CHECK(result.outcome==LiveHandOutcome::accepted && result.withdrew_estimate && result.total==H(12,0,0));
            const auto pass=rig.Pass();
            CHECK(!pass.job_ran && pass.rebaked);
            const auto status=rig.runtime->Status();
            const auto by_hand=SolvedByHand(before.mapping,H(12,0,0));
            CHECK(status.placement.source==LivePlacementSource::manual && status.placement.base_source==LivePlacementSource::auto_start && SameNine(status.placement.mapping,by_hand));
            CHECK(status.placement.serial==before.serial+1 && status.placement.hand_entered==H(12,0,0) && status.placement.counters.placed==before.counters.placed);
            CHECK(status.placement.activity==LivePlacementActivity::idle && rig.runtime->CurrentPlan() && SameNine(rig.runtime->CurrentPlan()->live->baked,by_hand));
            CHECK(!SameNine(rig.runtime->CurrentPlan()->live->baked,estimated) && !Contains(rig.LogText(),"source=auto-button"));
            // Nothing moves the hand position afterwards.
            for(int k=0;k<20;++k){const auto idle=rig.Pass();CHECK(!idle.job_ran && !idle.rebaked);}
            CHECK(rig.runtime->Status().placement.serial==status.placement.serial && SameNine(rig.runtime->Status().placement.mapping,by_hand));
            return;
        }
        if(answer==Answer::capture){
            // The capture took P as it was drawn and dropped the estimate's position; once it ends with no JPEG, the request it kept runs and is drawn.
            CHECK(result.outcome==LiveHandOutcome::refused_capturing && begin && begin->admission==LiveCaptureAdmission::accepted && begin->dropped_pending);
            CHECK(begin && begin->grant && begin->grant->serial==before.serial && SameNine(begin->grant->mapping,before.mapping));
            CHECK(!rig.Pass().rebaked && rig.runtime->CurrentPlan()==held);
            rig.runtime->EndCapture();
            rig.script={Estimate(second)};
        }else{
            CHECK(result.outcome==(answer==Answer::refuse?LiveHandOutcome::refused_envelope:LiveHandOutcome::refused_error));
        }
        // The estimate is drawn by the next pass: it was held only while the press was checked.
        const auto pass=rig.Pass();
        CHECK(pass.rebaked);
        const auto status=rig.runtime->Status();
        CHECK(status.placement.source==LivePlacementSource::auto_button && SameNine(status.placement.mapping,estimated) && status.placement.serial==before.serial+1);
        CHECK(!status.placement.hand_entered && rig.runtime->CurrentPlan() && SameNine(rig.runtime->CurrentPlan()->live->baked,estimated));
    };
    race(Answer::accept);
    race(Answer::refuse);
    race(Answer::thrown);
    race(Answer::capture);
}

// A press whose check begins while the estimate's position is being baked (the bake takes long): the table that was baked is not taken, the press wins,
// and P becomes P and the one step. The press runs on its own thread and is held inside its check until the pass is over; the worker's stop is the
// seam where it is started (the stop in the bake, see CaptureDuringTheBakeKeepsP).
void HandStepWinsOverTheEstimateThatIsBaked(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
    const auto before=rig.runtime->Status().placement;
    const auto held=rig.runtime->CurrentPlan();
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const ex::RegisteredMapping estimated{Pose{0.31,-0.2,0.5,1.0,-1.0,0.0},{},std::nullopt};
    rig.script={Estimate(estimated.pose)};
    std::promise<void> entered,go;
    auto entered_future=entered.get_future();
    const auto go_future=go.get_future().share();
    rig.hand_check=[&](const ex::RegisteredMapping& base,const ex::HandCounts& total){
        entered.set_value();
        go_future.wait();
        LiveHandCheck out;out.status=LiveHandCheck::Status::accepted;out.mapping=SolvedByHand(base,total);return out;
    };
    std::thread press;
    LiveHandResult result;
    const auto dropped_bakes=rig.runtime->Status().rebakes_dropped;
    int calls=0;
    const std::function<bool()> stop=[&]{
        if(++calls==4){   // before the job (1), after it (2), before the bake (3), in the bake (4)
            press=std::thread([&]{result=rig.runtime->HandStep(H(12,0,0),held,true);});
            entered_future.wait();
        }
        return false;
    };
    const auto pass=rig.runtime->RunPass(rig.frames,rig.estimator,stop);
    go.set_value();
    if(press.joinable())press.join();
    CHECK(calls==4 && pass.job_ran && pass.accept==LiveAcceptKind::applied);
    CHECK(!pass.rebaked && rig.runtime->CurrentPlan()==held && rig.runtime->Status().placement.serial==before.serial);
    CHECK(rig.runtime->Status().rebakes_dropped==dropped_bakes+1);   // the estimate's table was baked and not taken
    CHECK(result.outcome==LiveHandOutcome::accepted && result.withdrew_estimate);
    CHECK(rig.Pass().rebaked);
    const auto status=rig.runtime->Status();
    const auto by_hand=SolvedByHand(before.mapping,H(12,0,0));
    CHECK(status.placement.source==LivePlacementSource::manual && SameNine(status.placement.mapping,by_hand) && status.placement.serial==before.serial+1);
    CHECK(rig.runtime->CurrentPlan() && SameNine(rig.runtime->CurrentPlan()->live->baked,by_hand) && !SameNine(rig.runtime->CurrentPlan()->live->baked,estimated));
    CHECK(status.placement.counters.placed==before.counters.placed && !Contains(rig.LogText(),"source=auto-button"));
}

// The order of the first pass of a session that begins with a request that was left: P is drawn before the estimate runs, and a bake that fails does
// not stop the estimate.
void PIsDrawnBeforeTheEstimate(){
    Rig first;
    if(!Usable(first)){Check(false,"plan");return;}
    const Pose pose{0.3,-0.2,0.5,1.5,-1.0,0.0};
    first.PlaceFirst(pose);
    CHECK(first.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto carried=first.runtime->PlacementMachine();   // P is the estimate, and the button's request is left
    CHECK(carried.Activity()==LivePlacementActivity::requested);
    {
        Rig next(true,Pose{},ex::MountOrientation::normal,carried);
        ConnectTestChecks(next);
        next.runtime->PublishBase(next.plan);
        CHECK(!next.runtime->DrawnWithPlacement(next.runtime->BasePlan()) && next.runtime->Status().placement.activity==LivePlacementActivity::requested);
        // Until P is drawn: a pair capture and a hand press are refused, and nothing changes.
        const auto before=next.runtime->Status().placement;
        CHECK(next.runtime->BeginCapture(next.runtime->BasePlan()).admission==LiveCaptureAdmission::not_drawn);
        CHECK(next.runtime->HandStep(H(12,0,0),next.runtime->BasePlan(),true).outcome==LiveHandOutcome::refused_not_drawn);
        CHECK(next.runtime->Status().placement.serial==before.serial && !next.runtime->Status().placement.capturing);
        next.script={Estimate(Pose{0.1,0,0,0.5,0,0})};
        const auto pass=next.Pass();
        CHECK(pass.rebaked && pass.job_ran && next.jobs.size()==1);
        const auto log=next.LogText();
        const auto rebake=log.find("C live_rebake"),job=log.find("C live_registration job=");
        CHECK(rebake!=std::string::npos && job!=std::string::npos && rebake<job);   // P is on the screen before the estimate runs
        CHECK(next.runtime->Status().placement.source==LivePlacementSource::auto_button);
    }
    // Then a press that comes after P is drawn and before the estimate is begun wins: the left request is withdrawn.
    {
        Rig next(true,Pose{},ex::MountOrientation::normal,carried);
        ConnectTestChecks(next);
        next.runtime->PublishBase(next.plan);
        next.ready=false;   // no pair of frames: the estimate waits
        const auto pass=next.Pass();
        CHECK(!pass.job_ran && pass.rebaked && next.runtime->DrawnWithPlacement(Drawn(next)));
        CHECK(next.runtime->HandStep(H(12,0,0),Drawn(next),true).outcome==LiveHandOutcome::accepted);
        next.ready=true;next.script={Estimate(Pose{0.1,0,0,0.5,0,0})};
        for(int k=0;k<5;++k)(void)next.Pass();
        CHECK(next.jobs.empty() && next.runtime->Status().placement.source==LivePlacementSource::manual && next.runtime->Status().placement.counters.jobs==carried.Counters().jobs);
    }
    // P that cannot be drawn: the bake fails, and the estimate that was left runs all the same.
    {
        auto bad_first=EstimatedAt(ex::RegisteredMapping{Pose{0,0,0.4,3000.0,0.0,0.0},{},std::nullopt});
        CHECK(bad_first.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        Rig next(true,Pose{},ex::MountOrientation::normal,bad_first);
        next.runtime->PublishBase(next.plan);
        next.script={Estimate(Pose{0.1,0,0,0.5,0,0})};
        const auto pass=next.Pass();
        CHECK(pass.rebake_failed && pass.job_ran && next.jobs.size()==1 && next.runtime->Status().placement.source==LivePlacementSource::auto_button);
        const auto log=next.LogText();
        CHECK(log.find("C live_rebake")<log.find("C live_registration job="));
    }
}

// The position of an estimate passes the cheap check before it is drawn; one that fails it decides nothing.
void EstimateIsCheckedBeforeItIsDrawn(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    std::vector<ex::RegisteredMapping> asked;
    rig.mapping_check=[&](const ex::RegisteredMapping& mapping){
        asked.push_back(mapping);
        return mapping.pose.tx_mm>2.0?std::vector<std::string>{std::string(kLivePositionSeamOutsideOverlapReason)}:std::vector<std::string>{};
    };
    const auto serial=rig.runtime->Status().placement.serial;
    rig.script={Estimate(Pose{0.3,-0.2,0.5,2.5,-1.0,0.0})};
    auto pass=rig.Pass();
    CHECK(pass.job_ran && pass.accept==LiveAcceptKind::kept_previous && !pass.rebaked && asked.size()==1 && !asked[0].parallax);
    auto status=rig.runtime->Status();
    CHECK(status.placement.serial==serial && status.placement.source==LivePlacementSource::fixed_condition && status.placement.outcome==LivePlacementOutcomeKind::not_decided);
    CHECK(status.placement.last_failure.front()==std::string(kLivePositionSeamOutsideOverlapReason) && Contains(status.state_text,"継ぎ目が重なりの外に出ます") && !rig.runtime->CurrentPlan());
    CHECK(Contains(rig.LogText(),"position_check=seam-outside-overlap") && rig.runtime->Status().placement.counters.not_decided==1);
    for(int k=0;k<50;++k)CHECK(!rig.Pass().job_ran);   // no retry
    // A position that passes is drawn as before.
    rig.script={Estimate(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0})};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    pass=rig.Pass();
    CHECK(pass.accept==LiveAcceptKind::applied && pass.rebaked && asked.size()==2 && rig.runtime->Status().placement.source==LivePlacementSource::auto_button);
    // A check that throws: the estimate decides nothing, with its own reason.
    rig.mapping_check=[](const ex::RegisteredMapping&)->std::vector<std::string>{throw std::runtime_error("the check failed");};
    rig.script={Estimate(Pose{0.3,-0.2,0.5,1.0,-1.0,0.0})};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto before=rig.runtime->Status().placement;
    pass=rig.Pass();
    status=rig.runtime->Status();
    CHECK(pass.accept==LiveAcceptKind::kept_previous && status.placement.last_failure.front()==std::string(kLivePositionCheckFailedReason) && status.placement.serial==before.serial);
    // An estimate that is not usable is not checked.
    asked.clear();rig.mapping_check=[&](const ex::RegisteredMapping& mapping){asked.push_back(mapping);return std::vector<std::string>{};};
    rig.script={Unusable("too-dark")};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    (void)rig.Pass();
    CHECK(asked.empty());
}

// A pair capture on the runtime: what it is given is P as it is drawn; the position that waited is dropped and its bake commits nothing; the estimate
// that was asked for stays asked for and runs once if no JPEG comes; the button and a hand press are refused meanwhile.
void CaptureFreezesTheRuntime(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    ConnectTestChecks(rig);
    rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
    const auto drawn_p=rig.runtime->Status().placement;
    CHECK(rig.runtime->HandStep(H(12,0,0),Drawn(rig),true).outcome==LiveHandOutcome::accepted);   // waits to be drawn
    const auto wanted=rig.runtime->PlacementMachine().WantedSerial();
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto begin=rig.runtime->BeginCapture(Drawn(rig));
    CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.dropped_pending && begin.grant && SameNine(begin.grant->mapping,drawn_p.mapping) && begin.grant->serial==drawn_p.serial);
    CHECK(begin.grant->source==LivePlacementSource::auto_start && !begin.grant->hand_entered);
    CHECK(rig.runtime->PlacementMachine().WantedSerial()==wanted+1 && rig.runtime->Status().placement.capturing);
    // The worker passes while the capture is requested: no job, no bake of what was dropped, P is the one that was given.
    const auto jobs=rig.jobs.size();
    for(int k=0;k<20;++k){const auto pass=rig.Pass();CHECK(!pass.job_ran && !pass.rebaked);}
    auto status=rig.runtime->Status();
    CHECK(rig.jobs.size()==jobs && SameNine(status.placement.mapping,drawn_p.mapping) && status.placement.serial==drawn_p.serial && !status.placement.hand_wanted);
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::capturing);
    CHECK(rig.runtime->HandStep(H(4,0,0),Drawn(rig),true).outcome==LiveHandOutcome::refused_capturing);
    CHECK(rig.runtime->BeginCapture(Drawn(rig)).admission==LiveCaptureAdmission::already_capturing);
    CHECK(Contains(rig.LogText(),"C live_capture_request admission=accepted serial="+std::to_string(drawn_p.serial)+" source=auto-start dropped_pending=1"));
    // No JPEG: P is free, and the request that was kept runs once.
    rig.runtime->EndCapture();
    rig.script={Estimate(Pose{0.31,-0.2,0.5,1.0,-1.0,0.0})};
    const auto pass=rig.Pass();
    CHECK(pass.job_ran && pass.accept==LiveAcceptKind::applied && rig.jobs.size()==jobs+1 && rig.runtime->Status().placement.source==LivePlacementSource::auto_button);
    // A JPEG made with P itself: P, its source and its serial stay; the capture is over; the request that was kept is gone.
    const auto now=rig.runtime->Status().placement;
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto grant=rig.runtime->BeginCapture(Drawn(rig)).grant;
    CHECK(grant && grant->serial==now.serial);
    CHECK(rig.runtime->ApplyCapture(now.mapping,"confirmed",kSha,std::nullopt,grant->serial,0.5));
    status=rig.runtime->Status();
    CHECK(status.placement.serial==now.serial && status.placement.source==LivePlacementSource::auto_button && SameNine(status.placement.mapping,now.mapping) && !status.placement.capturing);
    CHECK(status.placement.activity==LivePlacementActivity::idle && status.placement.capture && status.placement.capture->level=="confirmed");
    CHECK(Contains(rig.LogText(),"C live_placement_after_capture serial="+std::to_string(now.serial)+" level=confirmed before_source=auto-button") && Contains(rig.LogText(),"seam_difference_px=0.5 "));
    for(int k=0;k<20;++k){const auto idle=rig.Pass();CHECK(!idle.job_ran && !idle.rebaked);}
    // A hand position stays by hand when the JPEG fell to the condition's position.
    CHECK(rig.runtime->HandStep(H(0,12,0),Drawn(rig),true).outcome==LiveHandOutcome::accepted);
    (void)rig.Pass();
    const auto hand=rig.runtime->Status().placement;
    const auto hand_grant=rig.runtime->BeginCapture(Drawn(rig)).grant;
    CHECK(hand_grant && hand_grant->source==LivePlacementSource::manual && hand_grant->hand_entered==H(0,12,0) && hand_grant->base_source==LivePlacementSource::auto_button);
    CHECK(rig.runtime->ApplyCapture(ex::RegisteredMapping{Pose{},{},std::nullopt},"G4",kSha,std::nullopt,hand_grant->serial));
    status=rig.runtime->Status();
    CHECK(status.placement.source==LivePlacementSource::manual && SameNine(status.placement.mapping,hand.mapping) && status.placement.serial==hand.serial && status.placement.hand_entered==H(0,12,0));
    CHECK(!rig.Pass().rebaked && SameNine(rig.runtime->CurrentPlan()->live->baked,hand.mapping));   // the live view is still at the hand position
}

// A pair capture that is requested while the worker bakes a position that waits: the bake runs with no lock, and the request comes after the
// worker read what to bake and before it took the result. What the capture was given (P and its serial) is what stays, and the table that the
// bake made for the position that was dropped is not taken. The worker's stop is the seam where the request is put: it is asked with no lock held
// right before the bake. `at` is which call of the stop that is (the count is checked, so a change of the pass's order fails here, not silently).
void CaptureDuringTheBakeKeepsP(){
    const auto race=[](bool by_hand,int at){
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        ConnectTestChecks(rig);
        rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
        const auto drawn_p=rig.runtime->Status().placement;
        const auto held=rig.runtime->CurrentPlan();
        CHECK(held && SameNine(held->live->baked,drawn_p.mapping));
        if(by_hand)CHECK(rig.runtime->HandStep(H(12,0,0),Drawn(rig),true).outcome==LiveHandOutcome::accepted);
        else{
            CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
            rig.script={Estimate(Pose{0.31,-0.2,0.5,1.0,-1.0,0.0})};
        }
        const auto rebakes=rig.runtime->Status().rebakes;
        const auto dropped_bakes=rig.runtime->Status().rebakes_dropped;
        const auto placement_lines=rig.Lines("C live_placement serial=");
        int calls=0;
        std::optional<LiveCaptureBegin> begin;
        std::optional<ex::RegisteredMapping> dropped;
        const std::function<bool()> stop=[&]{
            if(++calls==at){
                dropped=rig.runtime->PlacementMachine().Wanted();   // the position that the bake is for
                begin=rig.runtime->BeginCapture(Drawn(rig));
            }
            return false;
        };
        const auto pass=rig.runtime->RunPass(rig.frames,rig.estimator,stop);
        CHECK(calls==at && begin && begin->admission==LiveCaptureAdmission::accepted && begin->grant && begin->dropped_pending);
        if(!begin || !begin->grant || !dropped)return;
        CHECK(!SameNine(*dropped,drawn_p.mapping));   // a position did wait to be baked
        CHECK(SameNine(begin->grant->mapping,drawn_p.mapping) && begin->grant->serial==drawn_p.serial);
        CHECK(by_hand || begin->dropped_estimate);
        // After the pass: P and its serial are what the capture was given, nothing waits, and the table on the screen is still baked for P.
        const auto status=rig.runtime->Status();
        CHECK(SameNine(status.placement.mapping,begin->grant->mapping) && status.placement.serial==begin->grant->serial && status.placement.capturing);
        CHECK(!status.placement.hand_wanted && !status.placement.hand_entered && status.placement.source==LivePlacementSource::auto_start);
        CHECK(!pass.rebaked && status.rebakes==rebakes && rig.runtime->CurrentPlan()==held);
        CHECK(status.rebakes_dropped==dropped_bakes+1);   // the bake ran after the request and was not taken (the race was met, not missed)
        CHECK(rig.runtime->CurrentPlan() && !SameNine(rig.runtime->CurrentPlan()->live->baked,*dropped) && rig.runtime->DrawnWithPlacement(Drawn(rig)));
        CHECK(rig.Lines("C live_placement serial=")==placement_lines && !Contains(rig.LogText(),"source=manual"));
        // The passes while the capture holds P bake nothing; the JPEG made with P is applied and P stays.
        for(int k=0;k<5;++k){const auto idle=rig.Pass();CHECK(!idle.rebaked && !idle.job_ran);}
        CHECK(rig.runtime->ApplyCapture(begin->grant->mapping,"confirmed",kSha,std::nullopt,begin->grant->serial));
        CHECK(rig.runtime->Status().placement.serial==drawn_p.serial && !rig.Pass().rebaked && rig.runtime->CurrentPlan()==held);
    };
    race(true,2);    // a hand position waits: the stop before the bake (1) and the one in the bake (2)
    race(false,4);   // an estimate was asked for: before the job (1), after it (2), before the bake (3), in the bake (4)
}

// A bake of P itself that failed: the screen is not drawn with P, so a hand press and a pair capture are refused and change nothing.
void BakeOfPFailedRefusesHandAndCapture(){
    Rig rig(true,Pose{},ex::MountOrientation::normal,EstimatedAt(ex::RegisteredMapping{Pose{0,0,0.4,3000.0,0.0,0.0},{},std::nullopt}));   // P that cannot be drawn
    if(!Usable(rig)){Check(false,"plan");return;}
    ConnectTestChecks(rig);
    rig.runtime->PublishBase(rig.plan);
    const auto held=rig.runtime->CurrentPlan();
    const auto failed=rig.Pass();
    CHECK(failed.rebake_failed && !failed.rebaked && rig.runtime->Status().bake_failed && rig.runtime->CurrentPlan()==held);
    const auto before=rig.runtime->Status().placement;
    for(const auto& drawn:{Drawn(rig),rig.runtime->BasePlan()}){
        CHECK(!rig.runtime->DrawnWithPlacement(drawn));
        CHECK(rig.runtime->HandStep(H(12,0,0),drawn,true).outcome==LiveHandOutcome::refused_not_drawn);
        const auto begin=rig.runtime->BeginCapture(drawn);
        CHECK(begin.admission==LiveCaptureAdmission::not_drawn && !begin.grant);
    }
    const auto after=rig.runtime->Status().placement;
    CHECK(rig.hand_checks.empty() && !after.capturing && after.serial==before.serial && SameNine(after.mapping,before.mapping) && !after.hand_wanted);
    CHECK(Contains(rig.LogText(),"C live_capture_request admission=not-drawn") && Contains(rig.LogText(),"C live_hand_step result=not-drawn"));
    CHECK(rig.runtime->Status().bake_failed);
}

// The result of a capture applied on the same runtime (#437): the shot does not move P, so the table that was on the screen is still P's, and a hand
// press and a pair capture made against it are admitted at once; a result at a level whose mapping the live C did not draw is refused and changes nothing.
void TableAfterTheCaptureIsStillP(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    ConnectTestChecks(rig);
    rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
    const auto old_table=rig.runtime->CurrentPlan();
    CHECK(rig.runtime->DrawnWithPlacement(old_table));
    const auto grant=rig.runtime->BeginCapture(old_table).grant;
    CHECK(grant.has_value());
    if(!grant)return;
    const ex::RegisteredMapping jpeg{Pose{0.31,-0.12,0.52,2.25,-1.125,0.0},ex::SurfacePlane{3.5,0.0015,-0.0025},std::nullopt};
    CHECK(!rig.runtime->ApplyCapture(jpeg,"G1",kSha,std::nullopt,grant->serial));
    const auto refused=rig.runtime->Status().placement;
    CHECK(refused.source==LivePlacementSource::auto_start && SameNine(refused.mapping,grant->mapping) && refused.serial==grant->serial && !refused.capturing && !refused.capture);
    const auto again=rig.runtime->BeginCapture(old_table).grant;
    CHECK(again.has_value());
    if(!again)return;
    CHECK(rig.runtime->ApplyCapture(again->mapping,"confirmed",kSha,std::nullopt,again->serial));
    const auto applied=rig.runtime->Status().placement;
    CHECK(applied.source==LivePlacementSource::auto_start && SameNine(applied.mapping,grant->mapping) && applied.serial==grant->serial && !applied.capturing);
    CHECK(rig.runtime->DrawnWithPlacement(old_table));
    const auto pass=rig.Pass();
    CHECK(!pass.rebaked && rig.runtime->CurrentPlan()==old_table);
    CHECK(rig.runtime->HandStep(H(12,0,0),old_table,true).outcome==LiveHandOutcome::accepted && rig.hand_checks.size()==1);
}

// Fourteen presses of the buttons (the two step sizes, along, across and about the axis) that come in every phase of the drawing of the position before
// them, on the real runtime: the window's rule (RouteLiveHandPress) holds a press while the position that a check of the window was given is not on the
// screen, and the sum of what was held is checked once the screen is drawn with P. Every press is in, in the order it was pressed or not (the sum does not
// depend on it), and P is the position that the sum of all fourteen gives from the position before the first press, to the bit. Without the rule, the presses
// that come after P was replaced and before the picture was drawn with it are refused as not drawn and are lost.
void BurstAcrossTheDrawWindowsOnTheRuntime(){
    struct Press {LiveHandButton button;bool fine;};
    const std::vector<Press> presses{{LiveHandButton::right,false},{LiveHandButton::right,false},{LiveHandButton::up,false},{LiveHandButton::left,false},
        {LiveHandButton::turn_clockwise,false},{LiveHandButton::down,true},{LiveHandButton::right,true},{LiveHandButton::turn_counter_clockwise,true},
        {LiveHandButton::up,true},{LiveHandButton::up,false},{LiveHandButton::left,true},{LiveHandButton::right,false},{LiveHandButton::down,false},
        {LiveHandButton::turn_counter_clockwise,false}};
    ex::HandCounts total{};
    for(const auto& press:presses)total=ex::AddHandCounts(total,LiveHandCountsOf(press.button,press.fine));
    // b = the worker's pass (bakes the position that waits, and P is replaced by it), w = the window draws with the plan in force and the next tick enters what was held
    const std::string script="p" "p" "b" "p" "w" "p" "p" "b" "p" "b" "w" "p" "b" "p" "p" "w" "p" "b" "p" "w" "p" "b" "p" "p" "b" "w";
    struct Result {unsigned refused_not_drawn{0},held{0},starts{0};std::optional<ex::HandCounts> entered;ex::RegisteredMapping placement;bool bases_were_the_estimate{true};std::string log;};
    const auto run=[&](bool hold)->std::pair<Result,ex::RegisteredMapping>{
        Rig rig;
        Result out;
        if(!Usable(rig)){Check(false,"plan");return {out,{}};}
        ConnectTestChecks(rig);
        rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
        const auto estimate=rig.runtime->Status().placement.mapping;
        auto drawn=Drawn(rig);
        ex::HandCounts held{};unsigned held_presses=0;size_t next=0;
        bool mark=false;   // the window's mark: a check of the window was accepted and the screen is not drawn with its position yet
        const auto enter=[&](const ex::HandCounts& delta){
            ++out.starts;
            const auto outcome=rig.runtime->HandStep(delta,drawn,true).outcome;
            if(outcome==LiveHandOutcome::accepted)mark=true;
            if(outcome==LiveHandOutcome::refused_not_drawn)++out.refused_not_drawn;
        };
        const auto tick=[&]{   // AdvanceLiveHand: a run that waits starts once nothing waits to be drawn and the screen is drawn with P
            const auto status=rig.runtime->Status();
            if(!status.placement.hand_wanted && rig.runtime->DrawnWithPlacement(drawn))mark=false;
            if(held_presses && !status.placement.hand_wanted && rig.runtime->DrawnWithPlacement(drawn)){
                const auto sum=held;held={};held_presses=0;
                if(!sum.IsZero())enter(sum);
            }
        };
        for(const char step:script){
            if(step=='p' && next<presses.size()){
                const auto delta=LiveHandCountsOf(presses[next].button,presses[next].fine);++next;
                const auto status=rig.runtime->Status();
                LiveHandPressContext context;
                context.busy=false;context.hand_wanted=status.placement.hand_wanted.has_value();context.drawn=rig.runtime->DrawnWithPlacement(drawn);
                if(context.drawn && !context.hand_wanted)mark=false;
                context.hand_undrawn=mark;
                context.bake_failed=status.bake_failed;context.capturing=status.placement.capturing;context.live_running=true;
                if(hold && RouteLiveHandPress(context)==LiveHandPressRoute::queue){held=ex::AddHandCounts(held,delta);++held_presses;++out.held;}
                else enter(delta);
            }else if(step=='b')(void)rig.Pass();
            else if(step=='w'){drawn=Drawn(rig);tick();}
        }
        for(int i=0;i<4 && (held_presses || rig.runtime->Status().placement.hand_wanted || !rig.runtime->DrawnWithPlacement(drawn));++i){
            (void)rig.Pass();drawn=Drawn(rig);tick();
        }
        const auto status=rig.runtime->Status();
        out.entered=status.placement.hand_entered;out.placement=status.placement.mapping;out.log=rig.LogText();
        for(const auto& call:rig.hand_checks)if(!SameNine(call.first,estimate))out.bases_were_the_estimate=false;
        return {out,SolvedByHand(estimate,total)};
    };
    {
        const auto result=run(true);
        const auto& out=result.first;
        CHECK(out.held>0 && out.refused_not_drawn==0 && !Contains(out.log,"C live_hand_step result=not-drawn"));
        CHECK(out.entered && *out.entered==total);                   // every press is in the sum
        CHECK(SameNine(out.placement,result.second));                // P is what the sum gives from the position before the first press, to the bit
        CHECK(out.bases_were_the_estimate);                          // no press built on the result of the one before
        CHECK(Contains(out.log,"source=manual") && Contains(out.log,"C live_hand_step result=accepted"));
    }
    {
        const auto result=run(false);   // the window that starts a check at once
        const auto& out=result.first;
        CHECK(out.refused_not_drawn>0 && Contains(out.log,"C live_hand_step result=not-drawn"));
        CHECK(!out.entered || !(*out.entered==total));
        CHECK(!SameNine(out.placement,result.second));
    }
}

// An estimate's position is drawn (the machine took it as P) and a press comes before the picture is drawn with it: the press was made against the picture
// before the estimate, so the window does not wait for it (no check of the window gave P this position; RouteLiveHandPress says start): the machine refuses it as
// not drawn, nothing is held, and once the picture is drawn nothing of the press is applied on top of the estimate.
void PressBeforeAnEstimateIsDrawnIsNotStackedOnIt(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    ConnectTestChecks(rig);
    rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
    const auto old_table=rig.runtime->CurrentPlan();
    CHECK(rig.runtime->DrawnWithPlacement(old_table));
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const Pose second{0.31,-0.2,0.5,1.0,-1.0,0.0};
    rig.script={Estimate(second)};
    const auto pass=rig.Pass();
    CHECK(pass.job_ran && pass.rebaked);
    const auto placed=rig.runtime->Status().placement;
    CHECK(placed.source==LivePlacementSource::auto_button && SameNine(placed.mapping,ex::RegisteredMapping{second,{},std::nullopt}));
    // the screen is still drawn with the table of the position before the estimate
    CHECK(!rig.runtime->DrawnWithPlacement(old_table));
    LiveHandPressContext context;
    context.busy=false;context.hand_wanted=placed.hand_wanted.has_value();context.drawn=rig.runtime->DrawnWithPlacement(old_table);
    context.hand_undrawn=false;   // no check of the window was accepted: the window did not give P this position
    context.bake_failed=rig.runtime->Status().bake_failed;context.capturing=placed.capturing;context.live_running=true;
    CHECK(RouteLiveHandPress(context)==LiveHandPressRoute::start);   // not queue: the press is not held to be added on top of the estimate
    CHECK(rig.runtime->HandStep(H(12,0,0),old_table,true).outcome==LiveHandOutcome::refused_not_drawn);
    CHECK(rig.hand_checks.empty() && Contains(rig.LogText(),"C live_hand_step result=not-drawn"));
    // the picture is drawn with the estimate: P is the estimate, with no hand mark, and the press left nothing behind
    const auto drawn=Drawn(rig);
    CHECK(rig.runtime->DrawnWithPlacement(drawn));
    const auto after=rig.runtime->Status().placement;
    CHECK(after.source==LivePlacementSource::auto_button && !after.hand_entered && !after.hand_wanted && SameNine(after.mapping,placed.mapping) && after.serial==placed.serial);
    for(int k=0;k<5;++k)(void)rig.Pass();
    CHECK(rig.hand_checks.empty() && !rig.runtime->Status().placement.hand_entered && SameNine(rig.runtime->Status().placement.mapping,placed.mapping));
    // a press made against the picture that is drawn now is entered, on the estimate
    CHECK(rig.runtime->HandStep(H(12,0,0),drawn,true).outcome==LiveHandOutcome::accepted && rig.hand_checks.size()==1 && SameNine(rig.hand_checks.back().first,placed.mapping));
}

// A stop that comes while a job runs: the job did not estimate anything for this session (the request stays, and the next start continues it once),
// so its position is not checked (the check of a full-size position takes a moment) and nothing is decided, even when the estimator returned a position.
void StopDuringTheJobSkipsTheCheck(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
    int checked=0;
    rig.mapping_check=[&](const ex::RegisteredMapping&){++checked;return std::vector<std::string>{};};
    CHECK(rig.runtime->RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto before=rig.runtime->Status().placement;
    bool stopped=false;
    rig.estimator=[&](const LiveJob& job,const render::BgrImage&,const render::BgrImage&){
        rig.jobs.push_back(job);
        stopped=true;   // the window stops Live while the estimate runs; the estimator itself did not see it
        return Estimate(Pose{0.31,-0.2,0.5,1.0,-1.0,0.0});
    };
    const auto pass=rig.runtime->RunPass(rig.frames,rig.estimator,[&]{return stopped;});
    CHECK(pass.job_ran && pass.accept==LiveAcceptKind::discarded_stale && !pass.rebaked && checked==0);
    auto status=rig.runtime->Status();
    CHECK(status.placement.activity==LivePlacementActivity::requested && status.placement.ask==LiveEstimateAsk::button && status.placement.counters.not_decided==0);
    CHECK(status.placement.counters.released==before.counters.released+1 && status.placement.serial==before.serial && SameNine(status.placement.mapping,before.mapping));
    CHECK(rig.Lines("C live_registration job=")==1);   // the job of the first session only: a stopped job writes no line
    // The next start continues it once, and then its position is checked.
    stopped=false;
    const auto next=rig.runtime->RunPass(rig.frames,rig.estimator,[&]{return false;});
    CHECK(next.job_ran && next.accept==LiveAcceptKind::applied && checked==1 && rig.runtime->Status().placement.source==LivePlacementSource::auto_button);
}

// The same calls give the same sentences and plans.
void Determinism(){
    std::vector<std::string> first,second;
    for(auto* texts:{&first,&second}){
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        rig.runtime->PublishBase(rig.plan);
        rig.script={Estimate(Pose{0.2,0,0.4,2.0,0.0,0.0}),Estimate(Pose{0.2,0,0.4,2.1,0.0,0.0}),Unusable("too-few-points")};
        for(int k=0;k<4;++k){
            if(k>0)(void)rig.runtime->RequestEstimate(LiveEstimateAsk::button);
            (void)rig.Pass();
            const auto status=rig.runtime->Status();
            texts->push_back(status.state_text+"|"+status.orientation_line+"|"+std::to_string(status.rebakes)+"|"+std::to_string(status.placement.serial));
        }
    }
    CHECK(first==second && !first.empty());
}

// The worker thread: passes until stopped; one job for the start and one for each press, however long it runs; no estimate after the stop;
// the count of workers returns to 0.
void Thread(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    std::atomic<int> calls{0};
    std::atomic<bool> halted{false};
    LiveRegistrationRuntime::Config config;
    config.base_pose=Pose{};config.live_enabled=true;config.condition_sha256=kSha;
    LiveRegistrationRuntime runtime(config,rig.condition.profile.parameters);
    runtime.PublishBase(rig.plan);
    LiveFrameSource frames;
    frames.ready=[]{return true;};
    frames.snapshot=[&](render::BgrImage& x,render::BgrImage& y){x=rig.a;y=rig.b;return true;};
    const LiveEstimator estimator=[&](const LiveJob& job,const render::BgrImage&,const render::BgrImage&){
        ++calls;
        return Estimate(Pose{0,0,0.4,2.0+(job.id%2)*3.0,0.0,0.0});
    };
    const auto wait_for=[&](auto ready){
        const auto until=std::chrono::steady_clock::now()+10000ms;
        while(!ready() && std::chrono::steady_clock::now()<until)std::this_thread::sleep_for(2ms);
        return ready();
    };
    {
        std::jthread worker([&](std::stop_token stop){runtime.Work(stop,[&]{return halted.load();},frames,estimator,5ms);});
        // Concurrent readers: the loop of C and the window. The plan they get is always a complete one of the same size.
        bool consistent=true;
        const auto read=[&](std::chrono::milliseconds span){
            const auto until=std::chrono::steady_clock::now()+span;
            while(std::chrono::steady_clock::now()<until){
                const auto status=runtime.Status();
                const auto current=runtime.CurrentPlan();
                const auto base=runtime.BasePlan();
                if(current){
                    consistent=consistent && current->output_width==base->output_width && current->output_height==base->output_height && current->mapped && current->live;
                    const auto picture=RenderFixedPreview(*current,rig.a,rig.b);
                    consistent=consistent && picture.image.width==base->output_width;
                }
                consistent=consistent && !status.state_text.empty() && !status.orientation_line.empty();
                std::this_thread::sleep_for(3ms);
            }
        };
        CHECK(wait_for([&]{return runtime.Status().placement.source==LivePlacementSource::auto_start;}));
        read(600ms);
        CHECK(calls.load()==1);   // the follow-up that used to run every half second does not
        CHECK(runtime.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        CHECK(wait_for([&]{return runtime.Status().placement.source==LivePlacementSource::auto_button;}));
        read(600ms);
        Check(consistent,"readers see complete plans and sentences while the worker bakes");
        CHECK(calls.load()==2 && runtime.WorkersRunning()==1);
        halted=true;
    }
    CHECK(runtime.WorkersRunning()==0);
    const int stopped=calls.load();
    std::this_thread::sleep_for(100ms);
    CHECK(calls.load()==stopped && stopped==2);
    CHECK(runtime.Status().rebakes==2 && runtime.Status().placement.counters.jobs==2);
    // request_stop alone ends it as well.
    halted=false;
    {
        std::jthread worker([&](std::stop_token stop){runtime.Work(stop,[]{return false;},frames,estimator,5ms);});
        std::this_thread::sleep_for(60ms);
        worker.request_stop();
    }
    CHECK(runtime.WorkersRunning()==0 && calls.load()==2);
}

// An exception inside a pass does not end the worker and is logged once.
void WorkerSurvives(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    std::atomic<int> asked{0};
    LiveFrameSource frames;
    frames.ready=[&]()->bool{++asked;throw std::runtime_error("ready failed");};
    frames.snapshot=[](render::BgrImage&,render::BgrImage&){return false;};
    std::atomic<bool> halted{false};
    {
        std::jthread worker([&](std::stop_token stop){rig.runtime->Work(stop,[&]{return halted.load();},frames,rig.estimator,2ms);});
        std::this_thread::sleep_for(100ms);
        CHECK(rig.runtime->WorkersRunning()==1);
        halted=true;
    }
    CHECK(asked.load()>=3 && rig.runtime->WorkersRunning()==0);
    size_t lines=0;for(const auto& line:rig.log)if(Contains(line,"pass_failure=ready failed"))++lines;
    CHECK(lines==1);
}

void Rejects(){
    bool threw=false;
    try{LiveRegistrationRuntime runtime(LiveRegistrationRuntime::Config{},MakeCondition(true,Pose{},ex::MountOrientation::normal).profile.parameters);}
    catch(const std::invalid_argument&){threw=true;}
    CHECK(threw);   // no condition sha
    Rig rig;
    threw=false;
    try{(void)rig.runtime->RunPass(rig.frames,LiveEstimator{});}catch(const std::invalid_argument&){threw=true;}
    CHECK(threw);
    threw=false;
    try{(void)MakeLiveEstimator(nullptr,kLiveTrackerDesignDraft,ConnectedLiveEstimatorEntrance());}catch(const std::invalid_argument&){threw=true;}
    CHECK(threw);
    threw=false;
    try{(void)MakeLiveEstimator([]{return std::shared_ptr<const FixedPreviewPlan>();},kLiveTrackerDesignDraft,nullptr);}catch(const std::invalid_argument&){threw=true;}
    CHECK(threw);
    threw=false;
    try{LiveRegistrationRuntime::Config config;config.condition_sha256=kSha;config.base_pose=Pose{std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0};
        LiveRegistrationRuntime runtime(config,MakeCondition(true,Pose{},ex::MountOrientation::normal).profile.parameters);}
    catch(const std::invalid_argument&){threw=true;}
    CHECK(threw);   // a base pose that is not finite
}

// The live mouth (LiveAppliedSurfaceOf) on the inputs the product makes from the plan in force: the estimator made by MakeLiveEstimator is
// given an entrance that only keeps its inputs, so camera A's centre, the plane origin, B's model and the raster are the product's, not
// rebuilt here. The planes are made up and rounded.
//  (a1) the applied plane has a slope across the width of +0;
//  (a2) a plane with a slope across the width comes back changed; one without it keeps its height and its slope along the seam bit for bit;
//  (a3) on every row of the seam column the two planes put B's document point at the same place (1e-9 mm), with the product's
//       RegisteredDisplacement on the condition's raster;
//  (a4) away from the seam they do not (printed only, no line), nor does the product's measure over the seam rows say more than rounding;
//  (j)  a plane that turns away from camera A across the seam (|g_x lambda| >= 1) is refused with std::invalid_argument.
bool SameBits(double a,double b){std::uint64_t x{},y{};std::memcpy(&x,&a,sizeof x);std::memcpy(&y,&b,sizeof y);return x==y;}
void AppliedSurfaceAtTheSeam(){
    Rig rig;
    if(!Usable(rig)){Check(false,"plan");return;}
    rig.runtime->PublishBase(rig.plan);
    const auto plan=rig.runtime->BasePlan();
    std::optional<LiveEstimatorInputs> got;
    const auto estimator=MakeLiveEstimator([&]{return plan;},rig.runtime->Design(),[&](const LiveEstimatorInputs& in){got=in;return LiveEstimatorNotConnected(in);});
    LiveJob job;
    job.kind=LiveJobKind::full;
    (void)estimator(job,rig.a,rig.b);
    CHECK(got.has_value() && got->model_b!=nullptr && plan && plan->live);
    if(!got || !got->model_b || !plan || !plan->live)return;
    const auto& in=*got;
    // The lambda that the product's inputs give, read only to tell whether a plane can be turned (|g_x lambda| < 1).
    const double lambda=cr::SeamLineLambda(in.centre_a,in.surface_origin_mm);
    std::cerr<<std::setprecision(17)<<"info seam line lambda "<<lambda<<'\n';
    const Pose pose{0.125,-0.0625,0.25,1.5,-0.75,0.5};
    const ex::SurfacePlane tilted_low{-120.0,0.035,0.009},tilted_high{39.9,0.035,0.009},level{-120.0,0.0,0.009},level_negative_zero{-120.0,-0.0,0.009};
    const auto frame=cr::FrameOfRaster(in.raster);
    for(const auto& estimated:{tilted_low,tilted_high,level,level_negative_zero}){
        CHECK(std::abs(estimated.slope_x*lambda)<1);
        const auto applied=LiveAppliedSurfaceOf(in,estimated);
        CHECK(applied.slope_x==0 && !std::signbit(applied.slope_x));   // (a1)
        if(estimated.slope_x!=0){
            CHECK(!(SameBits(applied.h0_mm,estimated.h0_mm) && SameBits(applied.slope_x,estimated.slope_x) && SameBits(applied.slope_y,estimated.slope_y)));   // (a2)
        }else{
            CHECK(SameBits(applied.h0_mm,estimated.h0_mm) && SameBits(applied.slope_y,estimated.slope_y));   // (a2)
        }
        // (a3) every row of the seam column, in document mm.
        double seam_mm=0;
        for(std::uint32_t y=0;y<in.raster.height_pixels;++y){
            const auto a=cr::RegisteredDisplacement(*in.model_b,frame,in.centre_a,in.surface_origin_mm,pose,applied,static_cast<double>(in.seam_column),static_cast<double>(y));
            const auto e=cr::RegisteredDisplacement(*in.model_b,frame,in.centre_a,in.surface_origin_mm,pose,estimated,static_cast<double>(in.seam_column),static_cast<double>(y));
            seam_mm=std::max(seam_mm,std::hypot(a.x-e.x,a.y-e.y)*frame.pitch_mm);
        }
        CHECK(seam_mm<=1e-9);
        // (a4) the first and the last column, and the product's measure at the seam (output px of the condition's raster).
        double edge_mm=0;
        for(const double x:{0.0,static_cast<double>(in.raster.width_pixels-1)})
            for(const double y:{0.0,static_cast<double>(in.raster.height_pixels-1)}){
                const auto a=cr::RegisteredDisplacement(*in.model_b,frame,in.centre_a,in.surface_origin_mm,pose,applied,x,y);
                const auto e=cr::RegisteredDisplacement(*in.model_b,frame,in.centre_a,in.surface_origin_mm,pose,estimated,x,y);
                edge_mm=std::max(edge_mm,std::hypot(a.x-e.x,a.y-e.y)*frame.pitch_mm);
            }
        const double measured_px=LiveSeamMappingDifferenceOutputPx(*plan,ex::RegisteredMapping{pose,applied,std::nullopt},ex::RegisteredMapping{pose,estimated,std::nullopt});
        std::cerr<<"info applied surface h0 "<<estimated.h0_mm<<" gx "<<estimated.slope_x<<": seam "<<seam_mm<<" mm, first and last column "<<edge_mm
            <<" mm, LiveSeamMappingDifferenceOutputPx "<<measured_px<<" px\n";
    }
    // (j)
    const ex::SurfacePlane away{-120.0,-50.0,0.009};
    CHECK(away.slope_x*lambda>=1);
    REJECT(LiveAppliedSurfaceOf(in,away));
    std::cerr<<std::fixed;
}
}

// One line of the log is one line: a control character becomes a space, a message that may hold a path is withheld, and a plain message is kept.
void LogSafeText(){
    CHECK(LiveLogSafeText("a\nb\r\tc")=="a b  c");
    CHECK(LiveLogSafeText(std::string("x\x01y\x7fz",5))=="x y z");
    // What UTF-8 writes in several bytes: a C1 control character (both ends of C2 80 to C2 9F, and the next line C2 85) and the line and
    // paragraph separators (E2 80 A8, E2 80 A9). Every byte becomes a space.
    CHECK(LiveLogSafeText("p\xc2\x80" "q\xc2\x85" "r\xc2\x9f" "s")=="p  q  r  s");
    CHECK(LiveLogSafeText("p\xe2\x80\xa8" "q\xe2\x80\xa9" "r")=="p   q   r");
    // Their neighbours are kept: U+00A0 (C2 A0), U+2027 and U+202A (E2 80 A7, E2 80 AA), and a sequence that the end of the text cuts.
    CHECK(LiveLogSafeText("p\xc2\xa0" "q\xe2\x80\xa7" "r\xe2\x80\xaa" "s")=="p\xc2\xa0" "q\xe2\x80\xa7" "r\xe2\x80\xaa" "s");
    CHECK(LiveLogSafeText("p\xc2")=="p\xc2");
    CHECK(LiveLogSafeText("p\xe2\x80")=="p\xe2\x80");
    CHECK(LiveLogSafeText("no pixel was drawn")=="no pixel was drawn");
    CHECK(LiveLogSafeText("C:\\folder\nfile")=="(message withheld: it may hold a path)");
    CHECK(LiveLogSafeText(std::string(201,'a'))=="(message withheld: it may hold a path)");
}

// ---- A position corrected from the photos (#437) ----
// The nine numbers of two positions, compared as bytes (memcmp): -0 and +0 differ here.
bool NineBits(const ex::RegisteredMapping& a,const ex::RegisteredMapping& b){
    const double x[9]{a.pose.rx_deg,a.pose.ry_deg,a.pose.rz_deg,a.pose.tx_mm,a.pose.ty_mm,a.pose.tz_percent,a.surface.h0_mm,a.surface.slope_x,a.surface.slope_y};
    const double y[9]{b.pose.rx_deg,b.pose.ry_deg,b.pose.rz_deg,b.pose.tx_mm,b.pose.ty_mm,b.pose.tz_percent,b.surface.h0_mm,b.surface.slope_x,b.surface.slope_y};
    return std::memcmp(x,y,sizeof x)==0;
}
const Pose kEstimatePose{0.3,-0.2,0.5,1.5,-1.0,0.0};
const ex::RegisteredMapping kCorrected{Pose{0.31,-0.2,0.5,1.0,-1.0,0.0},{},std::nullopt};                  // a position that can be drawn
const ex::RegisteredMapping kCorrectedNotDrawn{Pose{0,0,0.4,3000.0,0.0,0.0},{},std::nullopt};             // B pushed out of the overlap: no table
// P placed by the start estimate and drawn, a pair capture given P, and the capture's JPEG remade with `corrected` (the level photo-corrected, the
// serial it was given recorded). Returns P as it was drawn when the shutter was pressed.
std::optional<LivePlacementView> ShotCorrectedTo(Rig& rig,const ex::RegisteredMapping& corrected){
    rig.PlaceFirst(kEstimatePose);
    const auto placed=rig.runtime->Status().placement;
    const auto begin=rig.runtime->BeginCapture(Drawn(rig));
    CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant && begin.grant->serial==placed.serial);
    if(!begin.grant)return std::nullopt;
    CHECK(rig.runtime->ApplyCapture(corrected,std::string(kLiveCapturePhotoCorrectedLevel),kSha,std::nullopt,begin.grant->serial));
    return placed;
}

// The window applies the shot's result and starts Live again at once: the runtime of the next session of the same condition is made from the machine of
// the one that took the position (PlacementMachine(), as the window carries it). Its first pass bakes the corrected position with no estimate: P is that
// position to the bit, the source after-capture, the serial the next one, the line of P says it once, and the next pair capture is given it. A bake that
// fails drops it: P, its source and its serial stay, the view says that the JPEG was made with a position the live C does not draw, one line gives the
// reason, and the next pass draws P again, so that a pair capture is admitted with P. In neither case does the position wait after the pass.
void PhotoCorrectionIsDrawnInTheSessionAfterTheShot(){
    {
        Rig first;
        if(!Usable(first)){Check(false,"plan");return;}
        const auto placed=ShotCorrectedTo(first,kCorrected);
        if(!placed)return;
        const auto taken=first.runtime->Status().placement;
        CHECK(taken.photo_corrected_wanted && NineBits(*taken.photo_corrected_wanted,kCorrected) && taken.serial==placed->serial && NineBits(taken.mapping,placed->mapping));
        CHECK(taken.source==LivePlacementSource::auto_start && !taken.photo_corrected_not_drawn);
        CHECK(first.Lines("C live_photo_correction taken=")==1 && Contains(first.LogText(),"C live_photo_correction taken=1 answer=accepted given_serial="+std::to_string(placed->serial)+" "+
            LivePlacementFields(kCorrected)+" condition_sha256="+kSha+" quality_accepted=0"));
        Rig next(true,Pose{},ex::MountOrientation::normal,first.runtime->PlacementMachine());
        int estimates=0;
        next.estimator=[&](const LiveJob&,const render::BgrImage&,const render::BgrImage&){++estimates;return Unusable("not-to-be-called");};
        next.runtime->PublishBase(next.plan);
        CHECK(next.runtime->Status().placement.photo_corrected_wanted.has_value() && next.Lines("C live_photo_correction_dropped")==0);
        CHECK(next.runtime->BeginCapture(next.runtime->BasePlan()).admission==LiveCaptureAdmission::not_drawn);   // not admitted until it is drawn
        const auto pass=next.Pass();
        CHECK(!pass.job_ran && pass.rebaked && !pass.rebake_failed && estimates==0);
        const auto drawn=next.runtime->Status().placement;
        CHECK(NineBits(drawn.mapping,kCorrected) && drawn.source==LivePlacementSource::after_capture && drawn.serial==placed->serial+1);
        CHECK(!drawn.photo_corrected_wanted && !drawn.photo_corrected_not_drawn && !drawn.capture && drawn.counters.photo_corrections_drawn==placed->counters.photo_corrections_drawn+1);
        CHECK(next.runtime->CurrentPlan() && NineBits(next.runtime->CurrentPlan()->live->baked,kCorrected));
        CHECK(next.Lines("C live_placement serial=")==1 && Contains(next.LogText(),"C live_placement serial="+std::to_string(placed->serial+1)+" source=after-capture "+
            LivePlacementFields(kCorrected)+" condition_sha256="+kSha+" drawn=1"));
        CHECK(next.Lines("C live_photo_correction_dropped")==0 && Contains(next.runtime->Status().state_text,"撮影の後の位置で描いています"));
        const auto grant=next.runtime->BeginCapture(Drawn(next)).grant;
        CHECK(grant && NineBits(grant->mapping,kCorrected) && grant->serial==placed->serial+1 && grant->source==LivePlacementSource::after_capture);
    }
    {
        Rig first;
        if(!Usable(first)){Check(false,"plan");return;}
        const auto placed=ShotCorrectedTo(first,kCorrectedNotDrawn);
        if(!placed)return;
        Rig next(true,Pose{},ex::MountOrientation::normal,first.runtime->PlacementMachine());
        next.runtime->PublishBase(next.plan);
        const auto wanted_serial=next.runtime->PlacementMachine().WantedSerial();
        const auto failed=next.Pass();
        CHECK(!failed.job_ran && failed.rebake_failed && !failed.rebaked && next.jobs.empty());
        auto status=next.runtime->Status();
        CHECK(NineBits(status.placement.mapping,placed->mapping) && status.placement.serial==placed->serial && status.placement.source==LivePlacementSource::auto_start);
        CHECK(status.placement.photo_corrected_not_drawn && !status.placement.photo_corrected_wanted && status.placement.counters.photo_corrections_not_drawn==1 && !status.bake_failed);
        CHECK(next.Lines("C live_photo_correction_dropped")==1 && Contains(next.LogText(),"C live_photo_correction_dropped reason=bake-failed wanted_serial="+std::to_string(wanted_serial)+
            " serial="+std::to_string(placed->serial)+" source=auto-start quality_accepted=0"));
        // The next pass draws P again, and a pair capture is admitted with it.
        CHECK(next.Pass().rebaked && next.runtime->DrawnWithPlacement(Drawn(next)));
        const auto grant=next.runtime->BeginCapture(Drawn(next)).grant;
        CHECK(grant && NineBits(grant->mapping,placed->mapping) && grant->serial==placed->serial);
        CHECK(next.Lines("C live_photo_correction_dropped")==1);
    }
}

// What drops a position corrected from the photos that waits, and what does not. The window cannot start the worker of the session
// (DropWaitingCorrection("worker-start-failed")): only that kind of wait is dropped, and only once; an estimate's position, a hand step's, a request and
// nothing at all are left as they are, with no line. A second session of the same condition that begins before it is drawn drops it (session-again);
// another condition drops it with everything else (condition-changed), and then nothing is said of a capture the live C does not draw. The return to
// automatic goes back to the position before the hand steps, bit for bit, and refuses when nothing was entered by hand.
void PhotoCorrectionIsDropped(){
    // (i) the worker could not be started
    {
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        ConnectTestChecks(rig);
        const auto placed=ShotCorrectedTo(rig,kCorrected);
        if(!placed)return;
        CHECK(rig.runtime->ReturnToAutomatic(Drawn(rig),true).outcome==LiveHandOutcome::refused_not_drawn);   // refused while it waits
        const auto wanted_serial=rig.runtime->PlacementMachine().WantedSerial();
        rig.runtime->DropWaitingCorrection("worker-start-failed");
        const auto status=rig.runtime->Status().placement;
        CHECK(!status.photo_corrected_wanted && status.photo_corrected_not_drawn && status.serial==placed->serial && NineBits(status.mapping,placed->mapping) && status.source==LivePlacementSource::auto_start);
        CHECK(rig.Lines("C live_photo_correction_dropped")==1 && Contains(rig.LogText(),"C live_photo_correction_dropped reason=worker-start-failed wanted_serial="+std::to_string(wanted_serial)+
            " serial="+std::to_string(placed->serial)+" source=auto-start quality_accepted=0"));
        rig.runtime->DropWaitingCorrection("worker-start-failed");   // nothing waits any more
        CHECK(rig.Lines("C live_photo_correction_dropped")==1);
        const auto grant=rig.runtime->BeginCapture(Drawn(rig)).grant;
        CHECK(grant && NineBits(grant->mapping,placed->mapping) && grant->serial==placed->serial);
    }
    // (ii) an estimate's position that waits, a request, and a hand step's position that waits: nothing changes
    {
        LivePlacementMachine machine;
        machine.BeginSession(kSha,Pose{},true);
        const auto job=machine.BeginJob();
        CHECK(job && machine.Accept(*job,Estimate(kEstimatePose))==LivePlacementMachine::AcceptKind::pending_draw);
        Rig rig(true,Pose{},ex::MountOrientation::normal,machine);
        if(!Usable(rig)){Check(false,"plan");return;}
        const auto before=rig.runtime->PlacementMachine();
        CHECK(before.PendingIsEstimate());
        rig.runtime->DropWaitingCorrection("worker-start-failed");
        const auto after=rig.runtime->PlacementMachine();
        CHECK(after.PendingIsEstimate() && after.WantedSerial()==before.WantedSerial() && after.Serial()==before.Serial() && NineBits(after.Wanted(),before.Wanted()));
        CHECK(!after.View().photo_corrected_not_drawn && rig.Lines("C live_photo_correction_dropped")==0);
    }
    {
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        CHECK(rig.runtime->Status().placement.activity==LivePlacementActivity::requested);
        rig.runtime->DropWaitingCorrection("worker-start-failed");
        CHECK(rig.runtime->Status().placement.activity==LivePlacementActivity::requested && !rig.runtime->Status().placement.photo_corrected_not_drawn && rig.Lines("C live_photo_correction_dropped")==0);
    }
    {
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        ConnectTestChecks(rig);
        rig.PlaceFirst(kEstimatePose);
        CHECK(rig.runtime->HandStep(H(12,0,0),Drawn(rig),true).outcome==LiveHandOutcome::accepted);
        const auto before=rig.runtime->PlacementMachine();
        rig.runtime->DropWaitingCorrection("worker-start-failed");
        const auto after=rig.runtime->PlacementMachine();
        CHECK(after.View().hand_wanted==H(12,0,0) && after.WantedSerial()==before.WantedSerial() && NineBits(after.Wanted(),before.Wanted()));
        CHECK(!after.View().photo_corrected_not_drawn && rig.Lines("C live_photo_correction_dropped")==0);
    }
    // (iii) nothing waits
    {
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        rig.PlaceFirst(kEstimatePose);
        const auto before=rig.runtime->PlacementMachine();
        rig.runtime->DropWaitingCorrection("worker-start-failed");
        const auto after=rig.runtime->PlacementMachine();
        CHECK(!after.HasPending() && after.WantedSerial()==before.WantedSerial() && after.Serial()==before.Serial() && !after.View().photo_corrected_not_drawn);
        CHECK(rig.Lines("C live_photo_correction_dropped")==0);
    }
    // Two sessions of the same condition with no bake between them, and another condition.
    {
        Rig first;
        if(!Usable(first)){Check(false,"plan");return;}
        const auto placed=ShotCorrectedTo(first,kCorrected);
        if(!placed)return;
        const auto carried=first.runtime->PlacementMachine();
        const auto wanted_serial=carried.WantedSerial();
        Rig once(true,Pose{},ex::MountOrientation::normal,carried);
        CHECK(once.runtime->Status().placement.photo_corrected_wanted.has_value() && once.Lines("C live_photo_correction_dropped")==0);
        Rig twice(true,Pose{},ex::MountOrientation::normal,once.runtime->PlacementMachine());
        auto status=twice.runtime->Status().placement;
        CHECK(!status.photo_corrected_wanted && status.photo_corrected_not_drawn && status.serial==placed->serial && NineBits(status.mapping,placed->mapping));
        CHECK(twice.Lines("C live_photo_correction_dropped")==1 && Contains(twice.LogText(),"C live_photo_correction_dropped reason=session-again wanted_serial="+std::to_string(wanted_serial)+
            " serial="+std::to_string(placed->serial)+" source=auto-start quality_accepted=0"));
        Rig other(true,Pose{0.1,0,0,0,0,0},ex::MountOrientation::normal,carried,std::string(64,'9'));
        status=other.runtime->Status().placement;
        CHECK(!status.photo_corrected_wanted && !status.photo_corrected_not_drawn && status.source==LivePlacementSource::fixed_condition && !status.capture);
        CHECK(other.Lines("C live_photo_correction_dropped")==1 && Contains(other.LogText(),"C live_photo_correction_dropped reason=condition-changed wanted_serial="+std::to_string(wanted_serial)+" "));
    }
    // A capture of another condition, a serial that is not P's and a hand-set P: not taken, with the machine's answer in the line.
    {
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        rig.PlaceFirst(kEstimatePose);
        const auto serial=rig.runtime->Status().placement.serial;
        CHECK(!rig.runtime->ApplyCapture(kCorrected,std::string(kLiveCapturePhotoCorrectedLevel),kSha,std::nullopt,serial+1));
        CHECK(!rig.runtime->ApplyCapture(kCorrected,std::string(kLiveCapturePhotoCorrectedLevel),kSha,std::nullopt,std::nullopt));
        CHECK(Contains(rig.LogText(),"C live_photo_correction taken=0 answer=other-serial given_serial="+std::to_string(serial+1)+" "+LivePlacementFields(kCorrected)));
        CHECK(Contains(rig.LogText(),"C live_photo_correction taken=0 answer=no-serial given_serial=none "));
        CHECK(!rig.runtime->Status().placement.photo_corrected_wanted && rig.runtime->Status().placement.serial==serial);
    }
    // The return to automatic.
    {
        Rig rig;
        if(!Usable(rig)){Check(false,"plan");return;}
        ConnectTestChecks(rig);
        rig.PlaceFirst(kEstimatePose);
        const auto before=rig.runtime->Status().placement;
        CHECK(rig.runtime->HandStep(H(12,0,0),Drawn(rig),true).outcome==LiveHandOutcome::accepted);
        (void)rig.Pass();
        CHECK(rig.runtime->HandStep(H(0,4,0),Drawn(rig),true).outcome==LiveHandOutcome::accepted);
        (void)rig.Pass();
        CHECK(rig.runtime->Status().placement.source==LivePlacementSource::manual && rig.runtime->Status().placement.hand_entered==H(12,4,0));
        const auto checked=rig.hand_checks.size();
        const auto back=rig.runtime->ReturnToAutomatic(Drawn(rig),true);
        CHECK(back.outcome==LiveHandOutcome::accepted && back.returned_to_base && rig.hand_checks.size()==checked);
        CHECK(rig.Pass().rebaked);
        const auto status=rig.runtime->Status().placement;
        CHECK(NineBits(status.mapping,before.mapping) && status.source==LivePlacementSource::auto_start && status.serial==before.serial+3 && !status.hand_entered && status.hand_returned);
        CHECK(rig.runtime->CurrentPlan() && NineBits(rig.runtime->CurrentPlan()->live->baked,before.mapping));
        CHECK(Contains(rig.LogText(),"C live_return_to_automatic result=accepted delta_seam_dx_counts=-12 delta_seam_dy_counts=-4 delta_rotation_counts=0 total_seam_dx_counts=0 "
            "total_seam_dy_counts=0 total_rotation_counts=0 returned_to_base=1 "));
        // Nothing was entered by hand now: refused, and nothing changes.
        const auto zero=rig.runtime->ReturnToAutomatic(Drawn(rig),true);
        CHECK(zero.outcome==LiveHandOutcome::refused_zero && rig.runtime->Status().placement.serial==status.serial && NineBits(rig.runtime->Status().placement.mapping,before.mapping));
        CHECK(Contains(rig.LogText(),"C live_return_to_automatic result=zero delta_seam_dx_counts=0 "));
    }
}

// The connection of the worker that every host makes (MakeRuntimeLiveEstimator, LiveRegistrationRangesOfSource; #437): the development preview's own
// connection of before (MakeLiveEstimator on the runtime's base plan, with the condition's ranges) moved without a change, so that the operator app's
// camera agent connects the estimate in the same way. Both are given the same job and frames, and what each entrance is given is the same; after P was
// placed and baked, the plan that is estimated on is still the base plan, not the plan baked for P.
struct SeenInputs {
    bool called{false};
    double left_mm{},top_mm{},pitch_mm{};
    unsigned grid_width{},grid_height{};
    std::uint32_t raster_width{},seam_column{},grid_seam_column{},grid_mixing_width_px{};
    bool limits{false},ranges{false},apply_beyond{false},surface_envelope{false};
    double envelope_position_mm{},envelope_rotation_deg{},envelope_tilt_deg{},envelope_height_percent{};
    std::uint32_t omega_margin_px{},guard_px{},band_half_width_px{};
    const cr::PoseModel* model_b{};
    std::uint64_t job_id{};
    bool job_stop{false};
    unsigned frame_a_width{},frame_b_height{};
};
SeenInputs SeenOf(const LiveEstimatorInputs& in){
    SeenInputs seen;
    seen.called=true;
    seen.left_mm=in.grid.left_mm;seen.top_mm=in.grid.top_mm;seen.pitch_mm=in.grid.pitch_mm;seen.grid_width=in.grid.width;seen.grid_height=in.grid.height;
    seen.raster_width=in.raster.width_pixels;seen.seam_column=in.seam_column;seen.grid_seam_column=in.grid_seam_column;seen.grid_mixing_width_px=in.grid_mixing_width_px;
    seen.limits=in.limits.has_value();
    seen.ranges=in.ranges.has_value();
    if(in.ranges){
        seen.apply_beyond=in.ranges->apply_beyond_envelope;seen.surface_envelope=in.ranges->surface_envelope.has_value();
        seen.envelope_position_mm=in.ranges->envelope.position_mm;seen.envelope_rotation_deg=in.ranges->envelope.rotation_deg;
        seen.envelope_tilt_deg=in.ranges->envelope.tilt_deg;seen.envelope_height_percent=in.ranges->envelope.height_percent;
        seen.omega_margin_px=in.ranges->omega_margin_px;seen.guard_px=in.ranges->guard_px;seen.band_half_width_px=in.ranges->band_half_width_px;
    }
    seen.model_b=in.model_b;
    seen.job_id=in.job?in.job->id:0;seen.job_stop=in.job && static_cast<bool>(in.job->stop);
    seen.frame_a_width=in.camera_a?in.camera_a->width:0;seen.frame_b_height=in.camera_b?in.camera_b->height:0;
    return seen;
}
bool SameSeen(const SeenInputs& a,const SeenInputs& b){
    return a.called && b.called && a.left_mm==b.left_mm && a.top_mm==b.top_mm && a.pitch_mm==b.pitch_mm && a.grid_width==b.grid_width && a.grid_height==b.grid_height &&
        a.raster_width==b.raster_width && a.seam_column==b.seam_column && a.grid_seam_column==b.grid_seam_column && a.grid_mixing_width_px==b.grid_mixing_width_px &&
        a.limits==b.limits && a.ranges==b.ranges && a.apply_beyond==b.apply_beyond && a.surface_envelope==b.surface_envelope &&
        a.envelope_position_mm==b.envelope_position_mm && a.envelope_rotation_deg==b.envelope_rotation_deg && a.envelope_tilt_deg==b.envelope_tilt_deg &&
        a.envelope_height_percent==b.envelope_height_percent && a.omega_margin_px==b.omega_margin_px && a.guard_px==b.guard_px &&
        a.band_half_width_px==b.band_half_width_px && a.model_b==b.model_b && a.job_id==b.job_id && a.job_stop==b.job_stop &&
        a.frame_a_width==b.frame_a_width && a.frame_b_height==b.frame_b_height;
}
void RuntimeEstimatorConnection(){
    const auto condition=MakeCondition(true,Pose{},ex::MountOrientation::normal);
    LiveRegistrationRuntime::Config config;
    config.base_pose=Pose{};config.live_enabled=true;config.mount=ex::MountOrientation::normal;config.condition_sha256=kSha;
    config.mapping_check=[](const ex::RegisteredMapping&){return std::vector<std::string>{};};
    const auto runtime=std::make_shared<LiveRegistrationRuntime>(config,condition.profile.parameters);
    const auto plan=PlanFixedPreviewV3(condition,ex::MountOrientation::normal,kW,kH);
    if(plan.skip || !plan.live){Check(false,"plan");return;}
    runtime->PublishBase(plan);
    // The ranges of the source: none without a condition v3, the condition's own with one.
    FixedPreviewSource source;
    CHECK(!LiveRegistrationRangesOfSource(source));
    source.loaded_v3=condition;
    const auto ranges=LiveRegistrationRangesOfSource(source);
    const auto direct=LiveRegistrationRangesOf(condition.condition.registration);
    CHECK(ranges.has_value() && ranges->envelope.position_mm==direct.envelope.position_mm && ranges->envelope.rotation_deg==direct.envelope.rotation_deg &&
        ranges->envelope.tilt_deg==direct.envelope.tilt_deg && ranges->envelope.height_percent==direct.envelope.height_percent &&
        ranges->surface_envelope.has_value()==direct.surface_envelope.has_value() && ranges->omega_margin_px==direct.omega_margin_px &&
        ranges->guard_px==direct.guard_px && ranges->band_half_width_px==direct.band_half_width_px && ranges->apply_beyond_envelope==direct.apply_beyond_envelope);
    CHECK(ranges && ranges->apply_beyond_envelope && ranges->band_half_width_px==256);   // what MakeCondition says
    // The shared connection and the window's connection of before, side by side.
    SeenInputs shared_seen,window_seen;
    const auto shared=MakeRuntimeLiveEstimator(runtime,[&](const LiveEstimatorInputs& in){shared_seen=SeenOf(in);return LiveEstimatorNotConnected(in);},
        LiveRegistrationRangesOfSource(source));
    const auto window=MakeLiveEstimator([runtime]{return runtime->BasePlan();},runtime->Design(),[&](const LiveEstimatorInputs& in){window_seen=SeenOf(in);return LiveEstimatorNotConnected(in);},
        source.loaded_v3?std::optional<LiveRegistrationRanges>(LiveRegistrationRangesOf(source.loaded_v3->condition.registration)):std::nullopt);
    const auto a=Textured(kW,kH,1),b=Textured(kW,kH,2);
    LiveJob job;job.id=7;job.kind=LiveJobKind::full;job.full_reason=LiveFullReason::button;job.stop=[]{return false;};
    const auto shared_outcome=shared(job,a,b),window_outcome=window(job,a,b);
    CHECK(SameSeen(shared_seen,window_seen));
    CHECK(shared_seen.ranges && shared_seen.limits && shared_seen.job_id==7 && shared_seen.job_stop && shared_seen.frame_a_width==kW && shared_seen.frame_b_height==kH);
    CHECK(shared_seen.model_b==&runtime->BasePlan()->live->model_b);
    CHECK(!shared_outcome.usable && shared_outcome.reasons==window_outcome.reasons);
    // Without ranges (a source with no condition v3) the entrance is given none, as the window's was.
    SeenInputs bare_seen;
    const auto bare=MakeRuntimeLiveEstimator(runtime,[&](const LiveEstimatorInputs& in){bare_seen=SeenOf(in);return LiveEstimatorNotConnected(in);});
    (void)bare(job,a,b);
    CHECK(bare_seen.called && !bare_seen.ranges);
    // P is placed and baked: the plan baked for P is in force for C, and the estimate is still made on the base plan.
    LiveFrameSource frames;
    frames.ready=[]{return true;};
    frames.snapshot=[&](render::BgrImage& x,render::BgrImage& y){x=a;y=b;return true;};
    const LiveEstimator place=[](const LiveJob&,const render::BgrImage&,const render::BgrImage&){return Estimate(Pose{0.2,-0.1,0.3,1.0,-0.5,0.0});};
    (void)runtime->RunPass(frames,place);
    (void)runtime->RunPass(frames,place);
    const auto base=runtime->BasePlan(),current=runtime->CurrentPlan();
    CHECK(base && current && current!=base);
    shared_seen={};window_seen={};
    (void)shared(job,a,b);(void)window(job,a,b);
    CHECK(SameSeen(shared_seen,window_seen) && shared_seen.model_b==&base->live->model_b);
    if(current && base && current->live!=base->live)CHECK(shared_seen.model_b!=&current->live->model_b);
    // What it refuses: no runtime, no entrance.
    REJECT(MakeRuntimeLiveEstimator(nullptr,ConnectedLiveEstimatorEntrance()));
    REJECT(MakeRuntimeLiveEstimator(runtime,LiveEstimatorEntrance{}));
    // The worker's priority: one value for every host, the development preview's as it has always run (as started).
    CHECK(kLiveRegistrationWorkerPriority==LiveWorkerPriority::as_started);
}

// The cameras named in the line of the live position (#463 L1): the reference is the placement's left camera and the target its right one.
// Camera A on the left (not set, no turn, or both turned by 180 degrees) writes the line of before, byte for byte; camera B on the left names
// CAM-B first, and nothing else in the line changes.
std::string PlacementLineOf(const std::optional<ex::RigPlacement>& placement){
    Rig rig(true,Pose{},ex::MountOrientation::normal,std::nullopt,kSha,false,placement);
    if(!Usable(rig)){Check(false,"plan");return {};}
    rig.PlaceFirst(Pose{0.3,-0.2,0.5,1.5,-1.0,0.0});
    Check(rig.Lines("C live_placement serial=")==1,"one line of the live position");
    for(const auto& line:rig.log)if(Contains(line,"C live_placement serial="))return line;
    return {};
}
void CameraNamesOfThePlacementLine(){
    const auto today=PlacementLineOf(std::nullopt);
    CHECK(Contains(today," drawn=1 reference_camera=CAM-A target_camera=CAM-B quality_accepted=0"));
    CHECK(Contains(today," drawn=1 "+LivePlacementCameraFields()+" "));
    const auto half=ex::QuarterTurns::Check(2);
    CHECK(PlacementLineOf(ex::RigPlacement{})==today);
    CHECK(PlacementLineOf(ex::PlacementOfMountOrientation(ex::MountOrientation::normal))==today);
    CHECK(PlacementLineOf(ex::RigPlacement{{ex::RigBody::cam_a,half},{ex::RigBody::cam_b,half}})==today);
    // Camera B on the left: the two names change places and nothing else does.
    const auto swapped=PlacementLineOf(ex::SwapSides(ex::RigPlacement{}));
    CHECK(Contains(swapped," drawn=1 reference_camera=CAM-B target_camera=CAM-A quality_accepted=0"));
    auto expected=today;
    const std::string names="reference_camera=CAM-A target_camera=CAM-B";
    if(const auto at=expected.find(names);at!=std::string::npos)expected.replace(at,names.size(),"reference_camera=CAM-B target_camera=CAM-A");
    CHECK(!swapped.empty() && swapped==expected);
    // The turns of a side do not change the names: the bodies do.
    CHECK(PlacementLineOf(ex::RigPlacement{{ex::RigBody::cam_b,ex::QuarterTurns::Check(1)},{ex::RigBody::cam_a,ex::QuarterTurns::Check(3)}})==swapped);
    CHECK(PlacementLineOf(ex::RigPlacement{{ex::RigBody::cam_a,ex::QuarterTurns::Check(1)},{ex::RigBody::cam_b,ex::QuarterTurns::Check(3)}})==today);
    // A placement that names one body on both sides cannot name the two cameras: the line says the names of before and the runtime goes on.
    CHECK(PlacementLineOf(ex::RigPlacement{{ex::RigBody::cam_b,{}},{ex::RigBody::cam_b,{}}})==today);
    // Not set unless a host sets it.
    LiveRegistrationRuntime::Config config;
    CHECK(!config.rig_placement);
}

// B against A on a placement whose two sides are turned by different counts (#463 L3). Each stored projection carries 90 degrees per quarter
// turn of its own body, so B's turn less A's carried the difference of the counts; the runtime removes it with the counts in effect. For each
// of the sixteen pairs of counts, the bodies of the synthetic rig turned by those counts read as the upright rig, with the same sentence for B
// and for A. The same projections read without the counts still carry the difference (the turn was there to remove).
std::string BLineOf(const render::DocumentRenderParameters& profile,const std::optional<ex::SideTurns>& turns){
    LiveRegistrationRuntime::Config config;
    config.live_enabled=true;config.mount=ex::MountOrientation::normal;config.turns=turns;config.condition_sha256=kSha;
    config.hand_check=[](const ex::RegisteredMapping&,const ex::HandCounts&)->LiveHandCheck{throw std::runtime_error("no check of hand steps");};
    config.mapping_check=[](const ex::RegisteredMapping&){return std::vector<std::string>{};};
    // A position measured in the session before (a shift only, which turns nothing): B's direction is shown for it from the start.
    config.placement=EstimatedAt(ex::RegisteredMapping{Pose{0,0,0,1.0,0,0},{},std::nullopt});
    const LiveRegistrationRuntime runtime(config,profile);
    const auto status=runtime.Status();
    return status.orientation.a_short+" / "+status.orientation.b_short;
}
void BAgainstAOfTurnedSides(){
    const auto upright=MakeCondition(true,Pose{},ex::MountOrientation::normal).profile.parameters;
    const auto reference=BLineOf(upright,std::nullopt);
    CHECK(!Contains(reference,"測れていません"));
    CHECK(BLineOf(upright,ex::SideTurns{})==reference);
    for(int left=0;left<4;++left)for(int right=0;right<4;++right){
        const ex::SideTurns turns{ex::QuarterTurns::Check(left),ex::QuarterTurns::Check(right)};
        auto turned=upright;
        turned.camera_a=ex::TurnCameraAboutPrincipalPoint(upright.camera_a,turns.left);
        turned.camera_b=ex::TurnCameraAboutPrincipalPoint(upright.camera_b,turns.right);
        Check(BLineOf(turned,turns)==reference,"the bodies turned by their counts read as the upright rig");
        // Without the counts the turn of the bodies is seen: A's own, and B's against A when the counts differ.
        if(left!=right)Check(BLineOf(turned,ex::SideTurns{turns.left,turns.left})!=reference,"the difference of the counts was in B against A");
    }
}

int main(){
    try{
        LogSafeText();
        Design();
        RigIsUsable();
        NotConnected();
        AskedOnlyByRequest();
        PlacesAfterTheDraw();
        SeamAndWhole();
        NotDecided();
        NotDecidedSaysWhatTheShotDoesAfterTheCapture();
        BakeFails();
        Frames();
        QuarterTurnsOfTheRuntime();
        Stopped();
        Disabled();
        Republish();
        NextSession();
        AfterCapture();
        AfterCaptureCarried();
        CaptureCannotBeDrawn();
        HandStepOnTheRuntime();
        HandStepWithdrawsTheEstimateOnTheRuntime();
        HandStepWinsOverTheEstimateThatIsChecked();
        HandStepWinsOverTheEstimateThatIsBaked();
        PIsDrawnBeforeTheEstimate();
        EstimateIsCheckedBeforeItIsDrawn();
        CaptureFreezesTheRuntime();
        CaptureDuringTheBakeKeepsP();
        BakeOfPFailedRefusesHandAndCapture();
        TableAfterTheCaptureIsStillP();
        BurstAcrossTheDrawWindowsOnTheRuntime();
        PressBeforeAnEstimateIsDrawnIsNotStackedOnIt();
        StopDuringTheJobSkipsTheCheck();
        Determinism();
        Thread();
        WorkerSurvives();
        Rejects();
        PhotoCorrectionIsDrawnInTheSessionAfterTheShot();
        PhotoCorrectionIsDropped();
        RuntimeEstimatorConnection();
        CameraNamesOfThePlacementLine();
        BAgainstAOfTurnedSides();
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    try{AppliedSurfaceAtTheSeam();}
    catch(const std::exception& e){++failures;std::cerr<<"unexpected exception in AppliedSurfaceAtTheSeam: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
