// The hand steps of the live C without a window (live_hand_lane.hpp). The development preview took a press of a hand button inside its window
// code: the wait, the sum of the presses that come while a check runs, the check again, what is dropped and what the sentence says. The same
// functions are now called by the window and by any other host that lets a person move C by hand. This test fixes:
//  - that the move changed nothing: the window's code as it was before the move is written out again (live_hand_lane_reference.hpp, the same statements
//    over a `Screen` that the test owns) and run beside the lane on two runtimes made alike, through a few hundred scripts of presses, ticks, bakes,
//    draws, captures, drains, stops and passes of time; after every action the state, the sentences and the log lines of the two are the same;
//  - the situations of the design one by one on the lane alone: a burst of presses is checked together, a press while a check runs waits, a position
//    that is not drawn is waited for and then dropped, a check that was overtaken is run again, presses that Live's stop or a capture takes are dropped
//    and said;
//  - the judgement of `seen_serial`: a picture older than the last change that no hand step made is refused, and so is a serial that P has not
//    reached; nothing is added, P's serial is not changed;
//  - the checks that the runtime is given (the same ones the window had) on a synthetic condition;
//  - the button "自動調整" (PressEstimate, #437): the window's statements as they were (AskLiveEstimate), in each situation of the button and through
//    scripts that press it among the hand presses; and the configuration of the runtime of a session (LiveRuntimeConfigFor), the window's as it was,
//    with the sessions that it makes (the start, the same condition, another condition, a stopped estimate, a host without the entrance);
//  - the header as a file: none of the words that a product Agent must not carry, no #if, no window words, and only the repository headers it is meant
//    to read; the scan is shown to see what it is meant to see.
// Camera free and window free. Argument 1 is the repository root.
#include "live_hand_lane_reference.hpp"
#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/phase0/experimental/live_hand_lane.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <iterator>
#include <limits>
#include <mutex>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace a0::phase0::experimental;
namespace ex=a0::m2::experimental;
namespace render=a0::m2::render;
namespace cr=a0::m2::experimental::content_registration;
namespace fs=std::filesystem;
using Pose=cr::PoseParameters;
using namespace std::chrono_literals;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
void Check(bool value,const std::string& what){Check(value,what.c_str());}
#define CHECK(expr) Check((expr),#expr)
bool Contains(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
constexpr double kPi=3.14159265358979323846;

// ---- A synthetic rig: two pinhole cameras built from known poses (the same as the runtime's test) ----
using Mat=std::array<double,9>;
Mat Mul(const Mat& a,const Mat& b){
    Mat r{};
    for(int i=0;i<3;++i)for(int j=0;j<3;++j)for(int k=0;k<3;++k)r[i*3+j]+=a[i*3+k]*b[k*3+j];
    return r;
}
Mat Rx(double deg){const double c=std::cos(deg*kPi/180),s=std::sin(deg*kPi/180);return {1,0,0,0,c,-s,0,s,c};}
Mat Rz(double deg){const double c=std::cos(deg*kPi/180),s=std::sin(deg*kPi/180);return {c,-s,0,s,c,0,0,0,1};}
constexpr double kFx=6000,kFy=6000,kCx=3680,kCy=2456;
render::CameraProjection Camera(const Mat& r,double x0,double y0,double height){
    const std::array<double,3> t{-(r[0]*x0+r[1]*y0+r[2]*(-height)),-(r[3]*x0+r[4]*y0+r[5]*(-height)),-(r[6]*x0+r[7]*y0+r[8]*(-height))};
    Mat cam{r[0],r[1],t[0],r[3],r[4],t[1],r[6],r[7],t[2]};
    Mat k{kFx,0,kCx,0,kFy,kCy,0,0,1};
    Mat h=Mul(k,cam);
    for(auto& v:h)v/=h[8];
    return render::CameraProjection(render::CameraIntrinsics(kFx,kFy,kCx,kCy),render::LensDistortion(0,0,0,0,0),h);
}
ex::LoadedFixedCompositeConditionV3 MakeCondition(const Pose& base){
    const render::OutputRaster raster{render::DocumentRegionUm{450000,60000,650000,160000},254,2000,1000};
    const render::DocumentRenderParameters parameters{raster,Camera(Rx(0),520,110,1100),Camera(Mul(Rz(1.0),Rx(0.5)),580,110,1100),
        a0::m2::StitchLayout::camera_a_left_camera_b_right,render::Resampling::bilinear};
    ex::FixedCompositeConditionV3 c;
    c.created_utc="2000-01-01T00:00:00Z";
    c.revision.sequence=1;
    c.source.profile_file="profile.json";
    c.source.profile_file_sha256=std::string(64,'a');c.source.profile_fingerprint_sha256=std::string(64,'b');c.source.policy_sha256=std::string(64,'c');
    c.orientation=ex::MountOrientation::normal;c.raster=raster;c.seam.column=1000;c.seam.origin=ex::FixedSeamOrigin::operator_set;
    c.base_pose=base;
    c.registration.envelope.position_mm=10;c.registration.envelope.rotation_deg=2;c.registration.envelope.tilt_deg=1;c.registration.envelope.height_percent=5;
    c.registration.geometry={8,72,256};
    c.registration.surface_envelope=ex::SurfaceEnvelope{20,4};
    c.registration.apply_beyond_envelope=true;
    c.registration.parallax=ex::FixedCompositeConditionV3::Registration::Parallax{1};
    ex::FixedCompositeConditionV3::Registration::Live l;
    l.limits.brown_lowe_alpha=8;l.limits.brown_lowe_beta=0.3;l.limits.minimum_unique_blocks=3;
    c.registration.live=l;
    c.seam_gate.limit_px=1;c.seam_gate.guard_band_px=0.2;
    return ex::LoadedFixedCompositeConditionV3{c,std::string(64,'d'),ex::FixedCompositeProfileBinding{parameters,std::string("synthetic"),std::string(64,'e'),std::string(64,'f')}};
}
constexpr unsigned kW=400,kH=267;
const std::string kSha(64,'d');

ex::HandCounts H(int a=0,int b=0,int c=0){return ex::HandCounts{a,b,c};}
// The check of a hand step in the test's own arithmetic (the real checks are tested in m2_confirmed_position_contracts): a small sum is accepted and
// solved; a sum along the seam beyond `kEnvelopeCounts` is refused by the envelope, a turn beyond `kCoverCounts` by the cover.
const int kEnvelopeCounts=6*std::abs(LiveHandCountsOf(LiveHandButton::right,false).seam_dx);
const int kCoverCounts=5*std::abs(LiveHandCountsOf(LiveHandButton::turn_clockwise,false).rotation);
ex::RegisteredMapping SolvedByHand(const ex::RegisteredMapping& base,const ex::HandCounts& total){
    const auto v=ex::HandValuesOf(total);
    ex::RegisteredMapping out=base;
    out.pose.tx_mm=base.pose.tx_mm+v.seam_dx_px/16.0;
    out.pose.ty_mm=base.pose.ty_mm+v.seam_dy_px/16.0;
    out.pose.rz_deg=base.pose.rz_deg+v.rotation_deg;
    return out;
}
LiveHandCheck StubCheck(const ex::RegisteredMapping& base,const ex::HandCounts& total){
    LiveHandCheck out;
    out.mapping=SolvedByHand(base,total);
    if(std::abs(total.seam_dx)>kEnvelopeCounts){out.status=LiveHandCheck::Status::refused_envelope;out.exceeded.emplace_back("position");return out;}
    if(std::abs(total.rotation)>kCoverCounts){out.status=LiveHandCheck::Status::refused_cover;out.seam_covered=false;return out;}
    out.status=LiveHandCheck::Status::accepted;
    return out;
}

// One session of the window's state: a runtime on the rig, the picture that the screen was drawn with, the flags and the log.
struct Session {
    reference::Screen screen;
    FixedPreviewPlan plan;
    std::atomic<bool> hold{false};      // a check that is held until the test lets it go
    std::atomic<bool> open{true};
    std::atomic<int> entered{0};
    std::atomic<bool> throw_in_check{false},throw_in_log{false};
    std::mutex runtime_mutex;
    std::vector<std::string> runtime_lines;   // what the runtime logged (counted, not compared: the runtime's own lines carry no lane code)
    LiveFrameSource no_frames{[]{return false;},nullptr};
    LiveEstimator never{[](const LiveJob&,const render::BgrImage&,const render::BgrImage&){return LiveEstimateOutcome{};}};
    ex::LoadedFixedCompositeConditionV3 condition{MakeCondition(Pose{})};
    bool live=true;   // the runtime has a live estimate (a runtime without one is made by setting this false and calling NewRuntime)
    Session(){
        plan=PlanFixedPreviewV3(condition,ex::MountOrientation::normal,kW,kH);
        NewRuntime();
    }
    // A runtime of a new session on the same rig: the machine of the session before is not carried.
    void NewRuntime(){
        LiveRegistrationRuntime::Config config;
        config.base_pose=Pose{};config.live_enabled=live;config.mount=ex::MountOrientation::normal;
        config.condition_sha256=kSha;
        config.log=[this](const std::string& line){
            if(throw_in_log.load())throw std::runtime_error(R"(the log broke at C:\private\folder\file.txt)");
            std::lock_guard lock(runtime_mutex);runtime_lines.push_back(line);
        };
        config.hand_check=[this](const ex::RegisteredMapping& base,const ex::HandCounts& total){
            ++entered;
            while(hold.load() && !open.load())std::this_thread::sleep_for(1ms);
            if(throw_in_check.load())throw std::runtime_error("the check broke");
            return StubCheck(base,total);
        };
        config.mapping_check=[](const ex::RegisteredMapping&){return std::vector<std::string>{};};
        screen.runtime=std::make_shared<LiveRegistrationRuntime>(config,condition.profile.parameters);
        screen.runtime->PublishBase(plan);
        (void)screen.runtime->RunPass(no_frames,never);
        screen.drawn=std::make_shared<const FixedPreviewPlan>(plan);
    }
    void Bake(){(void)screen.runtime->RunPass(no_frames,never);}
    // Frames of the size of the plan's view, of one grey: a job that is asked for runs on them (the estimator here decides nothing).
    LiveFrameSource Frames() const {
        LiveFrameSource frames;
        const unsigned w=plan.view_width,h=plan.view_height;
        frames.ready=[]{return true;};
        frames.snapshot=[w,h](render::BgrImage& a,render::BgrImage& b){
            a=render::BgrImage{w,h,std::vector<std::uint8_t>(static_cast<size_t>(w)*h*3,128)};b=a;return true;
        };
        return frames;
    }
    // The estimate that is asked for runs and decides nothing (P stays): the machine is idle afterwards. `stopped`: the worker is stopped while the job
    // runs, so that the request is kept for the next pass or session.
    void EstimateNothing(bool stopped=false){
        const std::function<bool()> stop=[stopped]{return stopped;};
        (void)screen.runtime->RunPass(Frames(),never,stop);
    }
    void Draw(){const auto current=screen.runtime->CurrentPlan();if(current)screen.drawn=current;}
    void HoldChecks(){open=false;hold=true;}
    void ReleaseChecks(){open=true;hold=false;}
    bool WaitEntered(int count){for(int i=0;i<2000 && entered.load()<count;++i)std::this_thread::sleep_for(1ms);return entered.load()>=count;}
    void Pass(std::chrono::milliseconds time){screen.time+=time;}
    // The machine's revision moves while a check runs (a pair capture is asked for and ends): the check comes back overtaken.
    void MoveMachine(){(void)screen.runtime->BeginCapture(screen.drawn);screen.runtime->EndCapture();}
    size_t RuntimeLines(const std::string& part){
        std::lock_guard lock(runtime_mutex);
        size_t n=0;for(const auto& line:runtime_lines)if(line.find(part)!=std::string::npos)++n;
        return n;
    }
};

LiveHandHost HostOf(Session& session){
    LiveHandHost host;
    host.runtime=[&session]{return session.screen.runtime;};
    host.drawn_plan=[&session]{return session.screen.drawn;};
    host.stopping=[&session]{return session.screen.stopping;};
    host.closing=[&session]{return session.screen.closing;};
    host.log=[&session](const std::string& line){session.screen.Log(line);};
    host.redact=[&session](std::string_view text){return session.screen.Redact(text);};
    host.live_stop_lost=[&session](unsigned presses){session.screen.StopLost(presses);};
    host.now=[&session]{return session.screen.Now();};
    return host;
}
void WaitReady(std::future<LiveHandResult>& future){if(future.valid())future.wait();}
// The lane on its own: a session and a lane over it.
struct LaneRun {
    Session session;
    LiveHandLane lane{HostOf(session)};
    ~LaneRun(){session.ReleaseChecks();}
};

bool HasLine(const std::vector<std::string>& lines,const std::string& part){for(const auto& line:lines)if(Contains(line,part))return true;return false;}
size_t CountLines(const std::vector<std::string>& lines,const std::string& part){size_t n=0;for(const auto& line:lines)if(Contains(line,part))++n;return n;}

// ---- The lane beside the window's code as it was ----
constexpr LiveHandButton kButtons[]{LiveHandButton::left,LiveHandButton::right,LiveHandButton::up,LiveHandButton::down,LiveHandButton::turn_counter_clockwise,
    LiveHandButton::turn_clockwise};
struct Pair {
    Session a,b;                                         // a: the lane's, b: the reference's; made alike
    LiveHandLane lane{HostOf(a)};
    reference::OldWindowHand old{b.screen};
    std::string Differences(){
        std::vector<std::string> d;
        const auto same=[&](bool value,const char* what){if(!value)d.emplace_back(what);};
        same(lane.notice==old.live_notice,"notice");
        same(lane.notice_until_drawn==old.live_notice_until_drawn,"notice_until_drawn");
        same(lane.notice_after_hand==old.live_notice_after_hand,"notice_after_hand");
        same(lane.future.valid()==old.hand_future.valid(),"future valid");
        same(lane.queued==old.hand_queued,"queued sum");
        same(lane.queued_presses==old.hand_queued_presses,"queued presses");
        same(lane.last_delta==old.hand_last_delta,"last delta");
        same(lane.last_presses==old.hand_last_presses,"last presses");
        same(lane.run_waits==old.hand_run_waits,"run waits");
        same(lane.undrawn==old.hand_undrawn,"undrawn");
        same(lane.began_drawn==old.hand_began_drawn,"began drawn");
        same(lane.began_serial==old.hand_began_serial,"began serial");
        same(lane.stale_retries==old.hand_stale_retries,"stale retries");
        same(lane.capture_dropped==old.hand_capture_dropped,"capture dropped");
        same(lane.capture_unentered_presses==old.capture_unentered_presses,"capture unentered presses");
        same(lane.capture_unentered_one_camera==old.capture_unentered_one_camera,"capture unentered one camera");
        same(lane.stop_lost_presses==old.live_stop_lost_presses,"stop lost presses");
        same(a.screen.stop_lost_total==b.screen.stop_lost_total,"stop lost total");
        same(a.screen.lines==b.screen.lines,"log lines");
        same(lane.Busy()==old.LiveHandBusy(),"busy");
        const auto sa=a.screen.runtime->Status(),sb=b.screen.runtime->Status();
        same(sa.placement.serial==sb.placement.serial,"serial");
        same(sa.placement.hand_wanted==sb.placement.hand_wanted,"hand wanted");
        same(sa.placement.hand_entered==sb.placement.hand_entered,"hand entered");
        same(sa.placement.capturing==sb.placement.capturing,"capturing");
        same(sa.placement.activity==sb.placement.activity,"estimate activity");
        same(sa.bake_failed==sb.bake_failed,"bake failed");
        same(a.screen.runtime->DrawnWithPlacement(a.screen.drawn)==b.screen.runtime->DrawnWithPlacement(b.screen.drawn),"drawn with placement");
        std::string joined;for(const auto& item:d)joined+=item+"; ";
        return joined;
    }
    void Settle(){WaitReady(lane.future);WaitReady(old.hand_future);}
    // The capture's side of the window (BeginLiveCapture): the machine's admission and what the lane / the old code does after it.
    struct Held {bool lane_held=false,old_held=false;};
    Held held;
    void PairCapture(){
        const auto start=[](Session& s,bool& held_flag,const std::function<void(bool,bool)>& after){
            if(held_flag)return;
            const bool hand_waited=s.screen.runtime->Status().placement.hand_wanted.has_value();
            const auto begin=s.screen.runtime->BeginCapture(s.screen.drawn);
            if(begin.admission!=LiveCaptureAdmission::accepted)return;
            held_flag=true;
            after(begin.dropped_pending,hand_waited);
        };
        start(a,held.lane_held,[&](bool dropped,bool waited){lane.OnPairCaptureTaken(dropped,waited);});
        start(b,held.old_held,[&](bool dropped,bool waited){old.OnPairCaptureTaken(dropped,waited);});
    }
    void EndCapture(){
        if(held.lane_held){held.lane_held=false;a.screen.runtime->EndCapture();}
        if(held.old_held){held.old_held=false;b.screen.runtime->EndCapture();}
    }
    ~Pair(){a.ReleaseChecks();b.ReleaseChecks();}
    void Hold(){a.HoldChecks();b.HoldChecks();}
    void Release(){a.ReleaseChecks();b.ReleaseChecks();}
    bool WaitEntered(int count){const bool first=a.WaitEntered(count);return b.WaitEntered(count) && first;}
    void Move(){a.MoveMachine();b.MoveMachine();}
    void PressBoth(LiveHandButton button,bool fine=false){lane.step=fine?LiveHandStepSize::fine:LiveHandStepSize::coarse;old.hand_fine=fine;(void)lane.Press(button);old.PressLiveHand(button);}
    void AdvanceBoth(){lane.Advance();old.AdvanceLiveHand();}
    void BakeDraw(){Settle();a.Bake();b.Bake();a.Draw();b.Draw();}
    void Stopping(bool value){a.screen.stopping=value;b.screen.stopping=value;}
    void Same(const std::string& where){const auto d=Differences();Check(d.empty(),where+": "+d);}
    // The worker bakes and the screen draws until what was accepted is the position that is drawn, and the lane has taken the mark down.
    // False when it did not get there in 20 rounds (the caller checks it, so that a test does not go on silently from a state that is not settled).
    [[nodiscard]] bool Settled(){
        for(int i=0;i<20;++i){
            BakeDraw();AdvanceBoth();
            if(!Busy() && !a.screen.runtime->Status().placement.hand_wanted && a.screen.runtime->DrawnWithPlacement(a.screen.drawn) && !lane.undrawn)return true;
        }
        return false;
    }
    bool Busy(){return lane.Busy() || old.LiveHandBusy();}
};

// What the runs reached, counted from the lines of the lane's side (the two sides are equal, line by line). The scripts and the fixed situations are
// both counted: a place that none of them reaches is a place that the comparison does not see.
struct Totals {size_t queued=0,runs=0,dropped=0,overtaken=0,stale_dropped=0,refused_range=0,envelope=0,cover=0;
    size_t estimate_accepted=0,estimate_busy=0,estimate_hand_busy=0,estimate_capturing=0;};
Totals totals;
void Tally(Session& s){
    totals.estimate_accepted+=CountLines(s.screen.lines,"ui_live_estimate_requested=1 result=accepted");
    totals.estimate_busy+=CountLines(s.screen.lines,"ui_live_estimate_requested=1 result=busy");
    totals.estimate_hand_busy+=CountLines(s.screen.lines,"ui_live_estimate_requested=1 result=hand-busy");
    totals.estimate_capturing+=CountLines(s.screen.lines,"ui_live_estimate_requested=1 result=capturing");
    totals.queued+=CountLines(s.screen.lines,"route=queue");
    totals.runs+=CountLines(s.screen.lines,"ui_live_hand_queue_run");
    totals.dropped+=CountLines(s.screen.lines,"ui_live_hand_presses_dropped");
    totals.overtaken+=CountLines(s.screen.lines,"ui_live_hand_overtaken");
    totals.stale_dropped+=CountLines(s.screen.lines,"ui_live_hand_presses_dropped reason=stale");
    totals.refused_range+=CountLines(s.screen.lines,"queued=refused-range");
    totals.envelope+=s.RuntimeLines("C live_hand_step result=envelope");
    totals.cover+=s.RuntimeLines("C live_hand_step result=cover");
}

struct Rng {
    std::uint64_t state;
    explicit Rng(std::uint64_t seed):state(seed*6364136223846793005ULL+1442695040888963407ULL){}
    unsigned Next(unsigned bound){state=state*6364136223846793005ULL+1442695040888963407ULL;return static_cast<unsigned>((state>>33)%bound);}
};

// The actions of a script. A press is checked at once (the check of the stub answers at once), so after every action both sides are let finish what they
// started: the two runs differ only in the code that takes the presses.
// `with_estimate`: the button "自動調整" is pressed on both sides as well (x), and the estimate that is asked for runs and decides nothing (n) or is stopped
// while it runs (k). Without it the actions, and so the scripts of every seed, are the ones they always were.
std::string RunScript(unsigned seed,unsigned length,std::string& trace,bool with_estimate=false){
    Pair pair;
    Rng rng(seed);
    const char hand_actions[]{'p','p','p','p','p','a','a','a','a','b','b','b','w','w','w','c','e','o','d','s','u','t','T'};
    std::vector<char> actions(std::begin(hand_actions),std::end(hand_actions));
    if(with_estimate)for(const char action:{'x','x','x','n','k'})actions.push_back(action);
    const auto finish=[&]{Tally(pair.a);};
    for(unsigned step=0;step<length;++step){
        const char action=actions[rng.Next(static_cast<unsigned>(actions.size()))];
        trace+=action;
        switch(action){
        case 'x':{
            pair.Settle();
            const bool taken=pair.lane.PressEstimate(pair.a.screen.drawn).Taken();
            const bool old_taken=pair.old.AskLiveEstimate(pair.b.screen.drawn);
            if(taken!=old_taken){finish();return "after step "+std::to_string(step)+" ("+trace+"): the answer to the button";}
            break;}
        case 'n':pair.Settle();pair.a.EstimateNothing();pair.b.EstimateNothing();break;
        case 'k':pair.Settle();pair.a.EstimateNothing(true);pair.b.EstimateNothing(true);break;
        case 'p':{
            const auto button=kButtons[rng.Next(6)];
            const bool fine=rng.Next(2)==1;
            pair.lane.step=fine?LiveHandStepSize::fine:LiveHandStepSize::coarse;pair.old.hand_fine=fine;
            (void)pair.lane.Press(button);pair.old.PressLiveHand(button);
            break;}
        case 'a':pair.Settle();pair.lane.Advance();pair.old.AdvanceLiveHand();break;
        case 'b':pair.Settle();pair.a.Bake();pair.b.Bake();break;
        case 'w':pair.Settle();pair.a.Draw();pair.b.Draw();break;
        case 'c':pair.Settle();pair.PairCapture();break;
        case 'e':pair.Settle();pair.EndCapture();break;
        case 'o':pair.Settle();pair.lane.DropWaitingForOneCamera();pair.old.DropWaitingHandPressesForOneCamera();break;
        case 'd':pair.Settle();pair.EndCapture();(void)pair.lane.Drain();(void)pair.old.DrainLiveHand();break;
        case 's':pair.Settle();pair.a.screen.stopping=!pair.a.screen.stopping;pair.b.screen.stopping=pair.a.screen.stopping;break;
        case 'u':pair.Settle();pair.a.screen.closing=!pair.a.screen.closing;pair.b.screen.closing=pair.a.screen.closing;break;
        case 't':pair.a.Pass(1s);pair.b.Pass(1s);break;
        case 'T':pair.a.Pass(6s);pair.b.Pass(6s);break;
        }
        pair.Settle();
        const auto differences=pair.Differences();
        if(!differences.empty()){finish();return "after step "+std::to_string(step)+" ("+trace+"): "+differences;}
    }
    pair.Settle();pair.lane.Advance();pair.old.AdvanceLiveHand();pair.Settle();
    finish();
    return pair.Differences();
}

// ---- Situations that the scripts cannot make, run on both sides ----
// A check that is held while the test moves the machine's revision comes back overtaken; the others are held and let go the same way on both sides.
ex::HandCounts SumOf(std::initializer_list<LiveHandButton> buttons){
    ex::HandCounts sum{};
    for(const auto button:buttons)sum=ex::AddHandCounts(sum,LiveHandCountsOf(button,false));
    return sum;
}
// (a) A press while a check runs waits; the machine moves; the check comes back overtaken and is run again with what waits.
void OvertakenOnce(){
    Pair p;
    p.Hold();
    p.PressBoth(LiveHandButton::right);
    CHECK(p.WaitEntered(1));
    p.PressBoth(LiveHandButton::up);
    CHECK(p.lane.queued_presses==1);
    p.Move();
    p.Release();
    p.Settle();
    p.AdvanceBoth();
    CHECK(HasLine(p.a.screen.lines,"C ui_live_hand_overtaken result=stale presses=2 retry=1"));
    CHECK(p.lane.run_waits && p.lane.queued_presses==2 && p.lane.queued==SumOf({LiveHandButton::right,LiveHandButton::up}) && p.lane.stale_retries==1 && !p.lane.future.valid());
    p.Same("overtaken once");
    p.BakeDraw();p.AdvanceBoth();
    CHECK(p.lane.future.valid() && p.lane.last_presses==2 && p.lane.queued_presses==0 && HasLine(p.a.screen.lines,"C ui_live_hand_queue_run presses=2"));
    p.Settle();p.AdvanceBoth();
    CHECK(p.Settled());
    const auto entered=p.a.screen.runtime->Status().placement.hand_entered;
    CHECK(entered && *entered==SumOf({LiveHandButton::right,LiveHandButton::up}) && p.a.entered.load()==2 && p.lane.stale_retries==0);
    p.Same("overtaken once, entered again");
    Tally(p.a);
}
// (b) A check that is overtaken again and again is run again three times and then given up: the sentence says how many presses went, and the count of tries
// goes back to 0.
void OvertakenUntilGivingUp(){
    Pair p;
    p.Hold();
    p.PressBoth(LiveHandButton::right);
    CHECK(p.WaitEntered(1));
    p.PressBoth(LiveHandButton::up);
    for(int round=1;round<=4;++round){
        p.Move();p.Release();p.Settle();p.AdvanceBoth();
        if(round<4){
            CHECK(p.lane.stale_retries==static_cast<unsigned>(round) && p.lane.run_waits && p.lane.queued_presses==2);
            CHECK(HasLine(p.a.screen.lines,"C ui_live_hand_overtaken result=stale presses=2 retry="+std::to_string(round)));
            p.Same("overtaken, round "+std::to_string(round));
            p.Hold();p.AdvanceBoth();   // the run of what waits begins and is held again
            CHECK(p.WaitEntered(round+1));
        }
    }
    LiveHandResult stale;stale.outcome=LiveHandOutcome::refused_stale;
    CHECK(p.lane.stale_retries==0 && !p.lane.run_waits && p.lane.queued_presses==0 && p.lane.queued.IsZero() && !p.lane.Busy());
    CHECK(p.lane.notice==LiveHandRefusalWithQueueText(LiveHandRefusalText(stale,false,false),1));
    CHECK(HasLine(p.a.screen.lines,"C ui_live_hand_presses_dropped reason=stale presses=2"));
    CHECK(p.a.entered.load()==4 && !p.a.screen.runtime->Status().placement.hand_entered);
    p.Same("overtaken, given up");
    Tally(p.a);
}
// (c) Live stops while a check runs: what waited is dropped with the sentence of a stop, and the host is told.
void StopDuringACheck(){
    Pair p;
    p.Hold();
    p.PressBoth(LiveHandButton::right);
    CHECK(p.WaitEntered(1));
    p.PressBoth(LiveHandButton::up);
    p.Stopping(true);
    p.Release();p.Settle();p.AdvanceBoth();
    CHECK(p.lane.run_waits && p.lane.queued_presses==1);
    p.Same("a stop while a check runs, the check back");
    p.AdvanceBoth();
    CHECK(!p.lane.run_waits && p.lane.queued_presses==0 && p.lane.notice==LiveHandQueueLostText(1,true) && p.a.screen.stop_lost_total==1);
    CHECK(HasLine(p.a.screen.lines,"ui_live_hand_presses_dropped reason=live-stopped presses=1"));
    p.Same("a stop while a check runs, dropped");
    Tally(p.a);
}
// (d) A session begins while a check runs and the check comes back overtaken: what waited and what came back is dropped; the runtime of the next session
// carries nothing of it.
void DrainDuringACheck(){
    Pair p;
    p.Hold();
    p.PressBoth(LiveHandButton::right);
    CHECK(p.WaitEntered(1));
    p.PressBoth(LiveHandButton::up);
    p.Move();p.Release();
    const auto dropped_lane=p.lane.Drain();const auto dropped_old=p.old.DrainLiveHand();
    CHECK(dropped_lane==2 && dropped_old==2);
    CHECK(HasLine(p.a.screen.lines,"C ui_live_hand_overtaken result=stale presses=2 retry=1") && HasLine(p.a.screen.lines,"ui_live_hand_presses_dropped reason=session-begin presses=2"));
    CHECK(!p.lane.Busy() && p.lane.queued_presses==0 && p.lane.queued.IsZero() && !p.lane.run_waits && !p.lane.undrawn);
    p.Same("a session begins while a check runs");
    p.a.NewRuntime();p.b.NewRuntime();
    p.PressBoth(LiveHandButton::left);
    p.Settle();p.AdvanceBoth();
    CHECK(p.Settled());
    const auto entered=p.a.screen.runtime->Status().placement.hand_entered;
    CHECK(entered && *entered==SumOf({LiveHandButton::left}) && p.lane.queued_presses==0);
    p.Same("the next session");
    Tally(p.a);
}
// A refusal by the envelope and one by the cover check, after presses that are each accepted.
void RefusedByTheChecks(){
    for(const auto button:{LiveHandButton::right,LiveHandButton::turn_clockwise}){
        Pair p;
        for(int i=0;i<9;++i){
            p.PressBoth(button);p.Settle();p.AdvanceBoth();
            p.BakeDraw();p.AdvanceBoth();
            p.Same("press "+std::to_string(i));
        }
        CHECK(p.a.screen.runtime->Status().placement.counters.hand_refused>=1 && !p.lane.notice.empty());
        Tally(p.a);
    }
}
// A sum that waits would leave the range of the counts: the press is refused with its sentence and nothing is added.
void RefusedByTheRange(){
    Pair p;
    p.Hold();
    p.PressBoth(LiveHandButton::right);
    CHECK(p.WaitEntered(1));
    p.lane.queued.seam_dx=std::numeric_limits<std::int32_t>::min()+1;p.old.hand_queued.seam_dx=std::numeric_limits<std::int32_t>::min()+1;
    CHECK(p.lane.Press(LiveHandButton::right,false)==LiveHandPressResult::refused_range);
    p.old.hand_fine=false;p.old.PressLiveHand(LiveHandButton::right);
    CHECK(p.lane.queued_presses==0 && p.lane.queued.seam_dx==std::numeric_limits<std::int32_t>::min()+1);
    CHECK(p.lane.notice==LiveHandRefusalText([]{LiveHandResult r;r.outcome=LiveHandOutcome::refused_range;return r;}()));
    p.Same("a sum out of range");
    p.lane.queued={};p.old.hand_queued={};
    p.Release();p.Settle();p.AdvanceBoth();
    p.Same("a sum out of range, let go");
    Tally(p.a);
}
// The refusal of the estimate button is on the screen while a hand step is checked: it stays until the hand has stopped moving.
void EstimateRefusalDuringAStep(){
    Pair p;
    // What this situation rests on: the session began with an estimate asked for, which an accepted check withdraws.
    CHECK(p.a.screen.runtime->Status().placement.activity==LivePlacementActivity::requested);
    p.PressBoth(LiveHandButton::right);
    p.lane.SetNotice(LiveEstimateRefusedByHandText());p.old.SetLiveNotice(LiveEstimateRefusedByHandText());
    p.Settle();p.AdvanceBoth();
    CHECK(p.lane.notice==LiveEstimateRefusedByHandText() && p.lane.notice_after_hand==LiveHandWithdrewEstimateText());
    p.Same("the refusal stays while the position is not drawn");
    CHECK(p.Settled());
    CHECK(p.lane.notice==LiveHandWithdrewEstimateText());   // what the accepted check said, which waited behind the refusal
    p.Same("the refusal goes when the hand has stopped");
    Tally(p.a);
}

void SameAsTheWindowBefore(){
    unsigned scripts=0;
    for(unsigned seed=1;seed<=160;++seed){
        std::string trace;
        const auto difference=RunScript(seed,40,trace);
        ++scripts;
        if(!difference.empty()){Check(false,"script "+std::to_string(seed)+" differs: "+difference);return;}
    }
    Check(scripts==160,"every script ran");
    OvertakenOnce();OvertakenUntilGivingUp();StopDuringACheck();DrainDuringACheck();RefusedByTheChecks();RefusedByTheRange();EstimateRefusalDuringAStep();
    // The runs reach the places that matter: a place that none of them reaches is a place that the comparison does not see.
    Check(totals.queued>0,"the runs queue presses");
    Check(totals.runs>0,"the runs check a sum of presses that waited");
    Check(totals.dropped>0,"the runs drop presses");
    Check(totals.overtaken>0,"the runs run an overtaken check again");
    Check(totals.stale_dropped>0,"the runs give an overtaken check up");
    Check(totals.refused_range>0,"the runs refuse a sum out of range");
    Check(totals.envelope>0,"the runs have a check refused by the envelope");
    Check(totals.cover>0,"the runs have a check refused by the cover");
    std::cout<<"scripts: "<<scripts<<", queued presses: "<<totals.queued<<", queue runs: "<<totals.runs<<", dropped lines: "<<totals.dropped<<", overtaken: "<<totals.overtaken
        <<", given up: "<<totals.stale_dropped<<", range: "<<totals.refused_range<<", envelope: "<<totals.envelope<<", cover: "<<totals.cover<<'\n';
}

// ---- The situations, on the lane alone ----
// The window's own script of a burst: p press, k wait for the check that runs, b the worker bakes, w the screen draws, a the tick.
void Burst(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    struct Press {LiveHandButton button;bool fine;};
    const std::vector<Press> presses{{LiveHandButton::right,false},{LiveHandButton::right,false},{LiveHandButton::up,false},{LiveHandButton::left,false},
        {LiveHandButton::turn_clockwise,false},{LiveHandButton::down,true},{LiveHandButton::right,true},{LiveHandButton::turn_counter_clockwise,true},
        {LiveHandButton::up,true},{LiveHandButton::up,false},{LiveHandButton::left,true},{LiveHandButton::right,false},{LiveHandButton::down,false},
        {LiveHandButton::turn_counter_clockwise,false}};
    ex::HandCounts total{};
    for(const auto& press:presses)total=ex::AddHandCounts(total,LiveHandCountsOf(press.button,press.fine));
    size_t next=0;bool order_seen=false,never_said_not_drawn=true;
    const std::string script="p k p b p p a w a p p k p b p w a k p p b a w a k p b p w a k p p";
    for(const char step:script){
        switch(step){
        case 'p':if(next<presses.size()){(void)lane.Press(presses[next].button,presses[next].fine);++next;}break;
        case 'k':WaitReady(lane.future);break;
        case 'b':WaitReady(lane.future);s.Bake();break;
        case 'w':s.Draw();break;
        case 'a':WaitReady(lane.future);lane.Advance();break;
        }
        if(Contains(lane.notice,"描いている途中"))never_said_not_drawn=false;
        if(step=='p' && lane.queued_presses>0)order_seen=true;
    }
    CHECK(next==presses.size());
    for(int i=0;i<3000 && (lane.Busy() || s.screen.runtime->Status().placement.hand_wanted || !s.screen.runtime->DrawnWithPlacement(s.screen.drawn) || lane.undrawn);++i){
        WaitReady(lane.future);lane.Advance();s.Bake();s.Draw();std::this_thread::sleep_for(2ms);
    }
    const auto status=s.screen.runtime->Status();
    CHECK(order_seen && never_said_not_drawn && !Contains(lane.notice,"反映していません"));
    CHECK(status.placement.counters.hand_refused==0);
    CHECK(!lane.Busy() && lane.queued_presses==0 && lane.queued.IsZero() && !lane.run_waits && !lane.undrawn);
    CHECK(status.placement.source==LivePlacementSource::manual && status.placement.hand_entered && *status.placement.hand_entered==total);
    CHECK(s.screen.runtime->DrawnWithPlacement(s.screen.drawn));
    CHECK(HasLine(s.screen.lines,"route=queue") && HasLine(s.screen.lines,"awaiting_draw=1") && HasLine(s.screen.lines,"route=start") &&
        HasLine(s.screen.lines,"C ui_live_hand_queue_run presses=") && !HasLine(s.screen.lines,"ui_live_hand_presses_dropped"));
    // The sums were checked together: fewer checks than presses.
    CHECK(s.entered.load()>=2 && s.entered.load()<14);
}

// A press while a check runs waits; the sum is checked once; the check is never run on the caller's thread.
void PressWhileACheckRuns(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    s.HoldChecks();
    CHECK(lane.Press(LiveHandButton::right,false)==LiveHandPressResult::started);
    CHECK(s.WaitEntered(1) && lane.future.valid() && lane.Busy());
    CHECK(lane.Press(LiveHandButton::right,false)==LiveHandPressResult::queued && lane.queued_presses==1);
    CHECK(lane.Press(LiveHandButton::up,false)==LiveHandPressResult::queued && lane.queued_presses==2);
    CHECK(lane.queued==ex::AddHandCounts(LiveHandCountsOf(LiveHandButton::right,false),LiveHandCountsOf(LiveHandButton::up,false)));
    s.ReleaseChecks();
    WaitReady(lane.future);lane.Advance();   // accepted: the next run waits for the picture
    CHECK(lane.undrawn && lane.run_waits && lane.queued_presses==2);
    s.Bake();s.Draw();lane.Advance();        // drawn: the sum is checked once
    CHECK(lane.future.valid() && lane.last_presses==2 && lane.queued_presses==0);
    CHECK(HasLine(s.screen.lines,"C ui_live_hand_queue_run presses=2"));
    WaitReady(lane.future);lane.Advance();
    CHECK(s.entered.load()==2);
}
// Presses that add up to nothing are not checked.
void PressesThatAddUpToNothing(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    s.HoldChecks();
    (void)lane.Press(LiveHandButton::up,false);
    CHECK(s.WaitEntered(1));
    (void)lane.Press(LiveHandButton::left,false);(void)lane.Press(LiveHandButton::right,false);
    CHECK(lane.queued_presses==2 && lane.queued.IsZero());
    s.ReleaseChecks();
    WaitReady(lane.future);lane.Advance();
    CHECK(!lane.run_waits && lane.queued_presses==0);
    CHECK(HasLine(s.screen.lines,"C ui_live_hand_queue_run presses=2") && HasLine(s.screen.lines,"sum_is_zero=1"));
    CHECK(s.entered.load()==1);
}
// The smallest step (1 px): the step switch at it and the size given with the press enter the same count and say the same word in the log. Four of them
// are one fine step, and the way back is the position before the first press.
void TheSmallestStep(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    CHECK(lane.step==LiveHandStepSize::coarse);   // the switch starts at the coarse step
    const auto start=s.screen.runtime->Status().placement;
    const auto entered=[&]{return s.screen.runtime->Status().placement.hand_entered;};
    const auto settle=[&]{WaitReady(lane.future);lane.Advance();s.Bake();s.Draw();lane.Advance();};
    const auto line_of=[&](std::size_t from){return s.screen.lines.size()>from?s.screen.lines[from]:std::string();};
    const auto one=LiveHandCountsOf(LiveHandButton::right,LiveHandStepSize::pixel);
    CHECK(one==H(-1,0,0));
    lane.step=LiveHandStepSize::pixel;
    auto before=s.screen.lines.size();
    CHECK(lane.Press(LiveHandButton::right)==LiveHandPressResult::started);
    CHECK(Contains(line_of(before),"button=right step=pixel delta_seam_dx_counts=-1 delta_seam_dy_counts=0 delta_rotation_counts=0 "));
    settle();
    CHECK(entered()==std::optional<ex::HandCounts>(one));
    // The size of the press is used and the switch is not read.
    lane.step=LiveHandStepSize::coarse;
    before=s.screen.lines.size();
    CHECK(lane.Press(LiveHandButton::right,LiveHandStepSize::pixel,s.screen.runtime->Status().placement.serial)==LiveHandPressResult::started);
    CHECK(Contains(line_of(before),"button=right step=pixel delta_seam_dx_counts=-1 "));
    settle();
    for(int i=0;i<2;++i){CHECK(lane.Press(LiveHandButton::right,LiveHandStepSize::pixel)==LiveHandPressResult::started);settle();}
    CHECK(entered()==std::optional<ex::HandCounts>(LiveHandCountsOf(LiveHandButton::right,LiveHandStepSize::fine)));
    for(int i=0;i<4;++i){CHECK(lane.Press(LiveHandButton::left,LiveHandStepSize::pixel)==LiveHandPressResult::started);settle();}
    const auto back=s.screen.runtime->Status().placement;
    CHECK(!back.hand_entered && back.source==start.source && back.mapping.pose.tx_mm==start.mapping.pose.tx_mm && back.mapping.pose.ty_mm==start.mapping.pose.ty_mm &&
        back.mapping.pose.rz_deg==start.mapping.pose.rz_deg);
    // The three sizes in one waiting sum: 12 px, 4 px and 1 px to the right are 17 px.
    s.HoldChecks();
    const int entered_now=s.entered.load();
    CHECK(lane.Press(LiveHandButton::up,LiveHandStepSize::pixel)==LiveHandPressResult::started);
    CHECK(s.WaitEntered(entered_now+1));
    for(const auto size:{LiveHandStepSize::coarse,LiveHandStepSize::fine,LiveHandStepSize::pixel})CHECK(lane.Press(LiveHandButton::right,size)==LiveHandPressResult::queued);
    CHECK(lane.queued==H(-17,0,0) && lane.queued_presses==3);
    s.ReleaseChecks();
    WaitReady(lane.future);lane.Advance();(void)lane.Drain();
}
// A refused check takes what waited with it, and the sentence says how many.
void ARefusedCheckTakesWhatWaited(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    s.HoldChecks();
    // A press whose sum goes beyond the envelope's count: refused by the check.
    const int steps=static_cast<int>(kEnvelopeCounts/std::abs(LiveHandCountsOf(LiveHandButton::right,false).seam_dx))+1;
    CHECK(lane.Press(LiveHandButton::right,false)==LiveHandPressResult::started);
    CHECK(s.WaitEntered(1));
    for(int i=1;i<steps;++i)CHECK(lane.Press(LiveHandButton::right,false)==LiveHandPressResult::queued);
    s.ReleaseChecks();
    WaitReady(lane.future);lane.Advance();   // the first press is accepted
    CHECK(lane.run_waits && lane.queued_presses==static_cast<unsigned>(steps-1));
    s.Bake();s.Draw();lane.Advance();        // the sum of all of them is checked: refused by the envelope
    WaitReady(lane.future);lane.Advance();
    CHECK(!lane.Busy() && lane.queued_presses==0 && lane.queued.IsZero());
    CHECK(!lane.notice.empty() && s.screen.runtime->Status().placement.counters.hand_refused>=1);
}
// A position that is not drawn is waited for, and dropped with its sentence after the limit.
void NotDrawnInTime(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    CHECK(lane.Press(LiveHandButton::right,false)==LiveHandPressResult::started);
    WaitReady(lane.future);lane.Advance();   // accepted, and not drawn yet
    CHECK(lane.undrawn && s.screen.runtime->Status().placement.hand_wanted);
    CHECK(lane.Press(LiveHandButton::up,false)==LiveHandPressResult::queued && lane.run_waits);
    s.Pass(4s);lane.Advance();
    CHECK(lane.run_waits && lane.queued_presses==1);   // still waiting inside the limit
    s.Pass(2s);lane.Advance();
    CHECK(!lane.run_waits && lane.queued_presses==0 && lane.queued.IsZero());
    CHECK(HasLine(s.screen.lines,"reason=not-drawn-in-time presses=1"));
    CHECK(!lane.notice.empty() && Contains(lane.notice,LiveHandQueueLostText(1)));
}
// Live stops while presses wait: they are dropped and the host is told.
void LiveStopsWhilePressesWait(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    (void)lane.Press(LiveHandButton::right,false);
    WaitReady(lane.future);lane.Advance();
    (void)lane.Press(LiveHandButton::up,false);(void)lane.Press(LiveHandButton::down,false);
    CHECK(lane.queued_presses==2 && lane.run_waits);
    s.screen.stopping=true;
    lane.Advance();
    CHECK(!lane.run_waits && lane.queued_presses==0 && s.screen.stop_lost_total==2);
    CHECK(HasLine(s.screen.lines,"reason=live-stopped presses=2") && lane.notice==LiveHandQueueLostText(2,true));
}
// A capture takes the drawn position: what waited is dropped and counted for the capture's rows.
void ACaptureDropsWhatWaited(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    s.HoldChecks();
    (void)lane.Press(LiveHandButton::right,false);
    CHECK(s.WaitEntered(1));
    (void)lane.Press(LiveHandButton::up,false);
    const bool hand_waited=s.screen.runtime->Status().placement.hand_wanted.has_value();
    const auto begin=s.screen.runtime->BeginCapture(s.screen.drawn);
    CHECK(begin.admission==LiveCaptureAdmission::accepted);
    // a check still runs while the capture holds P: a press is refused at once
    CHECK(lane.Press(LiveHandButton::down,false)==LiveHandPressResult::refused_capturing);
    lane.OnPairCaptureTaken(begin.dropped_pending,hand_waited);
    CHECK(lane.capture_dropped && lane.capture_unentered_presses==2 && lane.queued_presses==0 && !lane.run_waits);
    CHECK(lane.notice==LiveHandDroppedByCaptureText());
    s.ReleaseChecks();
    WaitReady(lane.future);lane.Advance();
    s.screen.runtime->EndCapture();
    CHECK(!lane.capture_dropped && !lane.Busy());
    // one camera's capture: what waits is dropped and counted, and the check that runs goes on
    LaneRun one;
    one.session.HoldChecks();
    (void)one.lane.Press(LiveHandButton::right,false);
    CHECK(one.session.WaitEntered(1));
    (void)one.lane.Press(LiveHandButton::up,false);
    one.lane.DropWaitingForOneCamera();
    CHECK(one.lane.capture_unentered_one_camera && one.lane.capture_unentered_presses==1 && one.lane.queued_presses==0 && one.lane.future.valid());
    one.session.ReleaseChecks();
    WaitReady(one.lane.future);
}
// A session begins: the check that runs is waited for and what waited is dropped.
void ASessionBegins(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    (void)lane.Press(LiveHandButton::right,false);
    WaitReady(lane.future);lane.Advance();
    (void)lane.Press(LiveHandButton::up,false);
    CHECK(lane.queued_presses==1 && lane.undrawn);
    CHECK(lane.Drain()==1);
    CHECK(!lane.Busy() && lane.queued_presses==0 && !lane.undrawn && lane.stop_lost_presses==0);
    CHECK(HasLine(s.screen.lines,"reason=session-begin presses=1"));
}
// No session: nothing is done, and the log says so.
void NoSession(){
    LaneRun run;
    run.session.screen.runtime.reset();
    CHECK(run.lane.Press(LiveHandButton::left,false)==LiveHandPressResult::no_session);
    CHECK(HasLine(run.session.screen.lines,"C ui_live_hand refused=no-session") && !run.lane.future.valid());
    CHECK(run.lane.Press(LiveHandButton::left,false,7)==LiveHandPressResult::no_session);
}
// An exception of the check is turned by the machine into a refusal with the exception's text, and the lane says nothing of its own. An exception of the
// step itself (here the runtime's log, after the check) reaches the lane: its text is redacted, then logged, and the press is refused with the error's sentence.
void ACheckThatThrows(){
    {
        LaneRun run;
        auto& s=run.session;auto& lane=run.lane;
        s.throw_in_check=true;
        CHECK(lane.Press(LiveHandButton::right,false)==LiveHandPressResult::started);
        WaitReady(lane.future);lane.Advance();
        LiveHandResult error;error.outcome=LiveHandOutcome::refused_error;
        CHECK(!lane.Busy() && lane.notice==LiveHandRefusalWithQueueText(LiveHandRefusalText(error,false,false),0));
        CHECK(!HasLine(s.screen.lines,"C live_hand_step result=error") && s.RuntimeLines("C live_hand_step result=error")==1);
    }
    {
        Session s;
        std::atomic<int> redacted{0};
        auto host=HostOf(s);
        host.redact=[&redacted](std::string_view text){
            ++redacted;
            std::string out(text);
            const auto at=out.find("C:");
            if(at!=std::string::npos)out.replace(at,out.size()-at,"PATH");
            return out;
        };
        LiveHandLane lane{host};
        s.throw_in_log=true;
        CHECK(lane.Press(LiveHandButton::right,false)==LiveHandPressResult::started);
        WaitReady(lane.future);
        s.throw_in_log=false;
        lane.Advance();
        CHECK(redacted.load()==1);
        CHECK(HasLine(s.screen.lines,"C live_hand_step result=error detail=the log broke at PATH") && !HasLine(s.screen.lines,"private"));
        LiveHandResult error;error.outcome=LiveHandOutcome::refused_error;
        CHECK(!lane.Busy() && !lane.notice.empty() && Contains(lane.notice,LiveHandRefusalText(error,false,false)));
    }
}

// A position corrected from the photos waits to be drawn (#437): a press that comes meanwhile waits with the others (it is not refused, and no check
// runs), and the notice of a capture that was refused as not drawn stays although the screen is drawn with P. Once the position is drawn (P is it, and
// the picture was drawn with it), the notice goes and the sum is checked once; when the position is dropped instead, the same happens with P as it was.
void APositionCorrectedFromThePhotosWaits(){
    const ex::RegisteredMapping corrected{Pose{0,0,0.4,2.0,0.0,0.0},{},std::nullopt};
    for(const bool drawn:{true,false}){
        LaneRun run;
        auto& s=run.session;auto& lane=run.lane;
        const auto begin=s.screen.runtime->BeginCapture(s.screen.drawn);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant);
        if(!begin.grant)return;
        CHECK(s.screen.runtime->ApplyCapture(corrected,std::string(kLiveCapturePhotoCorrectedLevel),kSha,std::nullopt,begin.grant->serial));
        CHECK(s.screen.runtime->Status().placement.photo_corrected_wanted.has_value() && s.screen.runtime->DrawnWithPlacement(s.screen.drawn));
        // The capture button while it waits: refused as not drawn, and the window's notice goes once the screen is drawn.
        CHECK(s.screen.runtime->BeginCapture(s.screen.drawn).admission==LiveCaptureAdmission::not_drawn);
        const auto refusal=LiveCaptureRefusalText(LiveCaptureAdmission::not_drawn);
        lane.SetNotice(refusal,true);
        const auto refused_before=s.screen.runtime->Status().placement.counters.hand_refused;
        CHECK(lane.Press(LiveHandButton::right,false)==LiveHandPressResult::queued && lane.run_waits && lane.queued_presses==1);
        CHECK(HasLine(s.screen.lines,"awaiting_draw=1 route=queue"));
        lane.Advance();
        CHECK(lane.notice==refusal && lane.run_waits && lane.queued_presses==1 && !lane.future.valid() && s.entered.load()==0);
        if(drawn){
            s.Bake();   // P becomes the corrected position; the picture is not drawn with it yet
            CHECK(!s.screen.runtime->Status().placement.photo_corrected_wanted && LivePlacementSameMapping(s.screen.runtime->Status().placement.mapping,corrected));
            lane.Advance();
            CHECK(lane.notice==refusal && lane.run_waits && !lane.future.valid());
            s.Draw();
        }else{
            s.screen.runtime->DropWaitingCorrection("worker-start-failed");
            CHECK(s.screen.runtime->Status().placement.photo_corrected_not_drawn);
        }
        lane.Advance();   // drawn with P, nothing waits: the notice goes and the sum is checked once
        CHECK(lane.notice.empty() && !lane.run_waits && lane.queued_presses==0 && lane.future.valid() && lane.last_presses==1);
        CHECK(HasLine(s.screen.lines,"C ui_live_hand_queue_run presses=1"));
        WaitReady(lane.future);lane.Advance();
        CHECK(s.entered.load()==1 && s.screen.runtime->Status().placement.hand_wanted==LiveHandCountsOf(LiveHandButton::right,false));
        CHECK(s.screen.runtime->Status().placement.counters.hand_refused==refused_before);
    }
}

// ---- The judgement of seen_serial ----
void SeenSerial(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    const auto serial0=s.screen.runtime->Status().placement.serial;
    // A hand step changes P; no hand step counts as a change that "no hand step made".
    CHECK(lane.last_non_hand_serial==0);
    CHECK(lane.Press(LiveHandButton::right,false,serial0)==LiveHandPressResult::started);
    WaitReady(lane.future);lane.Advance();s.Bake();s.Draw();lane.Advance();
    const auto serial1=s.screen.runtime->Status().placement.serial;
    CHECK(serial1>serial0);
    // The picture before the hand step is still a picture that a press may be made on: only a change that no hand step made takes it away.
    CHECK(lane.Press(LiveHandButton::right,false,serial0)==LiveHandPressResult::started);
    WaitReady(lane.future);lane.Advance();s.Bake();s.Draw();lane.Advance();
    const auto serial2=s.screen.runtime->Status().placement.serial;
    CHECK(serial2>serial1);
    const auto sum_before=lane.queued;const auto entered_before=s.entered.load();const auto lines_before=s.screen.lines.size();
    // Something other than a hand step changed P at serial2 (a new condition, a shot): the pictures before it are refused.
    lane.NoteNonHandPlacementChange(serial2);
    CHECK(lane.Press(LiveHandButton::up,false,serial1)==LiveHandPressResult::refused_seen_stale);
    CHECK(lane.notice==LiveHandSeenSerialStaleText());
    CHECK(!lane.Busy() && lane.queued_presses==0 && lane.queued==sum_before && !lane.future.valid());
    CHECK(s.screen.runtime->Status().placement.serial==serial2 && s.entered.load()==entered_before);
    CHECK(s.screen.lines.size()==lines_before+1 && Contains(s.screen.lines.back(),"refused=seen-serial-stale") &&
        Contains(s.screen.lines.back(),"seen_serial="+std::to_string(serial1)) && Contains(s.screen.lines.back(),"last_non_hand_serial="+std::to_string(serial2)));
    // A serial that P has not reached is refused with the same sentence and another code.
    lane.SetNotice({});
    CHECK(lane.Press(LiveHandButton::up,false,serial2+1)==LiveHandPressResult::refused_seen_ahead);
    CHECK(lane.notice==LiveHandSeenSerialStaleText() && Contains(s.screen.lines.back(),"refused=seen-serial-ahead"));
    CHECK(!lane.Busy() && s.screen.runtime->Status().placement.serial==serial2);
    // The serial of now, and one that is not older than the last change, is taken (it waits when a check runs, as any press).
    const int entered_now=s.entered.load();
    s.HoldChecks();
    CHECK(lane.Press(LiveHandButton::up,false,serial2)==LiveHandPressResult::started);
    CHECK(s.WaitEntered(entered_now+1));
    CHECK(lane.Press(LiveHandButton::up,false,serial2)==LiveHandPressResult::queued);
    // While a check runs and a press waits, a picture that is too old and a serial that is too new are refused, and what waits is not changed.
    {
        const auto waiting_sum=lane.queued;const auto waiting_presses=lane.queued_presses;const bool waits=lane.run_waits;const bool in_flight=lane.future.valid();
        const auto lines_then=s.screen.lines.size();
        CHECK(lane.Press(LiveHandButton::up,false,serial1)==LiveHandPressResult::refused_seen_stale);
        CHECK(lane.Press(LiveHandButton::up,false,serial2+1)==LiveHandPressResult::refused_seen_ahead);
        CHECK(lane.queued==waiting_sum && lane.queued_presses==waiting_presses && lane.run_waits==waits && lane.future.valid()==in_flight);
        CHECK(s.entered.load()==entered_now+1 && s.screen.lines.size()==lines_then+2 && s.screen.runtime->Status().placement.serial==serial2);
    }
    s.ReleaseChecks();
    WaitReady(lane.future);lane.Advance();
    CHECK(lane.queued_presses==1);
    // The size of one press can be given: the step switch is not read.
    lane.step=LiveHandStepSize::coarse;
    s.Bake();s.Draw();lane.Advance();WaitReady(lane.future);lane.Advance();
    const auto before=s.screen.lines.size();
    s.Bake();s.Draw();
    CHECK(lane.Press(LiveHandButton::left,true,s.screen.runtime->Status().placement.serial)!=LiveHandPressResult::no_session);
    CHECK(Contains(s.screen.lines[before],"step=fine"));
    // The stop of Live and a new session do not take the last change away: P's serial goes on.
    WaitReady(lane.future);lane.Advance();(void)lane.Drain();
    CHECK(lane.last_non_hand_serial==serial2);
}

// ---- The button "back to automatic" (#437) ----
// The nine numbers of P, compared to the bit.
bool SameNine(const ex::RegisteredMapping& a,const ex::RegisteredMapping& b){
    const auto nine=[](const ex::RegisteredMapping& m){return std::array<double,9>{m.pose.rx_deg,m.pose.ry_deg,m.pose.rz_deg,m.pose.tx_mm,m.pose.ty_mm,m.pose.tz_percent,
        m.surface.h0_mm,m.surface.slope_x,m.surface.slope_y};};
    const auto x=nine(a),y=nine(b);
    return std::memcmp(x.data(),y.data(),sizeof(double)*9)==0;
}
LiveHandResult OutcomeOf(LiveHandOutcome outcome){LiveHandResult result;result.outcome=outcome;return result;}
// The lane's press is the window's statements as they were: after every action the notice, the state and the log lines of the two are the same, in each
// situation of the button. What each situation says is fixed on the lane's side.
void ReturnToAutomaticSameAsTheWindowBefore(){
    const auto code=[](LiveHandOutcome outcome){return std::string("C ui_live_return_to_automatic result=")+std::string(LiveHandOutcomeCode(outcome))+" quality_accepted=0";};
    // No session: nothing is done, and one line says so.
    {
        Pair p;
        p.a.screen.runtime.reset();p.b.screen.runtime.reset();
        const auto press=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(press.kind==LiveReturnPressResult::no_session);
        CHECK(p.a.screen.lines==p.b.screen.lines && p.lane.notice==p.old.live_notice && p.lane.notice.empty());
        CHECK(p.a.screen.lines.size()==1 && p.a.screen.lines[0]=="C ui_live_return_to_automatic result=no-session quality_accepted=0");
    }
    // Nothing was entered by hand: refused with its sentence, and P is not changed.
    {
        Pair p;
        const auto serial=p.a.screen.runtime->Status().placement.serial;
        const auto press=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(press.kind==LiveReturnPressResult::answered && press.result.outcome==LiveHandOutcome::refused_zero);
        CHECK(p.lane.notice==LiveReturnToAutomaticText(OutcomeOf(LiveHandOutcome::refused_zero)) && !p.lane.notice_until_drawn);
        CHECK(p.a.screen.lines.size()==1 && p.a.screen.lines[0]==code(LiveHandOutcome::refused_zero) && p.a.screen.runtime->Status().placement.serial==serial);
        p.Same("nothing entered by hand");
    }
    // A check of a hand press runs, or presses wait: the button is not pressed through, and says why. Nothing of the machine is touched.
    {
        Pair p;
        p.Hold();
        p.PressBoth(LiveHandButton::right);
        CHECK(p.WaitEntered(1));
        const auto serial=p.a.screen.runtime->Status().placement.serial;
        const auto press=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(press.kind==LiveReturnPressResult::hand_busy && p.lane.notice==LiveEstimateRefusedByHandText() && !p.lane.notice_until_drawn);
        CHECK(HasLine(p.a.screen.lines,"C ui_live_return_to_automatic result=hand-busy presses_waiting=0 quality_accepted=0"));
        p.PressBoth(LiveHandButton::up);   // a press waits behind the check
        const auto waiting=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(waiting.kind==LiveReturnPressResult::hand_busy && HasLine(p.a.screen.lines,"result=hand-busy presses_waiting=1 quality_accepted=0"));
        CHECK(p.a.screen.runtime->Status().placement.serial==serial && !p.a.screen.runtime->Status().placement.hand_wanted);
        p.Same("a check runs");
        p.Release();
        CHECK(p.Settled());
        p.Same("the checks ended");
    }
    // After hand steps: P goes back to the position before them, to the bit, with its source and no hand mark, once drawn. Pressed again before it is drawn,
    // it says that it is going back; pressed again after, it says that nothing was entered.
    {
        Pair p;
        const auto before_hand=p.a.screen.runtime->Status().placement;
        p.PressBoth(LiveHandButton::right);
        CHECK(p.Settled());
        p.PressBoth(LiveHandButton::turn_clockwise);
        CHECK(p.Settled());
        const auto by_hand=p.a.screen.runtime->Status().placement;
        CHECK(by_hand.source==LivePlacementSource::manual && by_hand.hand_entered && !SameNine(by_hand.mapping,before_hand.mapping));
        const auto press=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(press.kind==LiveReturnPressResult::answered && press.result.outcome==LiveHandOutcome::accepted);
        CHECK(p.lane.notice==LiveReturnToAutomaticText(OutcomeOf(LiveHandOutcome::accepted)) && p.lane.notice_until_drawn);
        CHECK(p.a.screen.lines.back()==code(LiveHandOutcome::accepted));
        p.Same("pressed");
        const auto going=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(going.kind==LiveReturnPressResult::answered && going.result.outcome==LiveHandOutcome::refused_zero);
        CHECK(p.lane.notice==LiveReturnToAutomaticText(going.result,false,true));
        CHECK(p.lane.notice!=LiveReturnToAutomaticText(going.result,false,false));
        p.Same("pressed while it goes back");
        CHECK(p.Settled());
        const auto back=p.a.screen.runtime->Status().placement;
        CHECK(SameNine(back.mapping,before_hand.mapping) && back.source==before_hand.source && !back.hand_entered && back.hand_returned && back.serial==by_hand.serial+1);
        p.Same("drawn");
        const auto again=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(again.result.outcome==LiveHandOutcome::refused_zero && p.lane.notice==LiveReturnToAutomaticText(again.result) && p.a.screen.runtime->Status().placement.serial==back.serial);
        p.Same("pressed after it went back");
    }
    // Live is stopping, a capture holds P, the screen is not drawn with the position yet: refused with the sentence of each, and P stays as it was.
    {
        Pair p;
        p.PressBoth(LiveHandButton::right);
        CHECK(p.Settled());
        const auto by_hand=p.a.screen.runtime->Status().placement;
        p.Stopping(true);
        const auto stopped=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(stopped.result.outcome==LiveHandOutcome::refused_stopped && p.lane.notice==LiveReturnToAutomaticText(stopped.result) && !p.lane.notice_until_drawn);
        p.Stopping(false);
        p.PairCapture();
        const auto capturing=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(capturing.result.outcome==LiveHandOutcome::refused_capturing && p.lane.notice==LiveReturnToAutomaticText(capturing.result));
        p.EndCapture();
        p.lane.SetNotice({});p.old.SetLiveNotice({});
        p.a.screen.drawn=std::make_shared<const FixedPreviewPlan>(p.a.plan);p.b.screen.drawn=std::make_shared<const FixedPreviewPlan>(p.b.plan);
        const auto undrawn=p.lane.PressReturnToAutomatic();p.old.PressReturnToAutomatic();
        CHECK(undrawn.result.outcome==LiveHandOutcome::refused_not_drawn && p.lane.notice==LiveReturnToAutomaticText(undrawn.result) && p.lane.notice_until_drawn);
        const auto now=p.a.screen.runtime->Status().placement;
        CHECK(now.serial==by_hand.serial && SameNine(now.mapping,by_hand.mapping) && now.hand_entered);
        p.Same("refused");
        CHECK(p.Settled());
        CHECK(p.lane.PressReturnToAutomatic().result.outcome==LiveHandOutcome::accepted);
    }
}
// A host without the button "自動調整" is not told to press it; the words are the window's in every other case.
void ReturnToAutomaticForAHostWithoutTheEstimateButton(){
    LaneRun run;
    auto& s=run.session;auto& lane=run.lane;
    (void)lane.Press(LiveHandButton::right,false);
    WaitReady(lane.future);lane.Advance();s.Bake();s.Draw();lane.Advance();
    const auto press=lane.PressReturnToAutomatic(false);
    CHECK(press.kind==LiveReturnPressResult::answered && press.result.outcome==LiveHandOutcome::accepted);
    CHECK(lane.notice==LiveReturnToAutomaticText(press.result,false,false,false,false) && lane.notice==LiveReturnToAutomaticText(press.result));
    CHECK(lane.notice_until_drawn && s.screen.lines.back()=="C ui_live_return_to_automatic result=accepted quality_accepted=0");
    s.Bake();s.Draw();lane.Advance();
    CHECK(!s.screen.runtime->Status().placement.hand_entered && s.screen.runtime->Status().placement.source==LivePlacementSource::fixed_condition);
}

// ---- The button "自動調整" (#437) ----
// The lane's press is the window's statements as they were (AskLiveEstimate at 4475cefd, live_hand_lane_reference.hpp): after every press the answer to
// the button, the notice, the state and the log lines of the two are the same, in each situation of the button. What each situation says is fixed on the
// lane's side: the first session (its estimate is asked for at the start), after the estimate decided nothing, a second press while one is asked for, an
// estimate that was stopped, a check of a hand press that runs or presses that wait, a hand position that is not drawn yet, after the hand moved, a capture,
// and a position corrected from the photos that waits to be drawn.
std::string EstimateLine(const char* result){return std::string("C ui_live_estimate_requested=1 result=")+result+" quality_accepted=0";}
LiveEstimatePress PressEstimateBoth(Pair& p){
    const auto press=p.lane.PressEstimate(p.a.screen.drawn);
    const bool old_taken=p.old.AskLiveEstimate(p.b.screen.drawn);
    Check(press.Taken()==old_taken,"the button is taken as the window took it");
    return press;
}
LivePlacementActivity ActivityOf(Session& s){return s.screen.runtime->Status().placement.activity;}
void PressEstimateSameAsTheWindowBefore(){
    // No session: nothing is done, nothing is logged and nothing is said.
    {
        Pair p;
        p.a.screen.runtime.reset();p.b.screen.runtime.reset();
        const auto press=PressEstimateBoth(p);
        CHECK(press.kind==LiveEstimatePressResult::no_session && !press.Taken());
        CHECK(p.a.screen.lines.empty() && p.b.screen.lines.empty() && p.lane.notice.empty() && p.lane.notice==p.old.live_notice);
    }
    // A runtime without a live estimate (the condition has no registration.live): the same, and nothing is asked of the machine.
    {
        Pair p;
        p.a.live=false;p.b.live=false;p.a.NewRuntime();p.b.NewRuntime();
        const auto press=PressEstimateBoth(p);
        CHECK(press.kind==LiveEstimatePressResult::disabled && !press.Taken());
        CHECK(p.a.screen.lines.empty() && p.lane.notice.empty() && ActivityOf(p.a)==LivePlacementActivity::idle);
        p.Same("no live estimate");
    }
    // The first session asked for its estimate when it began: the button while it is asked for is taken and says nothing more (the state row says "合成中").
    {
        Pair p;
        CHECK(ActivityOf(p.a)==LivePlacementActivity::requested);
        const auto press=PressEstimateBoth(p);
        CHECK(press.kind==LiveEstimatePressResult::answered && press.answer==LiveAskResult::busy && press.Taken());
        // #467: a press that finds the estimate running says so (it said nothing before, and a person shot before the estimate ended).
        CHECK(p.lane.notice==LiveEstimateRefusedText(LiveAskResult::busy) && !p.lane.notice.empty() && !p.lane.notice_until_drawn);
        CHECK(p.a.screen.lines.size()==1 && p.a.screen.lines.back()==EstimateLine("busy"));
        p.Same("the first session");
    }
    // The notice of a press that found the estimate running stays while it runs and goes once it is over (#467: it must not stay after it).
    {
        Pair p;
        const auto press=PressEstimateBoth(p);
        CHECK(press.answer==LiveAskResult::busy && p.lane.notice==LiveEstimateRefusedText(LiveAskResult::busy));
        p.AdvanceBoth();
        CHECK(ActivityOf(p.a)==LivePlacementActivity::requested && p.lane.notice==LiveEstimateRefusedText(LiveAskResult::busy));
        p.a.EstimateNothing();p.b.EstimateNothing();
        CHECK(ActivityOf(p.a)==LivePlacementActivity::idle);
        p.AdvanceBoth();
        CHECK(p.lane.notice.empty());
        p.Same("the busy notice ended with the estimate");
    }
    // The estimate of the start decided nothing: the button asks for one (no sentence), a second press while it is asked for is taken and says nothing,
    // and an estimate that was stopped while it ran is still asked for, so the button is busy again.
    {
        Pair p;
        p.a.EstimateNothing();p.b.EstimateNothing();
        CHECK(ActivityOf(p.a)==LivePlacementActivity::idle);
        const auto press=PressEstimateBoth(p);
        CHECK(press.kind==LiveEstimatePressResult::answered && press.answer==LiveAskResult::accepted);
        CHECK(p.lane.notice.empty() && !p.lane.notice_until_drawn && p.a.screen.lines.back()==EstimateLine("accepted") && ActivityOf(p.a)==LivePlacementActivity::requested);
        p.Same("asked");
        const auto again=PressEstimateBoth(p);
        CHECK(again.answer==LiveAskResult::busy && p.lane.notice==LiveEstimateRefusedText(LiveAskResult::busy) && p.a.screen.lines.back()==EstimateLine("busy"));
        p.Same("asked again");
        p.a.EstimateNothing(true);p.b.EstimateNothing(true);
        CHECK(ActivityOf(p.a)==LivePlacementActivity::requested);
        const auto stopped=PressEstimateBoth(p);
        CHECK(stopped.answer==LiveAskResult::busy && p.lane.notice==LiveEstimateRefusedText(LiveAskResult::busy));
        p.Same("stopped while it ran");
        p.a.EstimateNothing();p.b.EstimateNothing();
        CHECK(ActivityOf(p.a)==LivePlacementActivity::idle && PressEstimateBoth(p).answer==LiveAskResult::accepted);
        p.Same("asked after it decided nothing");
    }
    // A check of a hand press runs, then a press waits behind it: the button is not pressed through, no estimate is asked for, and the sentence says why.
    // Once the hand has stopped moving (its position drawn), the button asks for an estimate, which replaces the position set by hand.
    {
        Pair p;
        p.a.EstimateNothing();p.b.EstimateNothing();
        p.Hold();
        p.PressBoth(LiveHandButton::right);
        CHECK(p.WaitEntered(1));
        const auto busy=PressEstimateBoth(p);
        CHECK(busy.kind==LiveEstimatePressResult::hand_busy && busy.Taken() && p.lane.notice==LiveEstimateRefusedByHandText() && !p.lane.notice_until_drawn);
        CHECK(p.a.screen.lines.back()=="C ui_live_estimate_requested=1 result=hand-busy presses_waiting=0 awaiting_draw=0 quality_accepted=0");
        CHECK(ActivityOf(p.a)==LivePlacementActivity::idle);
        p.Same("a check runs");
        p.PressBoth(LiveHandButton::up);
        const auto waiting=PressEstimateBoth(p);
        CHECK(waiting.kind==LiveEstimatePressResult::hand_busy && HasLine(p.a.screen.lines,"result=hand-busy presses_waiting=1 awaiting_draw=0 quality_accepted=0"));
        p.Same("a press waits");
        p.Release();
        CHECK(p.Settled());
        p.Same("the hand stopped");
        const auto by_hand=p.a.screen.runtime->Status().placement;
        CHECK(by_hand.source==LivePlacementSource::manual && by_hand.hand_entered);
        const auto after_hand=PressEstimateBoth(p);
        CHECK(after_hand.kind==LiveEstimatePressResult::answered && after_hand.answer==LiveAskResult::accepted && !p.lane.undrawn);
        CHECK(ActivityOf(p.a)==LivePlacementActivity::requested && p.a.screen.lines.back()==EstimateLine("accepted"));
        p.Same("after the hand moved");
    }
    // The position of a hand check is accepted and waits to be drawn, then is P and the picture is not drawn with it: the button waits for the screen
    // (awaiting_draw=1). Drawn, it asks for an estimate, and the mark of the hand position comes down.
    {
        Pair p;
        p.a.EstimateNothing();p.b.EstimateNothing();
        p.PressBoth(LiveHandButton::right);
        p.Settle();p.AdvanceBoth();
        CHECK(p.lane.undrawn && p.a.screen.runtime->Status().placement.hand_wanted.has_value());
        const auto wanted=PressEstimateBoth(p);
        CHECK(wanted.kind==LiveEstimatePressResult::hand_busy && HasLine(p.a.screen.lines,"result=hand-busy presses_waiting=0 awaiting_draw=1 quality_accepted=0"));
        p.Same("the hand position waits to be drawn");
        p.a.Bake();p.b.Bake();
        CHECK(!p.a.screen.runtime->Status().placement.hand_wanted && !p.a.screen.runtime->DrawnWithPlacement(p.a.screen.drawn));
        const auto undrawn=PressEstimateBoth(p);
        CHECK(undrawn.kind==LiveEstimatePressResult::hand_busy && p.lane.notice==LiveEstimateRefusedByHandText());
        p.Same("P is not drawn yet");
        p.a.Draw();p.b.Draw();
        const auto drawn=PressEstimateBoth(p);
        CHECK(drawn.kind==LiveEstimatePressResult::answered && drawn.answer==LiveAskResult::accepted && !p.lane.undrawn);
        p.Same("drawn");
    }
    // A capture holds P: the button is answered "capturing" with its sentence, also while a check of a hand press runs (the capture says its own sentence
    // of the presses).
    {
        Pair p;
        p.a.EstimateNothing();p.b.EstimateNothing();
        p.PairCapture();
        CHECK(p.a.screen.runtime->Status().placement.capturing);
        const auto capturing=PressEstimateBoth(p);
        CHECK(capturing.kind==LiveEstimatePressResult::answered && capturing.answer==LiveAskResult::capturing);
        CHECK(p.lane.notice==LiveEstimateRefusedText(LiveAskResult::capturing) && !p.lane.notice.empty() && p.a.screen.lines.back()==EstimateLine("capturing"));
        p.Same("a capture holds P");
        p.EndCapture();
        p.Hold();
        p.PressBoth(LiveHandButton::left);
        CHECK(p.WaitEntered(1));
        p.PairCapture();
        const auto during=PressEstimateBoth(p);
        CHECK(during.kind==LiveEstimatePressResult::answered && during.answer==LiveAskResult::capturing);
        p.Same("a capture while a check runs");
        p.Release();p.Settle();p.AdvanceBoth();p.EndCapture();
        p.Same("the capture ended");
    }
    // A position corrected from the photos waits to be drawn: the button is not pressed through, the sentence says why and stays until the screen is drawn.
    {
        Pair p;
        p.a.EstimateNothing();p.b.EstimateNothing();
        const ex::RegisteredMapping corrected{Pose{0,0,0.4,2.0,0.0,0.0},{},std::nullopt};
        for(Session* s:{&p.a,&p.b}){
            const auto begin=s->screen.runtime->BeginCapture(s->screen.drawn);
            CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant);
            if(!begin.grant)return;
            CHECK(s->screen.runtime->ApplyCapture(corrected,std::string(kLiveCapturePhotoCorrectedLevel),kSha,std::nullopt,begin.grant->serial));
        }
        CHECK(p.a.screen.runtime->Status().placement.photo_corrected_wanted.has_value());
        const auto press=PressEstimateBoth(p);
        CHECK(press.kind==LiveEstimatePressResult::photo_correction_drawing && press.Taken());
        CHECK(p.lane.notice==LiveEstimateRefusedByPhotoCorrectionText() && p.lane.notice_until_drawn);
        CHECK(p.a.screen.lines.back()=="C ui_live_estimate_requested=1 result=photo-correction-drawing quality_accepted=0" && ActivityOf(p.a)==LivePlacementActivity::idle);
        p.Same("a position corrected from the photos waits");
    }
}
// The scripts of presses, ticks, bakes, draws, captures, drains, stops and passes of time again, with the button "自動調整" among them and estimates that
// decide nothing or are stopped: after every action the two sides are the same. The scripts reach every answer that the machine gives the button.
void EstimateScriptsSameAsTheWindowBefore(){
    const auto before=totals;
    for(unsigned seed=1;seed<=80;++seed){
        std::string trace;
        const auto difference=RunScript(seed,40,trace,true);
        if(!difference.empty()){Check(false,"script with the estimate button "+std::to_string(seed)+" differs: "+difference);return;}
    }
    // What the button came to in these scripts (Tally counts the lines of the lane's side).
    const size_t accepted=totals.estimate_accepted-before.estimate_accepted,busy=totals.estimate_busy-before.estimate_busy;
    const size_t hand_busy=totals.estimate_hand_busy-before.estimate_hand_busy,capturing=totals.estimate_capturing-before.estimate_capturing;
    Check(accepted>0,"the scripts ask for an estimate");
    Check(busy>0,"the scripts press while an estimate is asked for");
    Check(hand_busy>0,"the scripts press while the hand moves");
    Check(capturing>0,"the scripts press while a capture holds P");
    std::cout<<"estimate button in the scripts: accepted "<<accepted<<", busy "<<busy<<", hand busy "<<hand_busy<<", capturing "<<capturing<<'\n';
}

// ---- The runtime of a session (LiveRuntimeConfigFor) ----
// The configuration that the development preview made in its window (PrepareLiveRuntime) and that the operator app's camera agent makes with the same
// function: the condition's base pose and file, a live estimate when the condition has one and the host has the entrance, the checks (a live estimate is
// never given without them), the position of the session before, the log and the design. Then the sessions that it makes: the first asks for its estimate,
// the same condition again asks for nothing, another condition asks once, and an estimate that was stopped is asked for again in the next session.
bool SamePose(const Pose& a,const Pose& b){
    return a.rx_deg==b.rx_deg && a.ry_deg==b.ry_deg && a.rz_deg==b.rz_deg && a.tx_mm==b.tx_mm && a.ty_mm==b.ty_mm && a.tz_percent==b.tz_percent;
}
void RuntimeConfigForASession(){
    const Pose base{0.05,-0.02,0.1,0.5,-0.25,0.0};
    const auto posed=MakeCondition(base);           // for the fields: a base pose that is not zero
    const auto condition=MakeCondition(Pose{});     // for the sessions: the rig of the other cases
    const auto plan=PlanFixedPreviewV3(condition,ex::MountOrientation::normal,kW,kH);
    if(plan.skip || !plan.live){Check(false,"plan");return;}
    std::vector<std::string> lines;
    const auto with_checks=[&]{
        LiveRuntimeSetup setup;
        setup.hand_check=[](const ex::RegisteredMapping& b,const ex::HandCounts& t){return StubCheck(b,t);};
        setup.mapping_check=[](const ex::RegisteredMapping&){return std::vector<std::string>{};};
        setup.log=[&lines](const std::string& line){lines.push_back(line);};
        return setup;
    };
    // The fields, as the window set them.
    {
        auto setup=with_checks();
        setup.mount=ex::MountOrientation::rotated_180;
        const auto config=LiveRuntimeConfigFor(posed,setup);
        CHECK(config.live_enabled && config.condition_sha256==posed.file_sha256 && config.mount==ex::MountOrientation::rotated_180);
        CHECK(SamePose(config.base_pose,base) && !config.placement && config.hand_check && config.mapping_check && config.log);
        // The quarter turns by side (#463 stage 2): not set, the runtime reads the mount; set, they are carried as they are.
        CHECK(!config.turns);
        setup.turns=ex::SideTurns{ex::QuarterTurns::Check(1),ex::QuarterTurns::Check(3)};
        CHECK(LiveRuntimeConfigFor(posed,setup).turns==setup.turns && LiveRuntimeConfigFor(posed,setup).mount==ex::MountOrientation::rotated_180);
        setup.turns.reset();
        CHECK(config.design.difference_samples_per_axis==kLiveTrackerDesignDraft.difference_samples_per_axis);
        config.log("a line");
        CHECK(lines.size()==1 && lines[0]=="a line");
        LiveTrackerDesign design=kLiveTrackerDesignDraft;design.difference_samples_per_axis=5;
        setup.design=design;
        CHECK(LiveRuntimeConfigFor(posed,setup).design.difference_samples_per_axis==5);
        LivePlacementMachine carried;carried.BeginSession(kSha,Pose{},true);
        setup.placement=carried;
        const auto with_carry=LiveRuntimeConfigFor(posed,setup);
        CHECK(with_carry.placement && with_carry.placement->Configured() && with_carry.placement->ConditionSha256()==kSha);
    }
    // No live estimate: the condition has none, or the host has no entrance. The checks may then be absent.
    {
        auto no_live=condition;no_live.condition.registration.live.reset();
        CHECK(!LiveRuntimeConfigFor(no_live,LiveRuntimeSetup{}).live_enabled);
        LiveRuntimeSetup unconnected;unconnected.estimate_connected=false;
        CHECK(!LiveRuntimeConfigFor(condition,unconnected).live_enabled);
        auto checked=with_checks();checked.estimate_connected=false;
        CHECK(!LiveRuntimeConfigFor(condition,checked).live_enabled);
    }
    // The sentence of a position the video could not decide says what the shot does after the capture (#445): the field follows the condition's
    // lower limit of the correction from the photos, whatever the host's entrance of the estimate.
    {
        auto without=condition;without.condition.registration.photo_correction.reset();
        CHECK(!LiveRuntimeConfigFor(without,with_checks()).photo_correction_offered);
        auto with=condition;
        with.condition.registration.photo_correction=ex::FixedCompositeConditionV3::Registration::PhotoCorrection{4};
        CHECK(LiveRuntimeConfigFor(with,with_checks()).photo_correction_offered);
        LiveRuntimeSetup unconnected;unconnected.estimate_connected=false;
        CHECK(LiveRuntimeConfigFor(with,unconnected).photo_correction_offered);
    }
    // A live estimate without one of its checks is a mistake of the setup, as it was in the window.
    {
        const auto throws=[&](LiveRuntimeSetup setup){
            try{(void)LiveRuntimeConfigFor(condition,std::move(setup));}catch(const std::logic_error&){return true;}
            return false;
        };
        auto no_hand=with_checks();no_hand.hand_check=nullptr;
        auto no_mapping=with_checks();no_mapping.mapping_check=nullptr;
        CHECK(throws(no_hand) && throws(no_mapping) && throws(LiveRuntimeSetup{}) && !throws(with_checks()));
    }
    // The sessions.
    {
        const auto session=[&](std::optional<LivePlacementMachine> carry,const ex::LoadedFixedCompositeConditionV3& of,bool connected=true){
            auto setup=with_checks();setup.placement=std::move(carry);setup.estimate_connected=connected;
            auto runtime=std::make_shared<LiveRegistrationRuntime>(LiveRuntimeConfigFor(of,std::move(setup)),of.profile.parameters);
            runtime->PublishBase(PlanFixedPreviewV3(of,ex::MountOrientation::normal,kW,kH));
            return runtime;
        };
        Session frames_of;   // only for its frames of the plan's size
        const LiveEstimator nothing=[](const LiveJob&,const render::BgrImage&,const render::BgrImage&){return LiveEstimateOutcome{};};
        const auto first=session(std::nullopt,condition);
        CHECK(first->Enabled() && first->Status().placement.activity==LivePlacementActivity::requested);   // the start
        (void)first->RunPass(frames_of.Frames(),nothing);
        CHECK(first->Status().placement.activity==LivePlacementActivity::idle);
        const auto again=session(first->PlacementMachine(),condition);
        CHECK(again->Status().placement.activity==LivePlacementActivity::idle);   // the same condition: nothing is asked for
        auto other=condition;other.file_sha256=std::string(64,'9');
        const auto changed=session(again->PlacementMachine(),other);
        CHECK(changed->Status().placement.activity==LivePlacementActivity::requested);   // another condition: once
        (void)changed->RunPass(frames_of.Frames(),nothing,[]{return true;});   // stopped while it ran: the request is kept
        CHECK(changed->Status().placement.activity==LivePlacementActivity::requested);
        const auto resumed=session(changed->PlacementMachine(),other);
        CHECK(resumed->Status().placement.activity==LivePlacementActivity::requested);   // and asked for once in the next session
        const auto unconnected=session(resumed->PlacementMachine(),other,false);
        CHECK(!unconnected->Enabled() && unconnected->Status().placement.activity==LivePlacementActivity::idle);   // no entrance: never asked
        // The button on a host without the entrance is not taken.
        Session host;
        host.screen.runtime=unconnected;
        LiveHandLane lane{HostOf(host)};
        CHECK(lane.PressEstimate(host.screen.drawn).kind==LiveEstimatePressResult::disabled && host.screen.lines.empty());
    }
}

// ---- The checks that the runtime is given ----
void TheChecks(){
    Session s;
    LiveCoverGate gate;LiveHandCheckCounters counters;
    const auto base=s.screen.runtime->Status().placement.mapping;
    const auto hand=MakeLiveHandChecker(s.condition,gate,2);
    const auto small=hand(base,H(8,0,0));
    CHECK(small.status==LiveHandCheck::Status::accepted && small.seam_covered && small.output_covered);
    CHECK(gate.entered.load()==1 && gate.inside.load()==0 && gate.peak.load()==1 && gate.waiting.load()==0);
    // Far beyond the envelope: refused by the envelope, with the code of the component that went over.
    const auto far=hand(base,H(40000,0,0));
    CHECK(far.status==LiveHandCheck::Status::refused_envelope && !far.exceeded.empty());
    CHECK(gate.entered.load()==2);
    // The same answers as the check of the confirmed position itself, which the factory turns into the runtime's form.
    ex::HandStepInput input;
    input.parameters=&s.condition.profile.parameters;input.seam_column=s.condition.condition.seam.column;input.base_pose=s.condition.condition.base_pose;
    input.envelope=s.condition.condition.registration.envelope;input.hand_base=base;input.total=H(40000,0,0);input.threads=2;
    const auto direct=ex::CheckHandStep(input);
    CHECK(direct.status==ex::HandStepStatus::refused_envelope);
    std::vector<std::string> direct_codes;
    for(const auto& c:direct.components)if(c.exceeded)direct_codes.emplace_back(cr::EnvelopeComponentCode(c.component));
    CHECK(direct_codes==far.exceeded);
    const auto mapping=MakeLiveMappingChecker(s.condition,gate,2);
    CHECK(mapping(base).empty());
    CHECK(gate.entered.load()==3);
    // The counts: a check around a check counts how many run at once, at most, and in all.
    int answers=0;
    const auto counted=CountedLiveHandChecker([&](const ex::RegisteredMapping& b,const ex::HandCounts& t){++answers;return StubCheck(b,t);},counters);
    (void)counted(base,H(4,0,0));(void)counted(base,H(8,0,0));
    CHECK(answers==2 && counters.total.load()==2 && counters.peak.load()==1 && counters.running.load()==0);
    CHECK(!CountedLiveHandChecker(LiveHandChecker{},counters));
    // The gate holds a check inside it while the other waits.
    std::atomic<bool> release{false};
    gate.hold=[&]{while(!release.load())std::this_thread::sleep_for(1ms);};
    auto first=std::async(std::launch::async,[&]{return mapping(base).size();});
    for(int i=0;i<2000 && gate.inside.load()==0;++i)std::this_thread::sleep_for(1ms);
    auto second=std::async(std::launch::async,[&]{return mapping(base).size();});
    for(int i=0;i<2000 && gate.waiting.load()==0;++i)std::this_thread::sleep_for(1ms);
    CHECK(gate.inside.load()==1 && gate.waiting.load()==1);
    release=true;
    CHECK(first.get()==0 && second.get()==0);
    CHECK(gate.peak.load()==1 && gate.inside.load()==0);
}

// ---- The header as a file ----
std::string StripComments(const std::string& text){
    std::string out;
    for(size_t i=0;i<text.size();){
        if(text.compare(i,2,"//")==0){while(i<text.size() && text[i]!='\n')++i;}
        else if(text.compare(i,2,"/*")==0){const auto end=text.find("*/",i+2);i=end==std::string::npos?text.size():end+2;}
        else if(text[i]=='"'){out+=text[i++];while(i<text.size() && text[i]!='"'){if(text[i]=='\\' && i+1<text.size())out+=text[i++];out+=text[i++];}if(i<text.size())out+=text[i++];}
        else out+=text[i++];
    }
    return out;
}
std::string Lower(std::string text){std::transform(text.begin(),text.end(),text.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});return text;}
// The words that the Agent's source check forbids (tests/wpd_camera_agent_source_tests.cmake: the foreach of words, the identifiers ending in _override,
// the calls ->Delete( SetValues( Resources(, and the opcodes, matched on the lower case text), then the words of a window, then any #if.
const std::vector<std::string> kAgentWords{"AllowedD810PreviewRequest","AdmitD810PreviewDispatch","DispatchAfPoint","ApplyAfPoint","PreviewFocusMailbox",
    "BuildPreviewFocusRequest","AllowedWpdStillRequest","PreviewSessionOwner","LiveCaptureProbe","WpdSettings","DeleteRecoveredObject","DefaultIdentityMapPath",
    "GetEnvironmentVariable","getenv","_wgetenv","dupenv","EnvironmentValue","RealEnvironmentVariable","ApplyTimeoutEnvironmentOverrides","ExpandEnvironmentStrings",
    "EnumObjects","CreateObjectWithPropertiesAndData","GetEnvironmentStrings","_wenviron","_environ","RegOpenKey","RegGetValue","RegQueryValue","GetProcAddress","LoadLibrary"};
const std::vector<std::string> kAgentOpcodes{"9205","9204","90c1","90c0","1016","9207","90c2","90cb"};
const std::vector<std::string> kWindowWords{"HWND","HDC","SendMessage","InvalidateRect","CreateWindow"};
std::vector<std::string> Hits(const std::string& raw){
    const auto text=StripComments(raw);
    const auto lower=Lower(text);
    std::vector<std::string> hits;
    for(const auto& word:kAgentWords)if(text.find(word)!=std::string::npos)hits.push_back(word);
    for(const auto& opcode:kAgentOpcodes)if(lower.find("0x"+opcode)!=std::string::npos)hits.push_back("0x"+opcode);
    for(size_t at=text.find("_override");at!=std::string::npos;at=text.find("_override",at+1))
        if(at>0 && std::isalnum(static_cast<unsigned char>(text[at-1])))hits.push_back("_override");
    for(const auto* call:{"->Delete(","SetValues(","Resources("})
        if(text.find(call)!=std::string::npos)hits.push_back(call);
    for(const auto& word:kWindowWords)if(text.find(word)!=std::string::npos)hits.push_back(word);
    for(size_t at=0;(at=text.find('#',at))!=std::string::npos;++at){
        size_t i=at+1;while(i<text.size() && (text[i]==' ' || text[i]=='\t'))++i;
        const auto word=text.substr(i,5);
        if(word.compare(0,2,"if")==0 || word.compare(0,4,"elif")==0)hits.push_back("#if");
    }
    if(lower.find("<windows.h>")!=std::string::npos || lower.find("\"windows.h\"")!=std::string::npos)hits.push_back("windows.h");
    return hits;
}
std::vector<std::string> Includes(const std::string& raw){
    std::vector<std::string> names;
    const auto text=StripComments(raw);
    for(size_t at=text.find("#include");at!=std::string::npos;at=text.find("#include",at+1)){
        const auto open=text.find_first_of("\"<",at);if(open==std::string::npos)break;
        const auto close=text.find(text[open]=='"'?'"':'>',open+1);if(close==std::string::npos)break;
        names.push_back(text.substr(open,close-open+1));
    }
    return names;
}
void SourceOfTheHeader(const fs::path& root){
    const auto path=root/"src"/"phase0"/"include"/"a0"/"phase0"/"experimental"/"live_hand_lane.hpp";
    const auto text=ReadAll(path);
    Check(!text.empty(),"the header is read");
    CHECK(StripComments(text).find("class LiveHandLane")!=std::string::npos && StripComments(text).find("MakeLiveHandChecker")!=std::string::npos);
    // The two refusals that can name the button "自動調整" (a bake that failed, a position beyond the envelope) are made for the host's own button.
    {
        const auto flat=StripComments(text);
        size_t asked=0;
        for(size_t at=flat.find("LiveHandRefusalText(");at!=std::string::npos;at=flat.find("LiveHandRefusalText(",at+1)){
            const auto end=flat.find(';',at);
            const auto call=flat.substr(at,end==std::string::npos?std::string::npos:end-at);
            if(call.find("bake_failed")!=std::string::npos){CHECK(call.find("host_.estimate_button")!=std::string::npos);++asked;}
        }
        CHECK(asked==2);
    }
    const auto hits=Hits(text);
    for(const auto& hit:hits)std::cerr<<"the header holds: "<<hit<<'\n';
    Check(hits.empty(),"the header holds none of the words of a product Agent's check, no #if and no window");
    // The repository headers it reads: the runtime, the machine and its sentences, the condition's types and the checks of a hand step. Not the headers
    // of the capture's review (pair_review_registration.hpp, still_review.hpp) and not the preview's own.
    const std::set<std::string> repository{"\"a0/m2/experimental/confirmed_position_check.hpp\"","\"a0/m2/experimental/fixed_composite_condition_v3.hpp\"",
        "\"a0/m2/experimental/fixed_composite_creation_v3.hpp\"","\"a0/m2/experimental/seam_blend.hpp\"","\"a0/phase0/experimental/fixed_composite_preview.hpp\"",
        "\"a0/phase0/experimental/live_placement.hpp\"","\"a0/phase0/experimental/live_registration_display.hpp\"","\"a0/phase0/experimental/live_registration_runtime.hpp\""};
    for(const auto& name:Includes(text))if(name.front()=='"')Check(repository.contains(name),"the header includes only what it is meant to: "+name);
    for(const auto& banned:{"pair_review_registration","still_review","wpd_dual_preview","wpd_camera_agent","phase0.hpp","wpd_transport"})
        Check(!Contains(Lower(StripComments(text)),banned),std::string("the header does not name ")+banned);
    // Blindness: the scan finds each word when it is put in (and ignores it in a comment).
    for(const auto& word:kAgentWords)Check(!Hits(text+"\nvoid injected(){"+word+"(0);}\n").empty(),"the scan finds "+word);
    for(const auto& opcode:kAgentOpcodes)Check(!Hits(text+"\nconst unsigned injected=0X"+opcode+";\n").empty(),"the scan finds opcode "+opcode);
    for(const auto& word:kWindowWords)Check(!Hits(text+"\nvoid injected(){"+word+"(0);}\n").empty(),"the scan finds "+word);
    CHECK(!Hits(text+"\nint injected_override;\n").empty());
    CHECK(!Hits(text+"\nvoid injected(Object* object){object->Delete(0);}\n").empty());
    CHECK(!Hits(text+"\n#if defined(X)\n#endif\n").empty());
    CHECK(!Hits(text+"\n#include <Windows.h>\n").empty());
    CHECK(Hits(text+"\n// getenv HWND #if\n/* SendMessage */\n").empty());
    CHECK(Includes(text+"\n#include <Windows.h>\n").size()==Includes(text).size()+1);
}
}

int main(int argc,char* argv[]){
    try{
        if(argc!=2)throw std::invalid_argument("expected the repository root");
        const fs::path root=argv[1];
        const auto step=[](const char* name){std::cerr<<"["<<name<<"]"<<std::endl;};
        step("header source");SourceOfTheHeader(root);
        step("burst");Burst();
        step("a press while a check runs");PressWhileACheckRuns();
        step("presses that add up to nothing");PressesThatAddUpToNothing();
        step("the smallest step");TheSmallestStep();
        step("a refused check");ARefusedCheckTakesWhatWaited();
        step("not drawn in time");NotDrawnInTime();
        step("live stops");LiveStopsWhilePressesWait();
        step("a capture");ACaptureDropsWhatWaited();
        step("a session begins");ASessionBegins();
        step("no session");NoSession();
        step("a check that throws");ACheckThatThrows();
        step("a position corrected from the photos waits");APositionCorrectedFromThePhotosWaits();
        step("seen serial");SeenSerial();
        step("back to automatic");ReturnToAutomaticSameAsTheWindowBefore();ReturnToAutomaticForAHostWithoutTheEstimateButton();
        step("the estimate button");PressEstimateSameAsTheWindowBefore();EstimateScriptsSameAsTheWindowBefore();
        step("the runtime of a session");RuntimeConfigForASession();
        step("the checks");TheChecks();
        step("same as the window before");SameAsTheWindowBefore();
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
