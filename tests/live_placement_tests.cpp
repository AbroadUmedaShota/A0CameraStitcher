// The machine that holds the one position of camera B that the live C is drawn with (#437 stage 1). No window, camera, file, clock or thread:
// the calls are made by the test, in an order that it chooses, and every answer is read back from the machine.
#include "a0/phase0/experimental/live_placement.hpp"
#include <cmath>
#include <cstring>
#include <iostream>
#include <optional>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;
namespace ex=a0::m2::experimental;
namespace cr=a0::m2::experimental::content_registration;
using Pose=cr::PoseParameters;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what){++checks;if(!value){++failures;std::cerr<<"FAILED: "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr)
template<class Call> bool ThrowsInvalid(Call call){
    try{call();}catch(const std::invalid_argument&){return true;}
    return false;
}
#define REJECT(expr) Check(ThrowsInvalid([&]{(void)(expr);}),"rejects: " #expr)

const std::string kSha(64,'a'),kOtherSha(64,'b');
const Pose kBase{0.1,-0.2,0.3,1.0,-2.0,0.4};

LiveEstimateOutcome Usable(const Pose& pose,const ex::SurfacePlane& surface={}){
    LiveEstimateOutcome o;
    o.usable=true;o.pose=pose;o.surface=surface;
    return o;
}
LiveEstimateOutcome Unusable(const char* reason){LiveEstimateOutcome o;o.reasons.emplace_back(reason);return o;}
// The nine numbers (the pose and the surface); layer 2 is never compared: the machine never keeps it.
bool Same(const ex::RegisteredMapping& a,const ex::RegisteredMapping& b){return LivePlacementSameMapping(a,b);}

LivePlacementMachine Started(bool live=true){
    LivePlacementMachine machine;
    machine.BeginSession(kSha,kBase,live);
    return machine;
}
// The machine as it is after the estimate of the first session has been asked for, run and drawn.
LivePlacementMachine Placed(const Pose& pose,const ex::SurfacePlane& surface={}){
    auto machine=Started();
    const auto job=machine.BeginJob();
    machine.Accept(*job,Usable(pose,surface));
    machine.Committed();
    return machine;
}

// 1. The first session: P is the condition's position, and one estimate is asked for.
void FirstSession(){
    LivePlacementMachine machine;
    CHECK(!machine.Configured());
    machine.BeginSession(kSha,kBase,true);
    CHECK(machine.Configured() && machine.ConditionSha256()==kSha);
    const auto view=machine.View();
    CHECK(view.source==LivePlacementSource::fixed_condition && Same(view.mapping,ex::RegisteredMapping{kBase,{},std::nullopt}) && !view.mapping.parallax);
    CHECK(view.activity==LivePlacementActivity::requested && view.ask==LiveEstimateAsk::start && view.outcome==LivePlacementOutcomeKind::none);
    CHECK(Same(machine.Wanted(),view.mapping) && !machine.HasPending());
    const auto job=machine.BeginJob();
    CHECK(job && job->kind==LiveJobKind::full && job->full_reason==LiveFullReason::session_start && job->base_pose.rx_deg==kBase.rx_deg &&
        job->start_pose.tz_percent==kBase.tz_percent && job->start_surface.IsZero());
    CHECK(machine.Activity()==LivePlacementActivity::estimating);
    CHECK(!machine.BeginJob());   // one job at a time
    // The same call twice is the same machine: a session with no condition to read refuses.
    REJECT(LivePlacementMachine().BeginSession(std::string(),kBase,true));
    REJECT(LivePlacementMachine().BeginSession(kSha,Pose{std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0},true));
}

// 2. A usable estimate waits to be drawn; P is replaced when it has been drawn and not before.
void PlacedAfterTheDraw(){
    auto machine=Started();
    const auto job=machine.BeginJob();
    const Pose pose{0.3,-0.1,0.5,2.0,-1.0,0.2};
    const ex::SurfacePlane surface{4.0,0.001,-0.002};
    const auto serial=machine.Serial(),wanted=machine.WantedSerial();
    CHECK(machine.Accept(*job,Usable(pose,surface))==LivePlacementMachine::AcceptKind::pending_draw);
    CHECK(machine.HasPending() && machine.WantedSerial()==wanted+1 && Same(machine.Wanted(),ex::RegisteredMapping{pose,surface,std::nullopt}));
    // Not yet P: what the screen reads is still the condition's position, and the sentence still says that it is working.
    CHECK(machine.Serial()==serial && machine.Source()==LivePlacementSource::fixed_condition && Same(machine.Placement(),ex::RegisteredMapping{kBase,{},std::nullopt}));
    CHECK(machine.Activity()==LivePlacementActivity::estimating);
    machine.Committed();
    const auto view=machine.View();
    CHECK(!machine.HasPending() && view.serial==serial+1 && view.source==LivePlacementSource::auto_start && Same(view.mapping,ex::RegisteredMapping{pose,surface,std::nullopt}));
    CHECK(view.activity==LivePlacementActivity::idle && view.outcome==LivePlacementOutcomeKind::placed && view.outcome_ask==LiveEstimateAsk::start && view.last_failure.empty());
    CHECK(machine.WantedSerial()==wanted+1);   // a pending position that becomes P does not change what is wanted
    CHECK(view.counters.jobs==1 && view.counters.placed==1 && view.counters.not_decided==0);
    // A call with nothing pending changes nothing.
    machine.Committed();
    CHECK(machine.Serial()==serial+1);
}

// 3. An estimate that decides nothing leaves P as it is, says why, and asks for nothing more.
void NotDecided(){
    auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
    const auto before=machine.View();
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    auto job=machine.BeginJob();
    CHECK(job && job->full_reason==LiveFullReason::button);
    CHECK(machine.Accept(*job,Unusable("too-dark"))==LivePlacementMachine::AcceptKind::not_decided);
    auto view=machine.View();
    CHECK(Same(view.mapping,before.mapping) && view.serial==before.serial && view.source==before.source);
    CHECK(view.activity==LivePlacementActivity::idle && view.outcome==LivePlacementOutcomeKind::not_decided && view.outcome_ask==LiveEstimateAsk::button);
    CHECK(view.last_failure==std::vector<std::string>{"too-dark"} && !machine.HasPending());
    CHECK(!machine.BeginJob());   // no retry
    // A pose that is not finite is not a position.
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    job=machine.BeginJob();
    auto bad=Usable(Pose{std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0});
    CHECK(machine.Accept(*job,bad)==LivePlacementMachine::AcceptKind::not_decided && Same(machine.Placement(),before.mapping));
    bad=Usable(Pose{},ex::SurfacePlane{std::numeric_limits<double>::infinity(),0,0});
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    job=machine.BeginJob();
    CHECK(machine.Accept(*job,bad)==LivePlacementMachine::AcceptKind::not_decided && Same(machine.Placement(),before.mapping));
    // The next request clears what the last one said.
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    view=machine.View();
    CHECK(view.outcome==LivePlacementOutcomeKind::none && view.last_failure.empty() && view.activity==LivePlacementActivity::requested);
    CHECK(view.counters.not_decided==3);
}

// 4. The estimate is asked for twice in a session, and never because time passed: the button, and only while nothing is asked for.
void AskedOnlyByRequest(){
    auto machine=Started();
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::busy);   // the first is still waiting
    auto job=machine.BeginJob();
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::busy);   // and running
    machine.Accept(*job,Usable(Pose{0.2,0,0,1.0,0,0}));
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::busy);   // and waiting to be drawn
    machine.Committed();
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    job=machine.BeginJob();
    machine.Accept(*job,Usable(Pose{0.2,0,0,2.0,0,0}));
    machine.Committed();
    CHECK(machine.Source()==LivePlacementSource::auto_button && machine.View().outcome_ask==LiveEstimateAsk::button);
    // Nothing else makes a job: any number of calls with no request.
    for(int i=0;i<1000;++i)CHECK(!machine.BeginJob());
    CHECK(machine.Counters().jobs==2 && machine.Counters().placed==2);
    // A condition with no live estimate refuses the button and never asks.
    LivePlacementMachine disabled;
    disabled.BeginSession(kSha,kBase,false);
    CHECK(disabled.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::disabled && !disabled.BeginJob() && disabled.Activity()==LivePlacementActivity::idle);
    CHECK(disabled.Counters().refused==1 && disabled.Counters().jobs==0);
    LivePlacementMachine unconfigured;
    CHECK(unconfigured.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::disabled && !unconfigured.BeginJob());
}

// 5. A job that estimated nothing (no frames, the worker stopped) is asked for again, and is not an estimate that decided nothing.
void Released(){
    auto machine=Started();
    const auto job=machine.BeginJob();
    machine.Release(*job);
    CHECK(machine.Activity()==LivePlacementActivity::requested && machine.View().outcome==LivePlacementOutcomeKind::none && machine.Counters().released==1);
    const auto again=machine.BeginJob();
    CHECK(again && again->id!=job->id);
    machine.Release(*job);   // a job that is not the one running changes nothing
    CHECK(machine.Activity()==LivePlacementActivity::estimating);
    // The outcome of a job that is not the one running is dropped.
    CHECK(machine.Accept(*job,Usable(Pose{1,0,0,0,0,0}))==LivePlacementMachine::AcceptKind::discarded_stale && !machine.HasPending());
    CHECK(machine.Accept(*again,Usable(Pose{1,0,0,0,0,0}))==LivePlacementMachine::AcceptKind::pending_draw);
}

// 6. A position that cannot be drawn is dropped, and P stays.
void DrawFailed(){
    auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
    const auto before=machine.View();
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto job=machine.BeginJob();
    machine.Accept(*job,Usable(Pose{0,0,0,3000.0,0,0}));
    const auto wanted=machine.WantedSerial();
    machine.DrawFailed("bake-failed");
    const auto view=machine.View();
    CHECK(!machine.HasPending() && Same(view.mapping,before.mapping) && view.serial==before.serial && machine.WantedSerial()==wanted+1);
    CHECK(view.outcome==LivePlacementOutcomeKind::not_decided && view.last_failure==std::vector<std::string>{"bake-failed"} && view.activity==LivePlacementActivity::idle);
    machine.DrawFailed("bake-failed");   // nothing pending: nothing changes
    CHECK(machine.WantedSerial()==wanted+1 && machine.Counters().not_decided==1);
}

// 7. A shot does not move P (#437): the JPEG was made with P (level confirmed) or, when the cheap check refused P, with the condition's own position
// (G4). P, its source, its serial and what was said of it stay; the record's difference at the seam is noted; nothing is asked for.
void AfterCapture(){
    auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    const auto live=machine.View();
    const auto serial=machine.Serial(),wanted=machine.WantedSerial();
    CHECK(machine.ApplyCapture(live.mapping,"confirmed",kSha,std::nullopt,serial,2.5));
    const auto view=machine.View();
    CHECK(Same(view.mapping,live.mapping) && view.serial==serial && view.source==LivePlacementSource::auto_start && machine.WantedSerial()==wanted+1);
    CHECK(view.activity==LivePlacementActivity::idle && !view.ask && view.outcome==live.outcome && !machine.BeginJob());
    CHECK(view.capture && view.capture->level=="confirmed" && view.capture->made_with_placement && !view.capture->layer_two_dropped && Same(view.capture->before,live.mapping) &&
        view.capture->before_source==LivePlacementSource::auto_start && view.capture->difference_px==2.5);
    // A difference that is not a number, or negative, is not kept; none given, none kept.
    for(const std::optional<double> bad:{std::optional<double>{},std::optional<double>{-1.0},std::optional<double>{std::numeric_limits<double>::quiet_NaN()},
        std::optional<double>{std::numeric_limits<double>::infinity()}}){
        auto other=Placed(Pose{0.3,0,0,1.0,0,0});
        CHECK(other.ApplyCapture(other.Placement(),"confirmed",kSha,std::nullopt,std::nullopt,bad) && other.Capture() && !other.Capture()->difference_px);
    }
    // G4: the cheap check refused P and the JPEG has the condition's own position; P stays, with its serial and source.
    auto refused=Placed(Pose{0.3,0,0,1.0,0,0});
    const auto p=refused.View();
    CHECK(refused.ApplyCapture(ex::RegisteredMapping{kBase,{},std::nullopt},"G4",kSha,0.5,p.serial,1.25) && Same(refused.Placement(),p.mapping) && refused.Serial()==p.serial &&
        refused.Source()==LivePlacementSource::auto_start);
    CHECK(refused.Capture() && !refused.Capture()->made_with_placement && !refused.Capture()->layer_two_dropped && !refused.Capture()->layer_two_max_px && refused.Capture()->difference_px==1.25);
    // The condition's own P at G4: the JPEG was made with it.
    auto own=Started();
    const auto own_serial=own.Serial();
    CHECK(own.ApplyCapture(ex::RegisteredMapping{kBase,{},std::nullopt},"G4",kSha) && own.Capture()->made_with_placement && own.Source()==LivePlacementSource::fixed_condition &&
        own.Serial()==own_serial);
    // Levels that a capture with P does not have (G1 to G3, whatever the mapping), a G4 that is not the condition's own and a confirmed that is not P: refused,
    // nothing changes, and the capture is over all the same.
    ex::RegisteredMapping jpeg{Pose{0.31,-0.12,0.52,2.25,-1.125,0.21},ex::SurfacePlane{3.5,0.0015,-0.0025},std::nullopt};
    ex::ParallaxProfile profile;
    profile.q_px={0.0,0.5,0.0};profile.row_spacing_px=10;profile.a_px=4;profile.l_px=8;
    jpeg.parallax=profile;
    for(const char* level:{"G1","G2","G3"}){
        for(const auto& mapping:{jpeg,live.mapping,ex::RegisteredMapping{kBase,{},std::nullopt}}){
            auto shot=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
            const auto before=shot.View();
            CHECK(shot.BeginCapture(true).admission==LiveCaptureAdmission::accepted);
            CHECK(!shot.ApplyCapture(mapping,level,kSha,0.5) && !shot.Capturing() && !shot.Capture());
            CHECK(Same(shot.Placement(),before.mapping) && shot.Serial()==before.serial && shot.Source()==before.source);
        }
    }
    // An estimate that decided nothing before the shot: the shot is what is said after it; a placed estimate's outcome stays.
    {
        auto failed=Placed(Pose{0.3,0,0,1.0,0,0});
        CHECK(failed.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto job=failed.BeginJob();
        CHECK(job.has_value());
        if(job)failed.Accept(*job,LiveEstimateOutcome{});
        CHECK(failed.View().outcome==LivePlacementOutcomeKind::not_decided);
        CHECK(failed.ApplyCapture(failed.Placement(),"confirmed",kSha) && failed.View().outcome==LivePlacementOutcomeKind::none && failed.View().last_failure.empty() &&
            failed.Source()==LivePlacementSource::auto_start);
        CHECK(failed.Capture() && failed.Capture()->estimate_not_decided && failed.Capture()->estimate_not_decided_reasons.empty());
    }
    // #467: the conclusion of the estimate before the shot is kept in the note of the shot, with its reasons, so that what is said after the shot
    // still says that no position was decided and why. An estimate that placed a position, or none asked for, leaves no such conclusion.
    {
        auto failed=Placed(Pose{0.3,0,0,1.0,0,0});
        CHECK(failed.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto job=failed.BeginJob();
        CHECK(job.has_value());
        if(job)failed.Accept(*job,Unusable("too-dark"));
        CHECK(failed.View().outcome==LivePlacementOutcomeKind::not_decided && !failed.View().capture);
        CHECK(failed.ApplyCapture(failed.Placement(),"confirmed",kSha));
        CHECK(failed.View().outcome==LivePlacementOutcomeKind::none && failed.Capture());
        CHECK(failed.Capture()->estimate_not_decided && failed.Capture()->estimate_not_decided_reasons==std::vector<std::string>{"too-dark"});
        CHECK(failed.View().capture && failed.View().capture->estimate_not_decided);
        auto placed=Placed(Pose{0.3,0,0,1.0,0,0});
        CHECK(placed.ApplyCapture(placed.Placement(),"confirmed",kSha) && placed.Capture() && !placed.Capture()->estimate_not_decided &&
            placed.Capture()->estimate_not_decided_reasons.empty());
    }
    auto not_condition=Placed(Pose{0.3,0,0,1.0,0,0});
    CHECK(!not_condition.ApplyCapture(not_condition.Placement(),"G4",kSha) && !not_condition.Capture());
    CHECK(!not_condition.ApplyCapture(jpeg,"confirmed",kSha) && !not_condition.Capture());
}

// 7b. Layer 2 of the capture's record, for the sentence and the two log lines: the largest shift is taken from the record's summary only for a
// mapping that carries a layer 2 that moves something, and the log fields are written by one function.
void LayerTwoFields(){
    ex::ParallaxProfile moving;moving.q_px={0.0,0.5,0.0};
    ex::ParallaxProfile still;still.q_px={0.0,0.0};
    const ex::RegisteredMapping with{kBase,{},moving},zero{kBase,{},still},none{kBase,{},std::nullopt};
    CHECK(LivePlacementHasLayerTwo(with) && !LivePlacementHasLayerTwo(zero) && !LivePlacementHasLayerTwo(none));
    CHECK(LivePlacementLayerTwoMaxPx(with,0.5)==0.5 && !LivePlacementLayerTwoMaxPx(zero,0.5) && !LivePlacementLayerTwoMaxPx(none,0.5));
    CHECK(!LivePlacementLayerTwoMaxPx(with,0.0) && !LivePlacementLayerTwoMaxPx(with,-1.0) && !LivePlacementLayerTwoMaxPx(with,std::numeric_limits<double>::quiet_NaN()) &&
        !LivePlacementLayerTwoMaxPx(with,std::numeric_limits<double>::infinity()));
    CHECK(LivePlacementLayerTwoFields(true,0.5)=="layer_two_dropped=1 layer_two_max_px=0.5");
    CHECK(LivePlacementLayerTwoFields(true,std::nullopt)=="layer_two_dropped=1 layer_two_max_px=unknown");
    CHECK(LivePlacementLayerTwoFields(false,std::nullopt)=="layer_two_dropped=0 layer_two_max_px=0" && LivePlacementLayerTwoFields(false,0.5)=="layer_two_dropped=0 layer_two_max_px=0");
    CHECK(LivePlacementLayerTwoFields(true,0.1)=="layer_two_dropped=1 layer_two_max_px=0.10000000000000001");
}

// 8. A shot that is not for the session's condition, or whose mapping is not a position, changes nothing.
void CaptureRefused(){
    auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
    const auto before=machine.View();
    CHECK(!machine.ApplyCapture(ex::RegisteredMapping{Pose{1,0,0,0,0,0},{},std::nullopt},"G1",kOtherSha));
    CHECK(!machine.ApplyCapture(ex::RegisteredMapping{Pose{std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0},{},std::nullopt},"G1",kSha));
    CHECK(!machine.ApplyCapture(ex::RegisteredMapping{Pose{},ex::SurfacePlane{0,std::numeric_limits<double>::infinity(),0},std::nullopt},"G1",kSha));
    const auto after=machine.View();
    CHECK(Same(after.mapping,before.mapping) && after.serial==before.serial && after.source==before.source && !after.capture);
    LivePlacementMachine unconfigured;
    CHECK(!unconfigured.ApplyCapture(ex::RegisteredMapping{},"G4",kSha));
}

// 9. A shot ends what was asked for: a job in flight and a position that waits are dropped, and their result is not taken.
void CaptureEndsWhatWasAsked(){
    const ex::RegisteredMapping condition{kBase,{},std::nullopt};
    auto machine=Started();
    const auto job=machine.BeginJob();
    CHECK(machine.ApplyCapture(condition,"G4",kSha));
    CHECK(machine.Activity()==LivePlacementActivity::idle && machine.Source()==LivePlacementSource::fixed_condition);
    CHECK(machine.Accept(*job,Usable(Pose{9,0,0,0,0,0}))==LivePlacementMachine::AcceptKind::discarded_stale);
    CHECK(!machine.HasPending() && Same(machine.Placement(),condition));
    // A position that waits to be drawn when the shot ends is dropped.
    auto waiting=Started();
    const auto second=waiting.BeginJob();
    waiting.Accept(*second,Usable(Pose{0.7,0,0,0,0,0}));
    CHECK(waiting.HasPending());
    CHECK(waiting.ApplyCapture(condition,"G4",kSha));
    CHECK(!waiting.HasPending() && Same(waiting.Wanted(),condition));
    waiting.Committed();
    CHECK(Same(waiting.Placement(),condition) && waiting.Source()==LivePlacementSource::fixed_condition);
}

// 10. The next session: the same condition keeps P, whatever it came from; another condition goes back to the condition's position and
// asks once.
void NextSession(){
    // After an estimate.
    auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
    auto serial=machine.Serial();
    machine.BeginSession(kSha,kBase,true);
    CHECK(machine.Serial()==serial && machine.Source()==LivePlacementSource::auto_start && machine.Activity()==LivePlacementActivity::idle && machine.Placement().pose.rx_deg==0.3);
    // After a shot (it kept P).
    CHECK(machine.ApplyCapture(machine.Placement(),"confirmed",kSha));
    CHECK(machine.Serial()==serial);
    machine.BeginSession(kSha,kBase,true);
    CHECK(machine.Serial()==serial && machine.Source()==LivePlacementSource::auto_start && machine.Activity()==LivePlacementActivity::idle && !machine.BeginJob());
    CHECK(machine.Capture() && machine.Capture()->level=="confirmed" && machine.Placement().pose.rx_deg==0.3);
    // A session that began while an estimate waited keeps asking, once.
    auto waiting=Started();
    waiting.BeginSession(kSha,kBase,true);
    CHECK(waiting.Activity()==LivePlacementActivity::requested && waiting.BeginJob());
    // A job that was running when the session ended did not finish: it is asked for again.
    auto running=Started();
    (void)running.BeginJob();
    running.BeginSession(kSha,kBase,true);
    CHECK(running.Activity()==LivePlacementActivity::requested && running.BeginJob() && running.Counters().asked==0);
    // Another condition.
    machine.BeginSession(kOtherSha,Pose{0.9,0,0,0,0,0},true);
    const auto view=machine.View();
    CHECK(view.source==LivePlacementSource::fixed_condition && view.serial>serial && view.mapping.pose.rx_deg==0.9 && !view.capture && view.condition_sha256==kOtherSha);
    CHECK(view.activity==LivePlacementActivity::requested && view.ask==LiveEstimateAsk::condition_changed);
    const auto job=machine.BeginJob();
    CHECK(job && job->full_reason==LiveFullReason::condition_reloaded && job->base_pose.rx_deg==0.9);
    // A result of the job before the condition changed is not taken.
    auto stale=Started();
    const auto old_job=stale.BeginJob();
    stale.BeginSession(kOtherSha,kBase,true);
    CHECK(stale.Accept(*old_job,Usable(Pose{1,0,0,0,0,0}))==LivePlacementMachine::AcceptKind::discarded_stale && !stale.HasPending());
    // A condition with no live estimate asks for nothing, and a request that was waiting is dropped when the condition loses it.
    LivePlacementMachine off;
    off.BeginSession(kSha,kBase,false);
    CHECK(off.Activity()==LivePlacementActivity::idle && !off.BeginJob());
    auto lost=Started();
    lost.BeginSession(kSha,kBase,false);
    CHECK(lost.Activity()==LivePlacementActivity::idle && !lost.BeginJob());
}

// #471: a condition whose own position a person kept as the calibration asks for no estimate by itself, at the start of a session or when
// it replaces another condition. The button asks as for any condition, and a condition that was not kept asks as before.
void KeptByHandAsksNoEstimateByItself(){
    LivePlacementMachine machine;
    machine.BeginSession(kSha,kBase,true,true);
    auto view=machine.View();
    CHECK(view.condition_kept_by_hand && view.source==LivePlacementSource::fixed_condition && Same(view.mapping,ex::RegisteredMapping{kBase,{},std::nullopt}));
    CHECK(view.activity==LivePlacementActivity::idle && !machine.BeginJob());
    // The same condition again (Live View stopped and started): still nothing is asked.
    machine.BeginSession(kSha,kBase,true,true);
    CHECK(machine.Activity()==LivePlacementActivity::idle && !machine.BeginJob());
    // The button.
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto job=machine.BeginJob();
    CHECK(job.has_value());
    if(job){
        machine.Accept(*job,Usable(Pose{0.2,0,0,1.0,0,0}));
        machine.Committed();
    }
    CHECK(machine.Source()==LivePlacementSource::auto_button && machine.View().condition_kept_by_hand);
    // The kept condition replaces another one, whose estimate was still asked for: the request goes with the old condition.
    auto replaced=Started();
    replaced.BeginSession(kOtherSha,Pose{0.9,0,0,0,0,0},true,true);
    view=replaced.View();
    CHECK(view.condition_kept_by_hand && view.source==LivePlacementSource::fixed_condition && view.mapping.pose.rx_deg==0.9);
    CHECK(view.activity==LivePlacementActivity::idle && !replaced.BeginJob());
    // A condition that was not kept replaces the kept one: asked as before.
    machine.BeginSession(kOtherSha,kBase,true);
    view=machine.View();
    CHECK(!view.condition_kept_by_hand && view.activity==LivePlacementActivity::requested && view.ask==LiveEstimateAsk::condition_changed);
}

// 11. The machine is a value: a copy carries P to the next session, and the two copies go their own ways.
void ValueSemantics(){
    auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
    auto copy=machine;
    CHECK(copy.Serial()==machine.Serial() && Same(copy.Placement(),machine.Placement()));
    CHECK(copy.ApplyCapture(copy.Placement(),"confirmed",kSha,std::nullopt,std::nullopt,1.5));
    CHECK(copy.Capture() && copy.Capture()->difference_px==1.5 && !machine.Capture() && machine.Source()==LivePlacementSource::auto_start);
    CHECK(copy.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted && machine.Activity()==LivePlacementActivity::idle);
}

// 12. Nothing in the machine reads time or frames: the same calls give the same answers, and a long run of calls with nothing asked does not
// change P (the serial and what is wanted stay).
void NoDrift(){
    auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
    const auto serial=machine.Serial(),wanted=machine.WantedSerial();
    const auto before=machine.View();
    for(int i=0;i<100000;++i){
        (void)machine.BeginJob();
        (void)machine.View();
        if(i%1000==0)machine.BeginSession(kSha,kBase,true);
    }
    const auto after=machine.View();
    CHECK(machine.Serial()==serial && machine.WantedSerial()==wanted && Same(after.mapping,before.mapping) && after.source==before.source);
    CHECK(after.counters.jobs==before.counters.jobs && after.counters.asked==before.counters.asked);
}

// 13. The log fields: one writer, 17 digits, the classic locale, no negative zero; a prefix goes in front of every key.
void Fields(){
    const ex::RegisteredMapping mapping{Pose{0.1,-0.0,0.30000000000000004,1.0/3.0,-2.5,1e-9},ex::SurfacePlane{3.0,0.001,-0.002},std::nullopt};
    const auto text=LivePlacementFields(mapping);
    CHECK(text=="rx_deg=0.10000000000000001 ry_deg=0 rz_deg=0.30000000000000004 tx_mm=0.33333333333333331 ty_mm=-2.5 tz_percent=1.0000000000000001e-09 "
        "h0_mm=3 slope_x=0.001 slope_y=-0.002");
    CHECK(LivePlacementFields(mapping,"before_").find("before_rx_deg=0.10000000000000001 before_ry_deg=0 ")==0 && LivePlacementFields(mapping,"before_").find(" before_slope_y=-0.002")!=std::string::npos);
    CHECK(LivePlacementFields(ex::RegisteredMapping{Pose{std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0},{},std::nullopt}).find("rx_deg=nan ")==0);
    // Equal to the bit: -0 equals +0, NaN equals nothing.
    CHECK(LivePlacementSameMapping(ex::RegisteredMapping{Pose{0,-0.0,0,0,0,0},{},std::nullopt},ex::RegisteredMapping{}));
    CHECK(!LivePlacementSameMapping(ex::RegisteredMapping{Pose{std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0},{},std::nullopt},
        ex::RegisteredMapping{Pose{std::numeric_limits<double>::quiet_NaN(),0,0,0,0,0},{},std::nullopt}));
    CHECK(!LivePlacementSameMapping(ex::RegisteredMapping{Pose{0,0,0,1e-12,0,0},{},std::nullopt},ex::RegisteredMapping{}));
    // The codes.
    CHECK(LivePlacementSourceCode(LivePlacementSource::fixed_condition)=="fixed-condition" && LivePlacementSourceCode(LivePlacementSource::auto_start)=="auto-start" &&
        LivePlacementSourceCode(LivePlacementSource::auto_button)=="auto-button" && LivePlacementSourceCode(LivePlacementSource::after_capture)=="after-capture");
    CHECK(LiveEstimateAskCode(LiveEstimateAsk::start)=="start" && LiveEstimateAskCode(LiveEstimateAsk::condition_changed)=="condition-changed" && LiveEstimateAskCode(LiveEstimateAsk::button)=="button");
    CHECK(LiveFullReasonCode(LiveFullReason::button)=="button");
}

// 14. What the estimate said about the range goes with the position that it made.
void BeyondEnvelope(){
    auto machine=Started();
    auto job=machine.BeginJob();
    auto outcome=Usable(Pose{0,0,2.6,1.0,0,0});
    outcome.beyond_envelope=true;outcome.exceeded={"rotation"};
    machine.Accept(*job,outcome);
    machine.Committed();
    auto view=machine.View();
    CHECK(view.beyond_envelope && view.exceeded_components==std::vector<std::string>{"rotation"});
    // A shot keeps P and what was said of it (#437).
    CHECK(machine.ApplyCapture(machine.Placement(),"confirmed",kSha));
    view=machine.View();
    CHECK(view.beyond_envelope && view.exceeded_components==std::vector<std::string>{"rotation"});
}

// ---- Hand steps and the freeze of a capture (#437 stage 2) ----
// The check of a hand step, in the test's own arithmetic: the solved position is the base plus values of the counts (a displacement of d px
// along the seam is d / 16 mm of tx, and likewise ty; the rotation is added as it is), the envelope is |tx - the condition's tx| <= tx_limit_mm,
// and the cover fails when the result's rz exceeds cover_rz_limit_deg. Every call is recorded. The real checks (CheckHandStep) are in
// m2_confirmed_position_contracts; the machine is tested against a check whose answers are known.
struct Toy {
    double tx_limit_mm{6.0};
    double cover_rz_limit_deg{1e9};
    bool unsolvable{false};
    int calls{0};
    std::vector<std::pair<ex::RegisteredMapping,ex::HandCounts>> seen;
    std::optional<int> throw_kind;   // 0 std::runtime_error, 1 std::invalid_argument, 2 a value that is not an exception
    static ex::RegisteredMapping Solved(const ex::RegisteredMapping& base,const ex::HandCounts& total){
        const auto v=ex::HandValuesOf(total);
        ex::RegisteredMapping out=base;
        out.pose.tx_mm=base.pose.tx_mm+v.seam_dx_px/16.0;
        out.pose.ty_mm=base.pose.ty_mm+v.seam_dy_px/16.0;
        out.pose.rz_deg=base.pose.rz_deg+v.rotation_deg;
        return out;
    }
    LiveHandChecker Fn(){
        return [this](const ex::RegisteredMapping& base,const ex::HandCounts& total){
            ++calls;seen.emplace_back(base,total);
            if(throw_kind){
                if(*throw_kind==0)throw std::runtime_error("the check failed");
                if(*throw_kind==1)throw std::invalid_argument("not a request");
                throw 42;
            }
            LiveHandCheck out;
            if(unsolvable){out.status=LiveHandCheck::Status::refused_unsolvable;return out;}
            out.mapping=Solved(base,total);
            if(std::abs(out.mapping.pose.tx_mm-kBase.tx_mm)>tx_limit_mm){out.status=LiveHandCheck::Status::refused_envelope;out.exceeded={"position"};return out;}
            if(out.mapping.pose.rz_deg>cover_rz_limit_deg){out.status=LiveHandCheck::Status::refused_cover;out.seam_covered=false;out.output_covered=true;return out;}
            out.status=LiveHandCheck::Status::accepted;
            return out;
        };
    }
};
constexpr LiveHandContext kReady{true,true};
ex::HandCounts Counts(int dx,int dy=0,int rotation=0){return ex::HandCounts{dx,dy,rotation};}
// P by hand: a position that was placed by an estimate, then moved by `total` and drawn.
LivePlacementMachine ByHand(Toy& toy,const Pose& estimate,const ex::HandCounts& total,bool button=false){
    auto machine=Placed(estimate);
    if(button){
        machine.RequestEstimate(LiveEstimateAsk::button);
        const auto job=machine.BeginJob();
        machine.Accept(*job,Usable(estimate));
        machine.Committed();
    }
    const auto result=machine.HandStep(total,kReady,toy.Fn());
    CHECK(result.outcome==LiveHandOutcome::accepted);
    machine.Committed();
    return machine;
}
// Nothing changed: what the screen, the log and the capture read is what it was.
bool Unchanged(const LivePlacementMachine& machine,const LivePlacementView& before,std::uint64_t wanted){
    const auto view=machine.View();
    return Same(view.mapping,before.mapping) && view.serial==before.serial && view.source==before.source && machine.WantedSerial()==wanted &&
        view.hand_entered==before.hand_entered && view.activity==before.activity && view.ask==before.ask && view.outcome==before.outcome;
}

// 15. A hand press: the position that waits is the base plus the sum, solved once from the position before the first press; P is replaced
// after it has been drawn. The next press adds to the sum and solves from the same base, not from the position that the press before gave.
void HandStepBuildsOnTheBase(){
    Toy toy;
    auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},ex::SurfacePlane{3.0,0.001,-0.002});
    const auto estimate=machine.Placement();
    const auto serial=machine.Serial(),wanted=machine.WantedSerial();
    auto result=machine.HandStep(Counts(12),kReady,toy.Fn());
    CHECK(result.outcome==LiveHandOutcome::accepted && result.total==Counts(12) && !result.returned_to_base && !result.became_condition_position);
    CHECK(toy.calls==1 && Same(toy.seen[0].first,estimate) && toy.seen[0].second==Counts(12));
    // It waits: P is still the estimate, what is wanted is the solved position (the surface is the estimate's), and nothing says "manual" yet.
    CHECK(machine.HasPending() && machine.Serial()==serial && machine.Source()==LivePlacementSource::auto_start && machine.WantedSerial()==wanted+1);
    CHECK(Same(machine.Wanted(),Toy::Solved(estimate,Counts(12))) && machine.Wanted().surface.h0_mm==3.0 && !machine.Wanted().parallax);
    CHECK(Same(machine.Placement(),estimate) && machine.View().hand_wanted==Counts(12) && !machine.View().hand_entered);
    machine.Committed();
    auto view=machine.View();
    CHECK(view.source==LivePlacementSource::manual && view.serial==serial+1 && view.base_source==LivePlacementSource::auto_start && view.hand_entered==Counts(12));
    CHECK(Same(view.mapping,Toy::Solved(estimate,Counts(12))) && view.hand_base && Same(*view.hand_base,estimate) && !view.hand_wanted && !view.hand_returned);
    CHECK(view.activity==LivePlacementActivity::idle && !view.beyond_envelope && view.counters.hand_accepted==1);
    // The next press: the check is given the same base and the sum of both.
    const auto afterwards=machine.HandStep(Counts(4,-8,4),kReady,toy.Fn());
    CHECK(afterwards.outcome==LiveHandOutcome::accepted && afterwards.total==Counts(16,-8,4));
    CHECK(toy.calls==2 && Same(toy.seen[1].first,estimate) && toy.seen[1].second==Counts(16,-8,4));
    CHECK(Same(machine.Wanted(),Toy::Solved(estimate,Counts(16,-8,4))));
    machine.Committed();
    CHECK(machine.View().hand_entered==Counts(16,-8,4) && machine.View().base_source==LivePlacementSource::auto_start && machine.Serial()==serial+2);
    // The base is also kept by the position that the estimate before the hand steps was made from: the surface and the source.
    CHECK(Same(*machine.View().hand_base,estimate));
}

// 16. The sum is the same whatever the order of the presses, and a press does not build on the one before: two machines with the same presses
// in other orders are at the same position to the bit, and the check never sees a base that was a hand result.
void HandSumDoesNotDependOnTheOrder(){
    const std::vector<ex::HandCounts> presses{Counts(12),Counts(0,4),Counts(0,0,4),Counts(-4),Counts(0,0,-1),Counts(4,-4,1)};
    ex::HandCounts total{};
    for(const auto& p:presses)total=ex::AddHandCounts(total,p);
    const auto run=[&](const std::vector<size_t>& order,Toy& toy){
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto estimate=machine.Placement();
        for(const auto index:order){
            CHECK(machine.HandStep(presses[index],kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
            machine.Committed();
        }
        for(const auto& call:toy.seen)CHECK(Same(call.first,estimate));
        return machine;
    };
    Toy a,b,c;
    const auto m1=run({0,1,2,3,4,5},a),m2=run({5,4,3,2,1,0},b),m3=run({2,0,5,1,4,3},c);
    CHECK(m1.View().hand_entered==total && m2.View().hand_entered==total && m3.View().hand_entered==total);
    CHECK(Same(m1.Placement(),m2.Placement()) && Same(m1.Placement(),m3.Placement()) && Same(m1.Placement(),Toy::Solved(*m1.View().hand_base,total)));
    // The same presses in a different grouping (two presses in one) end at the same position.
    Toy d;
    auto grouped=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    CHECK(grouped.HandStep(ex::AddHandCounts(presses[0],presses[1]),kReady,d.Fn()).outcome==LiveHandOutcome::accepted);
    CHECK(Same(grouped.Wanted(),Toy::Solved(grouped.Placement(),Counts(12,4))));
}

// 17. A press before the one before it was drawn is accepted and replaces the position that waits; a position that waited and is dropped
// (a bake that failed) takes its sum with it.
void HandStepBeforeTheDraw(){
    Toy toy;
    auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    const auto estimate=machine.Placement();
    const auto wanted=machine.WantedSerial();
    CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
    CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
    CHECK(machine.WantedSerial()==wanted+2 && Same(machine.Wanted(),Toy::Solved(estimate,Counts(16))) && toy.seen[1].second==Counts(16) && Same(toy.seen[1].first,estimate));
    machine.Committed();
    CHECK(machine.View().hand_entered==Counts(16) && Same(machine.Placement(),Toy::Solved(estimate,Counts(16))));
    // The next press waits and is dropped (it could not be drawn): the sum is P's again, and the press after builds on P's sum.
    CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
    const auto before=machine.View();
    const auto serial_wanted=machine.WantedSerial();
    machine.DrawFailed("bake-failed");
    CHECK(!machine.HasPending() && machine.WantedSerial()==serial_wanted+1 && Same(machine.Placement(),before.mapping) && machine.Serial()==before.serial);
    CHECK(machine.View().hand_entered==Counts(16) && !machine.View().hand_wanted && machine.Counters().hand_draw_failed==1 && machine.Counters().not_decided==0);
    CHECK(machine.View().outcome==LivePlacementOutcomeKind::none);   // a hand step that could not be drawn is not an estimate that decided nothing
    CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted && toy.seen.back().second==Counts(20));
}

// 17b. A burst of fourteen presses that come in every phase of the drawing of the position before them: P is drawn (the screen has its table), the position
// of a press waits to be drawn (hand_wanted), and P was replaced by it but the screen has not been drawn with it yet. The last phase is refused by the
// machine (not drawn: a check is made against the picture that is on the screen), which is what lost a press. The caller that holds a press until the
// screen is drawn with P and then enters the sum of what it held ends at the position of all fourteen, to the bit; the caller that starts a check at once
// loses the presses that came in the last phase. The caller holds a press only for the position that its own check was given (the mark that RouteLiveHandPress
// reads as hand_undrawn): P replaced by anything else is refused, and the second part of this case holds that the machine refuses it and nothing changes.
void HandBurstAcrossTheDrawWindows(){
    const std::vector<ex::HandCounts> presses{Counts(12),Counts(12),Counts(0,-12),Counts(-12),Counts(0,0,4),Counts(0,12),Counts(12),Counts(0,0,-4),Counts(0,-12),Counts(0,-12),Counts(-12),Counts(12),
        Counts(0,12),Counts(0,0,-4)};
    ex::HandCounts total{};
    for(const auto& p:presses)total=ex::AddHandCounts(total,p);
    // what happens between the presses: c = the worker bakes and P is replaced by the position that waits, d = the window draws with the new table
    const std::string script="p"  "p"  "c" "p"  "d" "p" "p" "c" "p" "c" "d" "p" "c" "p" "p" "d" "p" "c" "p" "d" "p" "c" "p" "p" "c" "d";
    struct Outcome {unsigned refused_not_drawn{0},accepted{0},held{0};ex::HandCounts held_sum{};std::optional<ex::HandCounts> entered;ex::RegisteredMapping placement;bool bases_were_the_estimate{true};};
    const auto run=[&](bool hold){
        Toy toy;
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto estimate=machine.Placement();
        Outcome out;
        bool drawn=true;   // the screen was drawn with a table baked for P
        bool mark=false;   // a check of the caller was accepted and the screen is not drawn with its position yet (the window's mark)
        ex::HandCounts held{};unsigned held_presses=0;size_t next=0;
        const auto enter=[&](const ex::HandCounts& delta){
            const auto result=machine.HandStep(delta,LiveHandContext{true,drawn},toy.Fn());
            if(result.outcome==LiveHandOutcome::accepted){++out.accepted;mark=true;}
            else if(result.outcome==LiveHandOutcome::refused_not_drawn)++out.refused_not_drawn;
        };
        const auto flush=[&]{
            if(held_presses && !machine.HasPending() && drawn){
                const auto sum=held;held={};held_presses=0;
                if(!sum.IsZero())enter(sum);
            }
        };
        for(const char step:script){
            if(step=='p' && next<presses.size()){
                const auto& delta=presses[next++];
                if(drawn && !machine.HasPending())mark=false;
                if(hold && (machine.HasPending() || (!drawn && mark))){held=ex::AddHandCounts(held,delta);++held_presses;++out.held;}
                else enter(delta);
            }else if(step=='c'){if(machine.HasPending()){machine.Committed();drawn=false;}}
            else if(step=='d'){drawn=true;flush();}
        }
        while(machine.HasPending() || held_presses || !drawn){
            if(machine.HasPending()){machine.Committed();drawn=false;}
            drawn=true;flush();
        }
        out.held_sum=held;out.entered=machine.View().hand_entered;out.placement=machine.Placement();
        for(const auto& call:toy.seen)if(!Same(call.first,estimate))out.bases_were_the_estimate=false;
        return std::make_pair(out,Toy::Solved(estimate,total));
    };
    {
        const auto result=run(true);
        const auto& out=result.first;
        CHECK(out.refused_not_drawn==0 && out.held>0);
        CHECK(out.entered && *out.entered==total);                   // every press is in the sum
        CHECK(Same(out.placement,result.second));                    // and P is what the sum gives from the position before the first press, to the bit
        CHECK(out.bases_were_the_estimate);                          // no press built on the result of the one before
    }
    {
        const auto result=run(false);   // the caller that starts a check at once
        const auto& out=result.first;
        CHECK(out.refused_not_drawn>0);
        CHECK(!out.entered || !(*out.entered==total));
        CHECK(!Same(out.placement,result.second));
    }
    {   // P was replaced by something that is not a press of the caller (an estimate's result): a press before the picture is drawn with it is refused, and
        // changes nothing
        Toy toy;
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto job=machine.BeginJob();
        CHECK(job.has_value());
        if(job){machine.Accept(*job,Usable(Pose{0.31,-0.12,0.52,2.25,-1.125,0.0},ex::SurfacePlane{3.5,0.0015,-0.0025}));machine.Committed();}
        const auto before=machine.View();
        const auto refused=machine.HandStep(Counts(12),LiveHandContext{true,false},toy.Fn());
        CHECK(refused.outcome==LiveHandOutcome::refused_not_drawn && toy.seen.empty());
        const auto after=machine.View();
        CHECK(!after.hand_entered && !after.hand_wanted && after.serial==before.serial && Same(after.mapping,before.mapping));
        machine.Committed();
        CHECK(!machine.View().hand_entered);   // nothing of the press is applied later
    }
}

// 18. A press is refused, and changes nothing, when Live is stopped, the screen was not drawn with P, a pair capture holds P, it adds nothing,
// the sum leaves the counts' range, the check refuses it, or something changed while the check ran.
void HandStepRefused(){
    Toy toy;
    auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    auto refuses=[&](LivePlacementMachine& m,const ex::HandCounts& delta,const LiveHandContext& context,LiveHandOutcome outcome,const char* what){
        const auto before=m.View();const auto wanted=m.WantedSerial();const auto refused=before.counters.hand_refused;
        const auto result=m.HandStep(delta,context,toy.Fn());
        Check(result.outcome==outcome && Unchanged(m,before,wanted) && !m.HasPending() && m.View().counters.hand_refused==refused+1,what);
        return result;
    };
    const int calls_before=toy.calls;
    refuses(machine,Counts(12),LiveHandContext{false,true},LiveHandOutcome::refused_stopped,"stopped");
    refuses(machine,Counts(12),LiveHandContext{true,false},LiveHandOutcome::refused_not_drawn,"not drawn");
    refuses(machine,Counts(12),LiveHandContext{false,false},LiveHandOutcome::refused_stopped,"stopped, not drawn");
    refuses(machine,Counts(0),kReady,LiveHandOutcome::refused_zero,"zero");
    CHECK(toy.calls==calls_before);   // none of these reached the check
    LivePlacementMachine unconfigured;
    CHECK(unconfigured.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::refused_not_configured);
    // The envelope: exactly at the limit is inside (4 px along the seam is 0.25 mm of tx), a fine step past it is refused and
    // so is the smallest step (1 px), never rounded to the edge.
    Toy tight;tight.tx_limit_mm=1.0;
    auto edge=Started();
    {
        const auto job=edge.BeginJob();edge.Accept(*job,Usable(kBase));edge.Committed();   // P is the condition's position
    }
    CHECK(edge.HandStep(Counts(16),kReady,tight.Fn()).outcome==LiveHandOutcome::accepted);   // 16 px: tx +1.0 mm, the limit exactly
    edge.Committed();
    CHECK(edge.Placement().pose.tx_mm==kBase.tx_mm+1.0);
    {
        const auto before=edge.View();const auto wanted=edge.WantedSerial();
        const auto past=edge.HandStep(Counts(4),kReady,tight.Fn());
        CHECK(past.outcome==LiveHandOutcome::refused_envelope && past.exceeded==std::vector<std::string>{"position"} && Unchanged(edge,before,wanted) && !edge.HasPending());
        const auto one=edge.HandStep(Counts(1),kReady,tight.Fn());   // 1 px past the limit
        CHECK(one.outcome==LiveHandOutcome::refused_envelope && one.exceeded==std::vector<std::string>{"position"} && Unchanged(edge,before,wanted) && !edge.HasPending());
    }
    // The cover check: which of the two failed is carried.
    Toy cover;cover.cover_rz_limit_deg=kBase.rz_deg+0.1;
    auto covered=Placed(kBase);
    const auto before=covered.View();const auto wanted=covered.WantedSerial();
    const auto no_cover=covered.HandStep(Counts(0,0,4),kReady,cover.Fn());   // +0.2 degrees
    CHECK(no_cover.outcome==LiveHandOutcome::refused_cover && !no_cover.seam_covered && no_cover.output_covered && Unchanged(covered,before,wanted));
    CHECK(covered.HandStep(Counts(0,0,2),kReady,cover.Fn()).outcome==LiveHandOutcome::accepted);   // +0.1 degrees is exactly the limit: covered
    // Unsolvable, and a check that throws: the reason is the refusal, and nothing is swallowed.
    Toy unsolvable;unsolvable.unsolvable=true;
    auto solving=Placed(kBase);
    const auto solving_before=solving.View();const auto solving_wanted=solving.WantedSerial();
    CHECK(solving.HandStep(Counts(12),kReady,unsolvable.Fn()).outcome==LiveHandOutcome::refused_unsolvable && Unchanged(solving,solving_before,solving_wanted));
    for(const int kind:{0,1,2}){
        Toy throws;throws.throw_kind=kind;
        auto thrown=Placed(kBase);
        const auto thrown_before=thrown.View();const auto thrown_wanted=thrown.WantedSerial();
        const auto result=thrown.HandStep(Counts(12),kReady,throws.Fn());
        CHECK(result.outcome==LiveHandOutcome::refused_error && Unchanged(thrown,thrown_before,thrown_wanted) && !thrown.HasPending());
        CHECK(kind==2?result.detail=="an exception of an unknown kind":kind==0?result.detail=="the check failed":result.detail=="not a request");
    }
    auto without=Placed(kBase);
    const auto no_check=without.HandStep(Counts(12),kReady,LiveHandChecker{});
    CHECK(no_check.outcome==LiveHandOutcome::refused_error && !no_check.detail.empty() && !without.HasPending());
    // A solved position that is not finite is not a position.
    auto bad=Placed(kBase);
    const auto bad_result=bad.HandStep(Counts(12),kReady,[](const ex::RegisteredMapping& base,const ex::HandCounts&){
        LiveHandCheck out;out.status=LiveHandCheck::Status::accepted;out.mapping=base;out.mapping.pose.tx_mm=std::numeric_limits<double>::infinity();return out;});
    CHECK(bad_result.outcome==LiveHandOutcome::refused_unsolvable && !bad.HasPending());
    // The counts' range: a sum that does not fit is refused (no wrap-around), and P stays at the sum it had.
    Toy wide;wide.tx_limit_mm=1e18;
    auto large=Placed(kBase);
    CHECK(large.HandStep(Counts(std::numeric_limits<std::int32_t>::max()),kReady,wide.Fn()).outcome==LiveHandOutcome::accepted);
    large.Committed();
    const auto large_before=large.View();const auto large_wanted=large.WantedSerial();
    CHECK(large.HandStep(Counts(1),kReady,wide.Fn()).outcome==LiveHandOutcome::refused_range && Unchanged(large,large_before,large_wanted));
    CHECK(large.HandStep(Counts(-1),kReady,wide.Fn()).outcome==LiveHandOutcome::accepted);
    // Something changed while the check ran: the proposal is stale and is refused.
    auto racing=Placed(kBase);
    const auto first=racing.PrepareHandStep(Counts(12),kReady),second=racing.PrepareHandStep(Counts(4),kReady);
    CHECK(first.outcome==LiveHandOutcome::accepted && second.outcome==LiveHandOutcome::accepted);
    CHECK(racing.CommitHandStep(second.proposal,EvaluateLiveHandCheck(toy.Fn(),second.proposal)).outcome==LiveHandOutcome::accepted);
    const auto late=racing.CommitHandStep(first.proposal,EvaluateLiveHandCheck(toy.Fn(),first.proposal));
    CHECK(late.outcome==LiveHandOutcome::refused_stale && Same(racing.Wanted(),Toy::Solved(ex::RegisteredMapping{kBase,{},std::nullopt},Counts(4))));
    racing.Committed();
    CHECK(racing.View().hand_entered==Counts(4));
    // A shot that began while the check ran: the same.
    auto capturing=Placed(kBase);
    const auto proposal=capturing.PrepareHandStep(Counts(12),kReady);
    CHECK(capturing.BeginCapture(true).admission==LiveCaptureAdmission::accepted);
    CHECK(capturing.CommitHandStep(proposal.proposal,EvaluateLiveHandCheck(toy.Fn(),proposal.proposal)).outcome==LiveHandOutcome::refused_capturing && !capturing.HasPending());
}

// 19. A press withdraws the estimate that was asked for, running or waiting to be drawn, and its result; nothing runs until the button is
// pressed again. This holds for an estimate that was left asked for by a session that ended (the one that "continues once").
void HandStepWithdrawsTheEstimate(){
    Toy toy;
    // Asked for and not begun.
    {
        auto machine=Started();
        CHECK(machine.Activity()==LivePlacementActivity::requested);
        const auto result=machine.HandStep(Counts(12),kReady,toy.Fn());
        CHECK(result.outcome==LiveHandOutcome::accepted && result.withdrew_estimate && machine.Activity()==LivePlacementActivity::idle && !machine.View().ask);
        CHECK(!machine.BeginJob() && machine.Counters().jobs==0);
        machine.Committed();
        CHECK(machine.Source()==LivePlacementSource::manual && machine.View().base_source==LivePlacementSource::fixed_condition && !machine.BeginJob());
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted && machine.BeginJob());   // the button asks again, once
    }
    // Running: its result is dropped.
    {
        auto machine=Started();
        const auto job=machine.BeginJob();
        const auto result=machine.HandStep(Counts(12),kReady,toy.Fn());
        CHECK(result.outcome==LiveHandOutcome::accepted && result.withdrew_estimate);
        const auto wanted=machine.WantedSerial();
        CHECK(machine.Accept(*job,Usable(Pose{0.9,0,0,0,0,0}))==LivePlacementMachine::AcceptKind::discarded_stale);
        CHECK(machine.WantedSerial()==wanted && Same(machine.Wanted(),Toy::Solved(ex::RegisteredMapping{kBase,{},std::nullopt},Counts(12))) && machine.Activity()==LivePlacementActivity::idle);
        machine.Committed();
        CHECK(machine.Source()==LivePlacementSource::manual && machine.Placement().pose.rx_deg==kBase.rx_deg && !machine.BeginJob() && machine.Counters().not_decided==0);
        CHECK(machine.View().outcome==LivePlacementOutcomeKind::none);
    }
    // Its result waits to be drawn: the hand position replaces it, and the estimate's position never becomes P.
    {
        auto machine=Started();
        const auto job=machine.BeginJob();
        machine.Accept(*job,Usable(Pose{0.9,0,0,0,0,0}));
        CHECK(machine.HasPending() && machine.Activity()==LivePlacementActivity::estimating);
        const auto result=machine.HandStep(Counts(0,12),kReady,toy.Fn());
        CHECK(result.outcome==LiveHandOutcome::accepted && result.withdrew_estimate && machine.Activity()==LivePlacementActivity::idle);
        CHECK(Same(machine.Wanted(),Toy::Solved(ex::RegisteredMapping{kBase,{},std::nullopt},Counts(0,12))));
        machine.Committed();
        CHECK(machine.Source()==LivePlacementSource::manual && machine.Placement().pose.rx_deg==kBase.rx_deg && machine.Counters().placed==0);
    }
    // An estimate that a session that ended left asked for: the hand press after the next session began withdraws it.
    {
        auto machine=Started();
        (void)machine.BeginJob();
        machine.BeginSession(kSha,kBase,true);
        CHECK(machine.Activity()==LivePlacementActivity::requested);
        CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
        machine.Committed();
        CHECK(!machine.BeginJob() && machine.Counters().jobs==1 && machine.Source()==LivePlacementSource::manual);
    }
    // A press that is refused leaves the request alone.
    {
        auto machine=Started();
        CHECK(machine.HandStep(Counts(12),LiveHandContext{false,true},toy.Fn()).outcome==LiveHandOutcome::refused_stopped);
        CHECK(machine.Activity()==LivePlacementActivity::requested && machine.BeginJob());
    }
    // The estimate that the button asks for afterwards replaces a hand position (the button is the other way to change P), and the hand mark goes.
    {
        auto machine=ByHand(toy,Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},Counts(12));
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto job=machine.BeginJob();
        machine.Accept(*job,Usable(Pose{0.31,-0.1,0.5,2.5,-1.0,0.2}));
        machine.Committed();
        const auto view=machine.View();
        CHECK(view.source==LivePlacementSource::auto_button && !view.hand_entered && !view.hand_base && !view.base_source && !view.hand_returned);
        // Hand steps go on from the new position, not from the old base.
        CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted && Same(toy.seen.back().first,view.mapping) && toy.seen.back().second==Counts(4));
    }
}

// 20. A sum that comes back to exactly 0 is not a hand position: P goes back to what it was before the first press, source included, whatever
// that was; no hand mark stays. It is not a step, so it is not checked against the envelope: a position outside the envelope that an estimate
// found comes back too.
void HandSumComesBackToZero(){
    Toy toy;
    // From the condition's own position (an estimate that came out at it).
    {
        auto from=Placed(kBase);
        const auto condition=from.Placement();
        const auto serial=from.Serial();
        CHECK(from.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);from.Committed();
        CHECK(from.Source()==LivePlacementSource::manual && from.Serial()==serial+1);
        const auto calls=toy.calls;
        const auto back=from.HandStep(Counts(-12),kReady,toy.Fn());
        CHECK(back.outcome==LiveHandOutcome::accepted && back.returned_to_base && toy.calls==calls);   // not checked
        CHECK(Same(from.Wanted(),condition) && from.Placement().pose.tx_mm!=condition.pose.tx_mm);   // it waits to be drawn: P is still the hand position
        from.Committed();
        const auto view=from.View();
        CHECK(Same(view.mapping,condition) && view.source==LivePlacementSource::auto_start && !view.hand_entered && !view.hand_base && !view.base_source && view.hand_returned);
        CHECK(view.serial==serial+2 && !view.hand_wanted);
    }
    // From a condition position that nothing estimated: the source it had, fixed-condition.
    {
        auto machine=Started();
        const auto condition=machine.Placement();
        CHECK(machine.HandStep(Counts(12,-4,4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);machine.Committed();
        CHECK(machine.HandStep(Counts(-12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);machine.Committed();
        CHECK(machine.Source()==LivePlacementSource::manual && machine.View().hand_entered==Counts(0,-4,4));
        CHECK(machine.HandStep(Counts(0,4,-4),kReady,toy.Fn()).returned_to_base);machine.Committed();
        CHECK(machine.Source()==LivePlacementSource::fixed_condition && Same(machine.Placement(),condition) && !machine.View().hand_entered && machine.View().hand_returned);
    }
    // 0.2 degrees and 0.05 degrees mixed up and down come back to 0 whatever the order (counts, not floating point).
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto estimate=machine.Placement();
        const std::vector<ex::HandCounts> presses{Counts(0,0,4),Counts(0,0,1),Counts(0,0,-4),Counts(0,0,-1)};
        for(size_t i=0;i<presses.size();++i){
            const auto result=machine.HandStep(presses[i],kReady,toy.Fn());
            CHECK(result.outcome==LiveHandOutcome::accepted && result.returned_to_base==(i==presses.size()-1));
            machine.Committed();
        }
        CHECK(machine.Source()==LivePlacementSource::auto_start && Same(machine.Placement(),estimate) && !machine.View().hand_entered);
        // In doubles 0.2+0.05-0.2-0.05 is not 0.
        CHECK(0.2+0.05-0.2-0.05!=0.0);
    }
    // An estimate that was outside the envelope (applied beyond it) and that the hand steps left and came back to: the position that the
    // estimate found, with what was said about its range.
    {
        Toy limit;limit.tx_limit_mm=6.0;
        auto machine=Started();
        const auto job=machine.BeginJob();
        auto outcome=Usable(Pose{kBase.rx_deg,kBase.ry_deg,kBase.rz_deg,kBase.tx_mm+9.0,kBase.ty_mm,kBase.tz_percent});
        outcome.beyond_envelope=true;outcome.exceeded={"position"};
        machine.Accept(*job,outcome);machine.Committed();
        const auto outside=machine.View();
        CHECK(outside.beyond_envelope && outside.source==LivePlacementSource::auto_start);
        // A press that leaves the position outside the envelope is refused; one that brings the result inside is accepted (-52 px is -3.25 mm).
        CHECK(machine.HandStep(Counts(-4),kReady,limit.Fn()).outcome==LiveHandOutcome::refused_envelope);
        CHECK(machine.HandStep(Counts(-52),kReady,limit.Fn()).outcome==LiveHandOutcome::accepted);
        machine.Committed();
        CHECK(machine.Source()==LivePlacementSource::manual && !machine.View().beyond_envelope && machine.Placement().pose.tx_mm==kBase.tx_mm+9.0-3.25);
        const auto calls=limit.calls;
        const auto back=machine.HandStep(Counts(52),kReady,limit.Fn());
        CHECK(back.outcome==LiveHandOutcome::accepted && back.returned_to_base && limit.calls==calls);
        machine.Committed();
        const auto view=machine.View();
        CHECK(Same(view.mapping,outside.mapping) && view.source==LivePlacementSource::auto_start && view.beyond_envelope && view.exceeded_components==outside.exceeded_components);
        CHECK(!view.hand_entered && view.hand_returned);
    }
    // A sum that came back to 0 before the position that waited was drawn: P was never moved, and nothing waits.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto before=machine.View();
        CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
        const auto wanted=machine.WantedSerial();
        const auto back=machine.HandStep(Counts(-12),kReady,toy.Fn());
        CHECK(back.outcome==LiveHandOutcome::accepted && back.returned_to_base && !machine.HasPending() && machine.WantedSerial()==wanted+1);
        CHECK(Same(machine.Wanted(),before.mapping) && machine.Serial()==before.serial && machine.Source()==LivePlacementSource::auto_start && !machine.View().hand_entered);
    }
    // A press that gives the condition's own position, bit for bit, is not by hand either (the sum is not 0): the source is fixed-condition.
    {
        auto machine=Placed(Pose{kBase.rx_deg,kBase.ry_deg,kBase.rz_deg,kBase.tx_mm+0.25,kBase.ty_mm,kBase.tz_percent});
        const auto result=machine.HandStep(Counts(-4),kReady,toy.Fn());
        CHECK(result.outcome==LiveHandOutcome::accepted && result.became_condition_position && !result.returned_to_base);
        machine.Committed();
        const auto view=machine.View();
        CHECK(view.source==LivePlacementSource::fixed_condition && Same(view.mapping,ex::RegisteredMapping{kBase,{},std::nullopt}) && !view.hand_entered && !view.hand_base && !view.hand_returned);
        // The next press builds on this position, which is not by hand.
        CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted && toy.seen.back().second==Counts(4) && Same(toy.seen.back().first,view.mapping));
    }
}

// 21. The steps of the buttons are whole counts: 12 px is 12, 4 px is 4, 1 px is 1, 0.2 degrees is 4, 0.05 degrees is 1, and no other.
void HandStepSizes(){
    CHECK(ex::kHandCoarseSeamCounts==12 && ex::kHandFineSeamCounts==4 && ex::kHandPixelSeamCounts==1);
    CHECK(ex::kHandCoarseRotationCounts==4 && ex::kHandFineRotationCounts==1 && ex::kHandPixelRotationCounts==1);
    CHECK(ex::HandValuesOf(Counts(ex::kHandPixelSeamCounts)).seam_dx_px==1.0 && ex::HandValuesOf(Counts(0,-ex::kHandPixelSeamCounts)).seam_dy_px==-1.0);
    CHECK(ex::HandValuesOf(Counts(ex::kHandCoarseSeamCounts)).seam_dx_px==12.0 && ex::HandValuesOf(Counts(ex::kHandFineSeamCounts)).seam_dx_px==4.0);
    CHECK(ex::HandValuesOf(Counts(0,ex::kHandCoarseSeamCounts)).seam_dy_px==12.0 && ex::HandValuesOf(Counts(0,-ex::kHandFineSeamCounts)).seam_dy_px==-4.0);
    CHECK(ex::HandValuesOf(Counts(0,0,ex::kHandCoarseRotationCounts)).rotation_deg==0.2 && ex::HandValuesOf(Counts(0,0,ex::kHandFineRotationCounts)).rotation_deg==0.05);
    // What the check is given for each of the steps, from the same base: the sum in counts, and the values made from it once.
    for(const auto& step:{Counts(12),Counts(4),Counts(1),Counts(0,1),Counts(0,0,4),Counts(0,0,1),Counts(-12),Counts(0,-4),Counts(0,0,-4)}){
        Toy toy;
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(machine.HandStep(step,kReady,toy.Fn()).outcome==LiveHandOutcome::accepted && toy.seen.size()==1 && toy.seen[0].second==step);
    }
    // Four smallest steps are one fine step: the same position to the bit and the same fields of the record. The way back is the automatic position.
    {
        Toy toy;
        const Pose automatic{0.3,-0.1,0.5,2.0,-1.0,0.2};
        auto by_one=Placed(automatic),by_four=Placed(automatic);
        const auto start=by_one.View();
        for(int i=0;i<4;++i){CHECK(by_one.HandStep(Counts(1),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);by_one.Committed();}
        CHECK(by_four.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);by_four.Committed();
        const auto one=by_one.View(),four=by_four.View();
        CHECK(Same(one.mapping,four.mapping) && one.hand_entered && four.hand_entered && *one.hand_entered==*four.hand_entered);
        CHECK(LivePlacementManualFields(*one.hand_entered)==LivePlacementManualFields(*four.hand_entered) &&
            LivePlacementManualFields(*one.hand_entered)=="manual_seam_dx_px=4 manual_seam_dy_px=0 manual_rotation_deg=0");
        for(int i=0;i<4;++i){
            const auto back=by_one.HandStep(Counts(-1),kReady,toy.Fn());
            CHECK(back.outcome==LiveHandOutcome::accepted && back.returned_to_base==(i==3));
            by_one.Committed();
        }
        CHECK(Same(by_one.View().mapping,start.mapping) && by_one.View().source==start.source && !by_one.View().hand_entered);
    }
    // The record's fields for a hand position: the values are written like the position.
    CHECK(LivePlacementManualFields(Counts(12,-4,4))=="manual_seam_dx_px=12 manual_seam_dy_px=-4 manual_rotation_deg=0.20000000000000001");
    CHECK(LivePlacementManualFields(Counts(1,-1,1))=="manual_seam_dx_px=1 manual_seam_dy_px=-1 manual_rotation_deg=0.050000000000000003");
    CHECK(LivePlacementSourceCode(LivePlacementSource::manual)=="manual" && LiveHandOutcomeCode(LiveHandOutcome::refused_envelope)=="envelope");
}

// 22. A pair capture freezes P. What it is given is P as it is drawn, never the position that waits; the position that waited is dropped and
// WantedSerial moves, so that a bake in progress for it is dropped too; a running estimate's result is dropped and the ask stays; the button and
// a hand press are refused until the result is in.
void CaptureFreezesP(){
    Toy toy;
    // A hand position waits to be drawn.
    {
        auto machine=ByHand(toy,Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},Counts(12));
        const auto drawn=machine.Placement();
        const auto serial=machine.Serial();
        CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
        const auto wanted=machine.WantedSerial();
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.dropped_pending && !begin.dropped_estimate && begin.grant);
        CHECK(Same(begin.grant->mapping,drawn) && begin.grant->serial==serial && begin.grant->source==LivePlacementSource::manual && begin.grant->base_source==LivePlacementSource::auto_start &&
            begin.grant->hand_entered==Counts(12) && begin.grant->condition_sha256==kSha);
        CHECK(!machine.HasPending() && machine.WantedSerial()==wanted+1 && Same(machine.Wanted(),drawn) && machine.Capturing());
        // A bake that was in progress for the position that waited ends after the request: it commits nothing.
        machine.Committed();
        CHECK(Same(machine.Placement(),drawn) && machine.Serial()==serial && machine.View().hand_entered==Counts(12));
        // Refused while frozen.
        const auto before=machine.View();const auto frozen_wanted=machine.WantedSerial();
        CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::refused_capturing && Unchanged(machine,before,frozen_wanted));
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::capturing && machine.Activity()==LivePlacementActivity::idle);
        CHECK(machine.BeginCapture(true).admission==LiveCaptureAdmission::already_capturing && machine.View().capturing);
    }
    // An estimate is running: its result is dropped, and the ask stays.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto drawn=machine.Placement();
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto job=machine.BeginJob();
        const auto serial=machine.Serial();
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && !begin.dropped_pending && begin.dropped_estimate && Same(begin.grant->mapping,drawn) && begin.grant->serial==serial);
        CHECK(begin.grant->source==LivePlacementSource::auto_start && !begin.grant->base_source && !begin.grant->hand_entered);
        CHECK(machine.Activity()==LivePlacementActivity::requested && machine.View().ask==LiveEstimateAsk::button);
        CHECK(machine.Accept(*job,Usable(Pose{0.9,0,0,0,0,0}))==LivePlacementMachine::AcceptKind::discarded_stale && !machine.HasPending());
        CHECK(machine.Activity()==LivePlacementActivity::requested && !machine.BeginJob());   // no job begins while P is held
        CHECK(Same(machine.Placement(),drawn) && machine.Serial()==serial);
        // The capture ended with no JPEG (it failed, or it was not a pair): P is free, and the ask that was kept runs once.
        machine.EndCapture();
        CHECK(!machine.Capturing());
        const auto again=machine.BeginJob();
        CHECK(again && again->full_reason==LiveFullReason::button && !machine.BeginJob());
    }
    // An estimate's result waits to be drawn: it is dropped, and the ask stays.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto drawn=machine.Placement();
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto job=machine.BeginJob();
        machine.Accept(*job,Usable(Pose{0.9,0,0,0,0,0}));
        const auto wanted=machine.WantedSerial();
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.dropped_pending && begin.dropped_estimate && Same(begin.grant->mapping,drawn) && machine.WantedSerial()==wanted+1 && !machine.HasPending());
        CHECK(machine.Activity()==LivePlacementActivity::requested);
        machine.Committed();
        CHECK(Same(machine.Placement(),drawn) && machine.Counters().placed==1);
    }
    // The screen was not drawn with P: nothing is admitted, and nothing changes.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto before=machine.View();const auto wanted=machine.WantedSerial();
        const auto begin=machine.BeginCapture(false);
        CHECK(begin.admission==LiveCaptureAdmission::not_drawn && !begin.grant && !machine.Capturing() && Unchanged(machine,before,wanted));
        LivePlacementMachine unconfigured;
        CHECK(unconfigured.BeginCapture(true).admission==LiveCaptureAdmission::not_configured);
    }
    // A session begins after the capture: it is free again (the machine is carried to the next session).
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(machine.BeginCapture(true).admission==LiveCaptureAdmission::accepted);
        machine.BeginSession(kSha,kBase,true);
        CHECK(!machine.Capturing() && machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
    }
}

// 23. The result of a capture leaves P as it is (the source and the serial too), whatever the level it can have (#437): `confirmed`, or G4 when the JPEG
// fell to the condition's position; a hand position stays by hand. G1 to G3 are refused.
void CaptureResultKeepsP(){
    Toy toy;
    // confirmed, P by estimate (a position that was outside the envelope keeps what was said about it).
    {
        auto machine=Started();
        const auto job=machine.BeginJob();
        auto outcome=Usable(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});outcome.beyond_envelope=true;outcome.exceeded={"position"};
        machine.Accept(*job,outcome);machine.Committed();
        const auto drawn=machine.Placement();
        const auto serial=machine.Serial();
        const auto grant=machine.BeginCapture(true).grant;
        CHECK(machine.ApplyCapture(drawn,"confirmed",kSha,std::nullopt,grant->serial));
        const auto view=machine.View();
        CHECK(view.serial==serial && view.source==LivePlacementSource::auto_start && Same(view.mapping,drawn) && view.beyond_envelope && !view.capturing);
        CHECK(view.capture && view.capture->level=="confirmed" && view.capture->made_with_placement && !view.capture->difference_px && Same(view.capture->before,drawn));
        CHECK(view.activity==LivePlacementActivity::idle && !view.ask && !machine.BeginJob());
    }
    // confirmed with another mapping, or another serial: refused, and the capture is over all the same.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto before=machine.View();
        CHECK(machine.BeginCapture(true).admission==LiveCaptureAdmission::accepted);
        CHECK(!machine.ApplyCapture(ex::RegisteredMapping{Pose{0.31,-0.1,0.5,2.0,-1.0,0.2},{},std::nullopt},"confirmed",kSha) && !machine.Capturing());
        CHECK(Same(machine.Placement(),before.mapping) && machine.Serial()==before.serial && !machine.Capture());
        CHECK(!machine.ApplyCapture(before.mapping,"confirmed",kSha,std::nullopt,before.serial+1) && !machine.Capture());
        CHECK(!machine.ApplyCapture(before.mapping,"confirmed",kOtherSha) && machine.Serial()==before.serial);
        CHECK(machine.ApplyCapture(before.mapping,"confirmed",kSha,std::nullopt,before.serial) && machine.Serial()==before.serial);
    }
    // A hand position: confirmed, and G4 (the JPEG was made with the condition's own position because the hand position failed the cover check).
    for(const char* level:{"confirmed","G4"}){
        auto machine=ByHand(toy,Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},Counts(12,4,4));
        const auto before=machine.View();
        const auto grant=machine.BeginCapture(true).grant;
        const ex::RegisteredMapping jpeg=std::string(level)=="G4"?ex::RegisteredMapping{kBase,{},std::nullopt}:before.mapping;
        CHECK(machine.ApplyCapture(jpeg,level,kSha,std::nullopt,grant->serial));
        const auto view=machine.View();
        CHECK(view.source==LivePlacementSource::manual && Same(view.mapping,before.mapping) && view.serial==before.serial && view.hand_entered==Counts(12,4,4) && view.base_source==before.base_source);
        CHECK(view.capture && view.capture->level==level && !machine.BeginJob() && view.activity==LivePlacementActivity::idle);
        // The position is by hand still: the next hand press builds on the same base.
        CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted && Same(toy.seen.back().first,*before.hand_base) && toy.seen.back().second==Counts(16,4,4));
    }
    // A hand position with a level that a hand position cannot have: refused, and P stays.
    {
        auto machine=ByHand(toy,Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},Counts(12));
        const auto before=machine.View();
        for(const char* level:{"G1","G2","G3"})CHECK(!machine.ApplyCapture(ex::RegisteredMapping{kBase,{},std::nullopt},level,kSha) && machine.Source()==LivePlacementSource::manual && machine.Serial()==before.serial);
    }
    // An estimate's P: G1 to G3 are refused, G4 (the cheap check refused P) and confirmed keep it; the serial never moves.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto before=machine.View();
        const ex::RegisteredMapping jpeg{Pose{0.31,-0.12,0.52,2.25,-1.125,0.21},{},std::nullopt};
        for(const char* level:{"G1","G2","G3"})CHECK(!machine.ApplyCapture(jpeg,level,kSha) && machine.Serial()==before.serial && Same(machine.Placement(),before.mapping));
        CHECK(machine.ApplyCapture(ex::RegisteredMapping{kBase,{},std::nullopt},"G4",kSha) && machine.Serial()==before.serial && Same(machine.Placement(),before.mapping) &&
            machine.Source()==LivePlacementSource::auto_start && !machine.Capture()->made_with_placement);
        const auto grant=machine.BeginCapture(true).grant;
        CHECK(machine.ApplyCapture(machine.Placement(),"confirmed",kSha,std::nullopt,grant->serial) && machine.Source()==LivePlacementSource::auto_start &&
            machine.Serial()==before.serial && machine.Capture()->made_with_placement);
    }
    // A pair capture, the result of which is applied, ends what a hand step left waiting too (the freeze took it, so nothing is left).
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
        (void)machine.BeginCapture(true);
        CHECK(machine.ApplyCapture(machine.Placement(),"confirmed",kSha) && !machine.HasPending());
    }
}

// 24. The condition changes: a hand-set P is dropped with the rest of P, and the screen is told; the same condition keeps it.
void ConditionChangeDropsTheHandPosition(){
    Toy toy;
    auto machine=ByHand(toy,Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},Counts(12));
    const auto serial=machine.Serial();
    machine.BeginSession(kSha,kBase,true);
    CHECK(machine.Source()==LivePlacementSource::manual && machine.Serial()==serial && machine.View().hand_entered==Counts(12) && !machine.View().hand_discarded_by_condition);
    CHECK(machine.Activity()==LivePlacementActivity::idle && !machine.BeginJob());
    const Pose other{0.9,0,0,0,0,0};
    machine.BeginSession(kOtherSha,other,true);
    const auto view=machine.View();
    CHECK(view.source==LivePlacementSource::fixed_condition && view.serial>serial && view.mapping.pose.rx_deg==0.9 && !view.hand_entered && !view.hand_base && !view.base_source);
    CHECK(view.hand_discarded_by_condition && view.activity==LivePlacementActivity::requested && view.ask==LiveEstimateAsk::condition_changed);
    CHECK(!machine.HasPending());
    // A position that was not by hand: nothing is said about a hand position.
    auto plain=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    plain.BeginSession(kOtherSha,other,true);
    CHECK(!plain.View().hand_discarded_by_condition);
    // A hand position that waited when the condition changed is dropped with the rest.
    auto waiting=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    CHECK(waiting.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
    waiting.BeginSession(kOtherSha,other,true);
    CHECK(!waiting.HasPending() && waiting.Source()==LivePlacementSource::fixed_condition);
    // A hand position that waits when the same condition is begun again is kept (the new session draws it first).
    auto resumed=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    CHECK(resumed.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
    resumed.BeginSession(kSha,kBase,false);
    CHECK(resumed.HasPending() && resumed.View().hand_wanted==Counts(12));
}

// 25. P changes in four ways only: an estimate that was asked for, a hand press, a capture's result, a condition that changed. Calls that are
// none of these (refused presses, requests that are refused, jobs that were not asked for, a session of the same condition, the view) leave a
// hand position as it is.
void HandPositionDoesNotDrift(){
    Toy toy;
    // P by hand, with a job of the button that the press overtook (it ran when the press came, and its result has not come back).
    auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto old_job=machine.BeginJob();
    CHECK(old_job.has_value());
    CHECK(machine.HandStep(Counts(12,-4,4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
    machine.Committed();
    CHECK(machine.Source()==LivePlacementSource::manual);
    const ex::RegisteredMapping elsewhere{Pose{0.9,0.1,-0.4,3.0,1.0,0.5},{},std::nullopt};
    const auto serial=machine.Serial(),wanted=machine.WantedSerial();
    const auto before=machine.View();
    bool refused=old_job.has_value();   // every call below that is to be refused is refused
    for(int i=0;i<100000;++i){
        (void)machine.BeginJob();
        (void)machine.View();
        // The result of the overtaken job (the first one clears the job that was in flight; the rest are not the machine's), and its release.
        if(old_job){
            refused=refused && machine.Accept(*old_job,Usable(elsewhere.pose))==LivePlacementMachine::AcceptKind::discarded_stale;
            machine.Release(*old_job);
        }
        // Results of a capture that do not apply: another condition, and a level that a hand position cannot have.
        refused=refused && !machine.ApplyCapture(elsewhere,"G1",kOtherSha) && !machine.ApplyCapture(elsewhere,"G2",kSha);
        if(i%1000==0){
            // The button and a press while a pair capture holds P (both refused), then the capture ends with no JPEG.
            refused=refused && machine.BeginCapture(true).admission==LiveCaptureAdmission::accepted;
            refused=refused && machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::capturing;
            refused=refused && machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::refused_capturing;
            machine.EndCapture();
            machine.BeginSession(kSha,kBase,true);
            (void)machine.HandStep(Counts(4),LiveHandContext{false,true},toy.Fn());     // stopped
            (void)machine.HandStep(Counts(4),LiveHandContext{true,false},toy.Fn());     // not drawn
            (void)machine.HandStep(Counts(0),kReady,toy.Fn());                            // nothing
            (void)machine.BeginCapture(false);
            machine.Committed();
            machine.DrawFailed("none");
            machine.EndCapture();
        }
    }
    CHECK(machine.Serial()==serial && machine.WantedSerial()==wanted && Unchanged(machine,before,wanted) && machine.View().hand_base && Same(*machine.View().hand_base,*before.hand_base));
    CHECK(machine.Counters().jobs==before.counters.jobs && toy.calls==1);
    CHECK(refused && machine.Counters().discarded_stale==before.counters.discarded_stale+100000);
}

// 26. An estimate's result that comes while a press is checked loses to the press (ADR-0046: a hand move made meanwhile withdraws the estimate):
// the press is accepted, the result that waited to be drawn is dropped, and the position that waits is the hand's. Only a change of P itself, or
// of the hand position that waits, makes the press stale.
void HandStepWinsOverAnEstimateThatComesDuringItsCheck(){
    Toy toy;
    const auto race=[&](LivePlacementMachine& machine,const char* what){
        const auto job=machine.BeginJob();
        Check(job.has_value(),what);
        const auto base=machine.Placement();
        const auto prepared=machine.PrepareHandStep(Counts(12),kReady);
        Check(prepared.outcome==LiveHandOutcome::accepted,what);
        // The estimate ends while the press is checked: its position waits to be drawn.
        Check(machine.Accept(*job,Usable(Pose{0.9,0,0,0,0,0}))==LivePlacementMachine::AcceptKind::pending_draw && machine.HasPending(),what);
        const auto result=machine.CommitHandStep(prepared.proposal,EvaluateLiveHandCheck(toy.Fn(),prepared.proposal));
        Check(result.outcome==LiveHandOutcome::accepted && result.withdrew_estimate,what);
        Check(Same(machine.Wanted(),Toy::Solved(base,Counts(12))) && machine.View().hand_wanted==Counts(12) && machine.Activity()==LivePlacementActivity::idle,what);
        machine.Committed();
        const auto view=machine.View();
        Check(view.source==LivePlacementSource::manual && Same(view.mapping,Toy::Solved(base,Counts(12))) && view.counters.hand_withdrawn_estimates==1,what);
        Check(!machine.BeginJob() && view.outcome==LivePlacementOutcomeKind::none,what);
    };
    // The estimate of the first session.
    {
        auto machine=Started();
        const auto placed=machine.Counters().placed;
        race(machine,"the first session's estimate loses to a press made while it ran");
        CHECK(machine.Counters().placed==placed && machine.View().base_source==LivePlacementSource::fixed_condition);
    }
    // The button's estimate.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        race(machine,"the button's estimate loses to a press made while it ran");
        CHECK(machine.View().base_source==LivePlacementSource::auto_start);
    }
    // A press on a hand position that waits, while the button's estimate ran: the sum of both presses, from the same base.
    {
        auto machine=ByHand(toy,Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},Counts(12));
        const auto hand_base=*machine.View().hand_base;
        CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);   // waits to be drawn
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto job=machine.BeginJob();
        const auto prepared=machine.PrepareHandStep(Counts(4),kReady);
        CHECK(machine.Accept(*job,Usable(Pose{0.9,0,0,0,0,0}))==LivePlacementMachine::AcceptKind::pending_draw);   // replaces the hand position that waited
        const auto result=machine.CommitHandStep(prepared.proposal,EvaluateLiveHandCheck(toy.Fn(),prepared.proposal));
        CHECK(result.outcome==LiveHandOutcome::accepted && result.withdrew_estimate && result.total==Counts(20));
        CHECK(Same(machine.Wanted(),Toy::Solved(hand_base,Counts(20))));
    }
    // P itself changed while the press was checked (the estimate was drawn): the press is stale and P is the estimate.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
        const auto job=machine.BeginJob();
        const auto prepared=machine.PrepareHandStep(Counts(12),kReady);
        machine.Accept(*job,Usable(Pose{0.9,0,0,0,0,0}));
        machine.Committed();
        const auto drawn=machine.View();
        const auto result=machine.CommitHandStep(prepared.proposal,EvaluateLiveHandCheck(toy.Fn(),prepared.proposal));
        CHECK(result.outcome==LiveHandOutcome::refused_stale && !machine.HasPending() && Same(machine.Placement(),drawn.mapping) && machine.Source()==LivePlacementSource::auto_button);
    }
    // The hand position that waited was dropped while the press was checked (its bake failed): the sum the press built on is gone, so it is stale.
    {
        auto machine=ByHand(toy,Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},Counts(12));
        CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
        const auto prepared=machine.PrepareHandStep(Counts(4),kReady);
        CHECK(prepared.proposal.total==Counts(20));
        machine.DrawFailed("bake-failed");
        const auto result=machine.CommitHandStep(prepared.proposal,EvaluateLiveHandCheck(toy.Fn(),prepared.proposal));
        CHECK(result.outcome==LiveHandOutcome::refused_stale && !machine.HasPending() && machine.View().hand_entered==Counts(12));
    }
}

// ---- A position corrected from the photos (#437) ----
// The mapping a capture's JPEG was remade with (pose and paper surface; never layer 2).
const ex::RegisteredMapping kCorrected{Pose{0.32,-0.13,0.47,2.5,-1.25,0.25},ex::SurfacePlane{3.0,0.0005,-0.001},std::nullopt};
const std::string kCorrectedLevel(kLiveCapturePhotoCorrectedLevel);
// The nine numbers of two mappings are the same bits (not only equal: -0 and +0 differ here).
bool Bits(const ex::RegisteredMapping& a,const ex::RegisteredMapping& b){
    const double x[]={a.pose.rx_deg,a.pose.ry_deg,a.pose.rz_deg,a.pose.tx_mm,a.pose.ty_mm,a.pose.tz_percent,a.surface.h0_mm,a.surface.slope_x,a.surface.slope_y};
    const double y[]={b.pose.rx_deg,b.pose.ry_deg,b.pose.rz_deg,b.pose.tx_mm,b.pose.ty_mm,b.pose.tz_percent,b.surface.h0_mm,b.surface.slope_x,b.surface.slope_y};
    return std::memcmp(x,y,sizeof(x))==0;
}
// A pair capture is given P, and its JPEG was remade with `corrected`: the record's level photo-corrected, with the serial it was given.
bool TakeCorrection(LivePlacementMachine& machine,const ex::RegisteredMapping& corrected=kCorrected){
    const auto begin=machine.BeginCapture(true);
    if(begin.admission!=LiveCaptureAdmission::accepted || !begin.grant)return false;
    return machine.ApplyCapture(corrected,kCorrectedLevel,kSha,std::nullopt,begin.grant->serial,1.5);
}

// A capture whose JPEG was remade with a position corrected from the photos: the position waits to be drawn, and P becomes it (bit for bit,
// after-capture, serial +1) only when it has been drawn. The next pair capture is given it.
void PhotoCorrectionIsTakenAndDrawn(){
    auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    const auto before=machine.View();
    CHECK(machine.CheckPhotoCorrection(kCorrected,kSha,before.serial)==LivePhotoCorrectionAnswer::accepted);
    const auto begin=machine.BeginCapture(true);
    CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant && begin.grant->serial==before.serial);
    const auto wanted=machine.WantedSerial();
    CHECK(machine.ApplyCapture(kCorrected,kCorrectedLevel,kSha,std::nullopt,begin.grant->serial,1.5) && !machine.Capturing());
    // It waits: what is drawn next is the corrected mapping, and P, its source and its serial are what they were.
    CHECK(machine.HasPending() && machine.PendingIsPhotoCorrection() && !machine.PendingIsEstimate() && Bits(machine.Wanted(),kCorrected) && machine.WantedSerial()==wanted+1);
    CHECK(Bits(machine.Placement(),before.mapping) && machine.Serial()==before.serial && machine.Source()==LivePlacementSource::auto_start);
    auto view=machine.View();
    CHECK(view.photo_corrected_wanted && Bits(*view.photo_corrected_wanted,kCorrected) && !view.photo_corrected_wanted->parallax && !view.photo_corrected_not_drawn);
    CHECK(!view.hand_wanted && !view.hand_entered && view.activity==LivePlacementActivity::idle && !view.ask);
    CHECK(view.capture && view.capture->level==kCorrectedLevel && !view.capture->made_with_placement && Bits(view.capture->before,before.mapping) &&
        view.capture->before_source==LivePlacementSource::auto_start && view.capture->difference_px==1.5);
    CHECK(view.counters.photo_corrections_taken==1 && view.counters.photo_corrections_drawn==0);
    // The machine is a value: a copy carries the position that waits, and drawing it in the copy leaves the original waiting.
    {
        auto copy=machine;
        copy.Committed();
        CHECK(Bits(copy.Placement(),kCorrected) && machine.PendingIsPhotoCorrection() && Bits(machine.Placement(),before.mapping));
    }
    // Drawn.
    machine.Committed();
    view=machine.View();
    CHECK(Bits(view.mapping,kCorrected) && !view.mapping.parallax && view.source==LivePlacementSource::after_capture && view.serial==before.serial+1);
    CHECK(!machine.HasPending() && machine.WantedSerial()==wanted+1 && !view.photo_corrected_wanted && !view.photo_corrected_not_drawn);
    CHECK(!view.hand_entered && !view.hand_base && !view.base_source && !view.hand_returned && !view.beyond_envelope && view.exceeded_components.empty());
    CHECK(view.outcome==LivePlacementOutcomeKind::none && !view.capture && view.counters.photo_corrections_drawn==1);
    // The next pair capture is given the corrected position, bit for bit, with the serial that moved, and its JPEG made with it keeps it.
    const auto next=machine.BeginCapture(true);
    CHECK(next.admission==LiveCaptureAdmission::accepted && next.grant && Bits(next.grant->mapping,kCorrected) && next.grant->serial==before.serial+1 &&
        next.grant->source==LivePlacementSource::after_capture && !next.grant->base_source && !next.grant->hand_entered && next.grant->condition_sha256==kSha);
    CHECK(machine.ApplyCapture(next.grant->mapping,"confirmed",kSha,std::nullopt,next.grant->serial) && machine.Serial()==before.serial+1 &&
        machine.Source()==LivePlacementSource::after_capture);
    // From the condition's own position on a condition with no live estimate, and from an estimate applied beyond a range: the same, and
    // nothing is said of a range any more.
    {
        auto own=Started(false);
        const auto serial=own.Serial();
        CHECK(TakeCorrection(own));
        own.Committed();
        CHECK(Bits(own.Placement(),kCorrected) && own.Source()==LivePlacementSource::after_capture && own.Serial()==serial+1);
    }
    {
        auto beyond=Started();
        const auto job=beyond.BeginJob();
        auto outcome=Usable(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});outcome.beyond_envelope=true;outcome.exceeded={"position"};
        beyond.Accept(*job,outcome);beyond.Committed();
        CHECK(beyond.View().beyond_envelope);
        CHECK(TakeCorrection(beyond));
        beyond.Committed();
        CHECK(!beyond.View().beyond_envelope && beyond.View().exceeded_components.empty() && beyond.Source()==LivePlacementSource::after_capture);
    }
    // A corrected mapping that carries a layer 2 that moves nothing is a position: it is kept without layer 2.
    {
        auto still=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        ex::ParallaxProfile zero;zero.q_px={0.0,0.0};
        auto with_zero=kCorrected;with_zero.parallax=zero;
        CHECK(TakeCorrection(still,with_zero) && !still.Wanted().parallax);
        still.Committed();
        CHECK(Bits(still.Placement(),kCorrected) && !still.Placement().parallax);
    }
}

// A position corrected from the photos that is refused changes nothing: P, its source, its serial, what waits and what is asked for stay, and
// the capture is over all the same. The check says why.
void PhotoCorrectionIsRefused(){
    Toy toy;
    const auto refused=[](LivePlacementMachine& machine,const ex::RegisteredMapping& mapping,const std::string& sha,std::optional<std::uint64_t> serial,
        LivePhotoCorrectionAnswer why){
        const auto before=machine.View();
        const auto wanted=machine.WantedSerial();
        const bool pending=machine.HasPending();
        CHECK(machine.CheckPhotoCorrection(mapping,sha,serial)==why);
        CHECK(!machine.ApplyCapture(mapping,kCorrectedLevel,sha,std::nullopt,serial));
        CHECK(Unchanged(machine,before,wanted) && Bits(machine.Placement(),before.mapping) && machine.HasPending()==pending && !machine.Capturing());
        CHECK(machine.View().hand_wanted==before.hand_wanted && machine.View().photo_corrected_wanted.has_value()==before.photo_corrected_wanted.has_value());
        CHECK(machine.Counters().photo_corrections_taken==before.counters.photo_corrections_taken);
    };
    // Not configured.
    {
        LivePlacementMachine machine;
        CHECK(machine.CheckPhotoCorrection(kCorrected,kSha,0)==LivePhotoCorrectionAnswer::not_configured);
        CHECK(!machine.ApplyCapture(kCorrected,kCorrectedLevel,kSha,std::nullopt,0) && !machine.HasPending());
    }
    // P by hand: never replaced from the photos (the press wins until the person returns to the automatic position).
    {
        auto machine=ByHand(toy,Pose{0.3,-0.1,0.5,2.0,-1.0,0.2},Counts(12,4,4));
        const auto grant=machine.BeginCapture(true).grant;
        refused(machine,kCorrected,kSha,grant->serial,LivePhotoCorrectionAnswer::manual);
        CHECK(machine.Source()==LivePlacementSource::manual && machine.View().hand_entered==Counts(12,4,4));
    }
    // Another serial, no serial, another condition.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto serial=machine.Serial();
        (void)machine.BeginCapture(true);
        refused(machine,kCorrected,kSha,serial+1,LivePhotoCorrectionAnswer::other_serial);
        (void)machine.BeginCapture(true);
        refused(machine,kCorrected,kSha,std::nullopt,LivePhotoCorrectionAnswer::no_serial);
        (void)machine.BeginCapture(true);
        refused(machine,kCorrected,kOtherSha,serial,LivePhotoCorrectionAnswer::other_condition);
    }
    // A mapping with a layer 2 that moves something, and mappings that are not finite.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        auto layered=kCorrected;
        ex::ParallaxProfile profile;profile.q_px={0.0,0.5,0.0};profile.row_spacing_px=10;profile.a_px=4;profile.l_px=8;
        layered.parallax=profile;
        (void)machine.BeginCapture(true);
        refused(machine,layered,kSha,machine.Serial(),LivePhotoCorrectionAnswer::layer_two);
        auto nan=kCorrected;nan.pose.ty_mm=std::numeric_limits<double>::quiet_NaN();
        auto inf=kCorrected;inf.surface.slope_x=std::numeric_limits<double>::infinity();
        for(const auto& bad:{nan,inf}){
            (void)machine.BeginCapture(true);
            refused(machine,bad,kSha,machine.Serial(),LivePhotoCorrectionAnswer::not_finite);
        }
    }
    // A hand step's position waits to be drawn (a result applied with no capture held): the press is not overridden.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
        refused(machine,kCorrected,kSha,machine.Serial(),LivePhotoCorrectionAnswer::hand_waiting);
        CHECK(machine.View().hand_wanted==Counts(12));
    }
    // A second record while one waits (of any level), and the same record again after it was drawn.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto serial=machine.Serial();
        const auto placed=machine.Placement();
        CHECK(TakeCorrection(machine));
        auto other=kCorrected;other.pose.tx_mm+=0.25;
        refused(machine,other,kSha,serial,LivePhotoCorrectionAnswer::already_waiting);
        refused(machine,kCorrected,kSha,serial,LivePhotoCorrectionAnswer::already_waiting);
        CHECK(!machine.ApplyCapture(placed,"confirmed",kSha,std::nullopt,serial) && !machine.ApplyCapture(ex::RegisteredMapping{kBase,{},std::nullopt},"G4",kSha,std::nullopt,serial));
        CHECK(Bits(machine.Wanted(),kCorrected) && machine.PendingIsPhotoCorrection() && machine.Capture()->level==kCorrectedLevel);
        machine.Committed();
        refused(machine,kCorrected,kSha,serial,LivePhotoCorrectionAnswer::other_serial);
        CHECK(machine.Serial()==serial+1 && Bits(machine.Placement(),kCorrected));
    }
    CHECK(LivePhotoCorrectionAnswerCode(LivePhotoCorrectionAnswer::manual)=="manual" && LivePhotoCorrectionAnswerCode(LivePhotoCorrectionAnswer::other_serial)=="other-serial" &&
        LivePhotoCorrectionAnswerCode(LivePhotoCorrectionAnswer::already_waiting)=="already-waiting" && LivePhotoCorrectionAnswerCode(LivePhotoCorrectionAnswer::accepted)=="accepted");
}

// While a position corrected from the photos waits to be drawn: no pair capture is admitted and the position keeps waiting; a hand press is
// refused as not drawn, and the position that waits is never read as a hand position (no hand field is opened); an estimate does not replace it.
void WhileTheCorrectionWaits(){
    Toy toy;
    auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted);
    const auto job=machine.BeginJob();
    CHECK(job.has_value());
    const auto press=machine.PrepareHandStep(Counts(12),kReady);   // made before the capture
    CHECK(press.outcome==LiveHandOutcome::accepted);
    const auto placed=machine.View();
    CHECK(TakeCorrection(machine));
    const auto wanted=machine.WantedSerial();
    const auto waits=[&]{
        return machine.PendingIsPhotoCorrection() && Bits(machine.Wanted(),kCorrected) && machine.WantedSerial()==wanted && Bits(machine.Placement(),placed.mapping) &&
            machine.Serial()==placed.serial && machine.Source()==placed.source && !machine.Capturing();
    };
    // The estimate that ran is dropped when its result comes; the button is busy and no job begins.
    if(job)CHECK(machine.Accept(*job,Usable(Pose{0.29,-0.1,0.5,1.75,-1.0,0.2}))==LivePlacementMachine::AcceptKind::discarded_stale);
    CHECK(waits());
    CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::busy && !machine.BeginJob() && machine.Activity()==LivePlacementActivity::idle);
    CHECK(waits());
    // A pair capture: not drawn, nothing is given, and the position keeps waiting.
    const auto begun=machine.Counters().captures_begun;
    for(const bool drawn:{true,false}){
        const auto begin=machine.BeginCapture(drawn);
        CHECK(begin.admission==LiveCaptureAdmission::not_drawn && !begin.grant && !begin.dropped_pending && !begin.dropped_estimate);
        CHECK(waits() && machine.Counters().captures_begun==begun);
    }
    // A hand press: refused as not drawn, and checked by nothing. No hand field is opened for a position that is not a hand step's.
    const auto calls=toy.calls;
    const auto prepared=machine.PrepareHandStep(Counts(12),kReady);
    CHECK(prepared.outcome==LiveHandOutcome::refused_not_drawn);
    CHECK(machine.HandStep(Counts(0,4,4),kReady,toy.Fn()).outcome==LiveHandOutcome::refused_not_drawn && toy.calls==calls);
    CHECK(machine.ReturnToAutomatic(kReady).outcome==LiveHandOutcome::refused_not_drawn);
    // A press that was prepared before the capture cannot be committed now.
    CHECK(machine.CommitHandStep(press.proposal,EvaluateLiveHandCheck(toy.Fn(),press.proposal)).outcome==LiveHandOutcome::refused_not_drawn);
    const auto view=machine.View();
    CHECK(!view.hand_wanted && !view.hand_entered && !view.hand_base && !view.base_source && view.photo_corrected_wanted);
    CHECK(waits() && view.counters.hand_accepted==0);
    // Drawn: the hand press works again and builds on the corrected position, which is not by hand.
    machine.Committed();
    CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted && Bits(toy.seen.back().first,kCorrected) && toy.seen.back().second==Counts(12));
    machine.Committed();
    CHECK(machine.Source()==LivePlacementSource::manual && machine.View().base_source==LivePlacementSource::after_capture && Bits(*machine.View().hand_base,kCorrected));
    // The window starts Live again right after it applies the capture's result: the machine is copied into the new session, which begins
    // with the same condition. The position that waits is carried into that one session; it is dropped as not drawn when another begins.
    // Another condition drops everything.
    {
        auto taken=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        const auto before=taken.View();
        CHECK(TakeCorrection(taken));
        // The first session after the shot, on a copy (as the window carries the machine into the new runtime): it still waits.
        auto carried=taken;
        const auto wanted=carried.WantedSerial();
        carried.BeginSession(kSha,kBase,true);
        const auto still=[&](const LivePlacementMachine& machine){
            const auto view=machine.View();
            return machine.PendingIsPhotoCorrection() && Bits(machine.Wanted(),kCorrected) && machine.WantedSerial()==wanted && Bits(view.mapping,before.mapping) &&
                view.serial==before.serial && view.source==before.source && view.photo_corrected_wanted && Bits(*view.photo_corrected_wanted,kCorrected) &&
                !view.photo_corrected_not_drawn && view.counters.photo_corrections_not_drawn==0;
        };
        CHECK(still(carried));
        for(const bool drawn:{true,false}){
            CHECK(carried.BeginCapture(drawn).admission==LiveCaptureAdmission::not_drawn);
            CHECK(still(carried) && !carried.Capturing());
        }
        CHECK(still(taken));   // the machine it was copied from is not touched
        // Drawn in that session: P becomes it, and the next pair capture is given it.
        {
            auto drawn=carried;
            drawn.Committed();
            const auto view=drawn.View();
            CHECK(Bits(view.mapping,kCorrected) && view.source==LivePlacementSource::after_capture && view.serial==before.serial+1 && !drawn.HasPending());
            CHECK(!view.photo_corrected_wanted && !view.photo_corrected_not_drawn && view.counters.photo_corrections_drawn==1);
            const auto begin=drawn.BeginCapture(true);
            CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant && Bits(begin.grant->mapping,kCorrected) && begin.grant->serial==before.serial+1);
        }
        // Not drawn, and a session of the same condition begins again: dropped as not drawn. P stays and the next pair capture is given it.
        {
            auto again=carried;
            again.BeginSession(kSha,kBase,true);
            const auto view=again.View();
            CHECK(!again.HasPending() && Bits(view.mapping,before.mapping) && view.serial==before.serial && view.source==before.source);
            CHECK(view.photo_corrected_not_drawn && !view.photo_corrected_wanted && view.counters.photo_corrections_not_drawn==1);
            const auto begin=again.BeginCapture(true);
            CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant && Bits(begin.grant->mapping,before.mapping) && begin.grant->serial==before.serial);
        }
    }
    {
        auto other=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(TakeCorrection(other));
        other.BeginSession(kOtherSha,kBase,true);
        CHECK(!other.HasPending() && other.Source()==LivePlacementSource::fixed_condition && Bits(other.Placement(),ex::RegisteredMapping{kBase,{},std::nullopt}));
        CHECK(!other.View().photo_corrected_not_drawn && !other.View().capture && other.Activity()==LivePlacementActivity::requested);
    }
}

// A position corrected from the photos that cannot be drawn: P, its source and its serial stay, the view says the JPEG of that capture was made
// with a position the live C does not draw, and the next pair capture is admitted with P.
void PhotoCorrectionNotDrawn(){
    auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
    const auto before=machine.View();
    CHECK(TakeCorrection(machine));
    const auto wanted=machine.WantedSerial();
    machine.DrawFailed("bake-failed");
    auto view=machine.View();
    CHECK(!machine.HasPending() && machine.WantedSerial()==wanted+1 && Bits(machine.Wanted(),before.mapping));
    CHECK(Bits(view.mapping,before.mapping) && view.serial==before.serial && view.source==before.source && view.outcome==before.outcome && view.last_failure.empty());
    CHECK(view.photo_corrected_not_drawn && !view.photo_corrected_wanted && view.capture && view.capture->level==kCorrectedLevel);
    CHECK(view.counters.photo_corrections_not_drawn==1 && view.counters.photo_corrections_drawn==0 && view.counters.hand_draw_failed==0 && view.counters.not_decided==before.counters.not_decided);
    const auto begin=machine.BeginCapture(true);
    CHECK(begin.admission==LiveCaptureAdmission::accepted && Bits(begin.grant->mapping,before.mapping) && begin.grant->serial==before.serial &&
        begin.grant->source==before.source);
    // The next capture's result: what was said of the one before is gone.
    CHECK(machine.ApplyCapture(before.mapping,"confirmed",kSha,std::nullopt,begin.grant->serial) && !machine.View().photo_corrected_not_drawn);
    // And the photos may correct it again at the next capture.
    CHECK(TakeCorrection(machine));
    machine.Committed();
    CHECK(Bits(machine.Placement(),kCorrected) && machine.Serial()==before.serial+1 && !machine.View().photo_corrected_not_drawn);
}

// "Back to automatic": the whole hand sum is taken off, the same answer as the presses that bring the sum back to 0 (P goes back to the position
// before the first hand press, bit for bit, with its source and no hand mark). When nothing was entered by hand it is refused as zero and
// changes nothing; it is refused as a hand press is while a capture holds P, Live is stopped or the screen is not drawn with P.
void BackToAutomatic(){
    Toy toy;
    const Pose estimate{0.3,-0.1,0.5,2.0,-1.0,0.2};
    // Two hand steps that were drawn, then back to automatic; against the presses that bring the sum to 0 by hand.
    {
        auto back=Placed(estimate);
        auto by_hand=Placed(estimate);
        const auto placed=back.View();
        for(auto* machine:{&back,&by_hand}){
            CHECK(machine->HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);machine->Committed();
            CHECK(machine->HandStep(Counts(0,4,4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);machine->Committed();
            CHECK(machine->Source()==LivePlacementSource::manual && machine->View().hand_entered==Counts(12,4,4));
        }
        const auto calls=toy.calls;
        const auto result=back.ReturnToAutomatic(kReady);
        CHECK(result.outcome==LiveHandOutcome::accepted && result.returned_to_base && result.total==Counts(0,0,0) && toy.calls==calls);   // not checked
        CHECK(Bits(back.Wanted(),placed.mapping) && back.Source()==LivePlacementSource::manual);   // it waits to be drawn
        back.Committed();
        const auto zero=by_hand.HandStep(Counts(-12,-4,-4),kReady,toy.Fn());
        CHECK(zero.outcome==LiveHandOutcome::accepted && zero.returned_to_base);
        by_hand.Committed();
        const auto a=back.View(),b=by_hand.View();
        CHECK(Bits(a.mapping,placed.mapping) && Bits(a.mapping,b.mapping) && a.source==LivePlacementSource::auto_start && a.source==b.source);
        CHECK(a.serial==placed.serial+3 && a.serial==b.serial && back.WantedSerial()==by_hand.WantedSerial());
        CHECK(!a.hand_entered && !a.hand_base && !a.base_source && !a.hand_wanted && a.hand_returned && a.hand_returned==b.hand_returned);
        CHECK(a.beyond_envelope==b.beyond_envelope && a.outcome==b.outcome && a.counters.hand_accepted==b.counters.hand_accepted);
        // Not by hand any more: the next capture may be corrected from the photos.
        CHECK(TakeCorrection(back));
        back.Committed();
        CHECK(Bits(back.Placement(),kCorrected) && back.Source()==LivePlacementSource::after_capture);
    }
    // A hand position that waits and was never drawn: nothing is left waiting and P is what it was.
    {
        auto machine=Placed(estimate);
        const auto placed=machine.View();
        CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
        const auto result=machine.ReturnToAutomatic(kReady);
        CHECK(result.outcome==LiveHandOutcome::accepted && result.returned_to_base && !machine.HasPending());
        CHECK(Bits(machine.Placement(),placed.mapping) && machine.Serial()==placed.serial && machine.Source()==LivePlacementSource::auto_start && !machine.View().hand_wanted);
    }
    // P by hand with another hand position waiting: both sums are taken off; back to the position before the first press.
    {
        auto machine=ByHand(toy,estimate,Counts(12));
        CHECK(machine.HandStep(Counts(4),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted);
        CHECK(machine.ReturnToAutomatic(kReady).outcome==LiveHandOutcome::accepted);
        machine.Committed();
        CHECK(machine.Source()==LivePlacementSource::auto_start && !machine.View().hand_entered && Bits(machine.Placement(),Placed(estimate).Placement()));
    }
    // Nothing entered by hand: refused as zero, nothing changes.
    for(auto machine:{Placed(estimate),Started()}){
        const auto before=machine.View();
        const auto wanted=machine.WantedSerial();
        CHECK(machine.ReturnToAutomatic(kReady).outcome==LiveHandOutcome::refused_zero);
        CHECK(Unchanged(machine,before,wanted) && !machine.HasPending());
    }
    // Refused as a hand press is: Live stopped, the screen not drawn with P, a capture holding P. Nothing changes.
    {
        auto machine=ByHand(toy,estimate,Counts(12,4,4));
        const auto before=machine.View();
        const auto wanted=machine.WantedSerial();
        CHECK(machine.ReturnToAutomatic(LiveHandContext{false,true}).outcome==LiveHandOutcome::refused_stopped);
        CHECK(machine.ReturnToAutomatic(LiveHandContext{true,false}).outcome==LiveHandOutcome::refused_not_drawn);
        CHECK(Unchanged(machine,before,wanted) && machine.Source()==LivePlacementSource::manual);
        (void)machine.BeginCapture(true);
        CHECK(machine.ReturnToAutomatic(kReady).outcome==LiveHandOutcome::refused_capturing && machine.View().hand_entered==Counts(12,4,4));
        CHECK(LivePlacementMachine().ReturnToAutomatic(kReady).outcome==LiveHandOutcome::refused_not_configured);
    }
}

// The counters that say how many times an estimate was asked for, run and placed: the mark of a put-away result must not move any of them.
struct AskCounts {
    std::uint64_t asked,jobs,placed,refused,captures;
    bool operator==(const AskCounts&) const=default;
};
AskCounts AskCountsOf(const LivePlacementMachine& machine){
    const auto& c=machine.Counters();
    return AskCounts{c.asked,c.jobs,c.placed,c.refused,c.captures_begun};
}

// 36. A result of a pair capture that was put away (M-18, #453). The mark is only a mark: it asks for nothing, moves nothing and leaves every
// counter as it was. It is read back as true only until an estimate is asked for (the button, accepted or refused), a hand step is accepted,
// a pair capture is admitted, a capture's result is applied, or the condition changes.
void ResultClosedMark(){
    Toy toy;
    CHECK(!Started().View().result_closed && !LivePlacementMachine().View().result_closed);
    // The mark changes nothing else: not P, not the serials, not the activity, not a count, and no job is made by it.
    {
        auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
        const auto before=machine.View();
        const auto wanted=machine.WantedSerial();
        const auto counts=AskCountsOf(machine);
        machine.MarkResultClosed();
        CHECK(machine.ResultClosed() && machine.View().result_closed);
        CHECK(Unchanged(machine,before,wanted) && AskCountsOf(machine)==counts && !machine.HasPending() && !machine.BeginJob());
        machine.MarkResultClosed();   // the same call twice is the same mark
        CHECK(machine.ResultClosed() && Unchanged(machine,before,wanted) && AskCountsOf(machine)==counts);
        // A copy keeps it, and takes it off in the copy only.
        auto copy=machine;
        CHECK(copy.View().result_closed);
        copy.ClearResultClosed();
        CHECK(!copy.View().result_closed && machine.View().result_closed && Unchanged(copy,before,wanted));
    }
    // A request that is waiting stays waiting: the mark is not an answer to it.
    {
        auto machine=Started();
        const auto counts=AskCountsOf(machine);
        machine.MarkResultClosed();
        CHECK(machine.Activity()==LivePlacementActivity::requested && AskCountsOf(machine)==counts);
        CHECK(machine.BeginJob().has_value() && machine.ResultClosed());
    }
    // The button takes it off, accepted or refused, and a job that is drawn afterwards does not put it back.
    {
        auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
        machine.MarkResultClosed();
        CHECK(machine.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::accepted && !machine.ResultClosed());
        const auto job=machine.BeginJob();
        machine.Accept(*job,Usable(Pose{0.4,0,0,2.0,0,0}));
        machine.Committed();
        CHECK(!machine.View().result_closed);
        auto busy=Started();
        busy.MarkResultClosed();
        CHECK(busy.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::busy && !busy.View().result_closed);
        LivePlacementMachine disabled;
        disabled.BeginSession(kSha,kBase,false);
        disabled.MarkResultClosed();
        CHECK(disabled.RequestEstimate(LiveEstimateAsk::button)==LiveAskResult::disabled && !disabled.View().result_closed);
    }
    // A hand step that is accepted takes it off, and so does the return to automatic; a hand step that is refused moves nothing and leaves it.
    {
        auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
        machine.MarkResultClosed();
        toy.unsolvable=true;
        CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::refused_unsolvable && machine.View().result_closed);
        CHECK(machine.HandStep(Counts(0),kReady,toy.Fn()).outcome==LiveHandOutcome::refused_zero && machine.View().result_closed);
        toy.unsolvable=false;
        CHECK(machine.HandStep(Counts(12),kReady,toy.Fn()).outcome==LiveHandOutcome::accepted && !machine.View().result_closed);
        machine.Committed();
        CHECK(!machine.View().result_closed);
        machine.MarkResultClosed();
        CHECK(machine.View().result_closed && machine.Source()==LivePlacementSource::manual);   // the reader that advises also reads the source
        CHECK(machine.ReturnToAutomatic(kReady).outcome==LiveHandOutcome::accepted && !machine.View().result_closed);
    }
    // A pair capture that is admitted takes it off; one that is not admitted leaves it; the result that is applied takes it off too.
    {
        auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
        machine.MarkResultClosed();
        CHECK(machine.BeginCapture(false).admission==LiveCaptureAdmission::not_drawn && machine.View().result_closed);
        CHECK(machine.BeginCapture(true).admission==LiveCaptureAdmission::accepted && !machine.View().result_closed);
        machine.EndCapture();
        CHECK(!machine.View().result_closed);
        machine.MarkResultClosed();
        CHECK(machine.View().result_closed);
        const auto begin=machine.BeginCapture(true);
        CHECK(begin.admission==LiveCaptureAdmission::accepted && begin.grant);
        machine.MarkResultClosed();   // marked while the capture runs: the result that is applied takes it off
        const auto given=machine.Placement();
        CHECK(machine.ApplyCapture(given,std::string(kLiveCaptureConfirmedLevel),kSha,std::nullopt,begin.grant->serial) && !machine.View().result_closed);
    }
    // A position corrected from the photos that is drawn after the result was put away is not an estimate: the mark stays.
    {
        auto machine=Placed(Pose{0.3,-0.1,0.5,2.0,-1.0,0.2});
        CHECK(TakeCorrection(machine));
        machine.MarkResultClosed();
        const auto counts=AskCountsOf(machine);
        machine.Committed();
        CHECK(machine.Source()==LivePlacementSource::after_capture && machine.View().result_closed && AskCountsOf(machine)==counts);
    }
    // The condition: the same one keeps the mark (the session after the result begins with it), another one takes it off.
    {
        auto machine=Placed(Pose{0.3,0,0,1.0,0,0});
        machine.MarkResultClosed();
        machine.BeginSession(kSha,kBase,true);
        CHECK(machine.View().result_closed);
        machine.BeginSession(kOtherSha,kBase,true);
        CHECK(!machine.View().result_closed);
    }
}
}

int main(){
    try{
        FirstSession();
        PlacedAfterTheDraw();
        NotDecided();
        AskedOnlyByRequest();
        Released();
        DrawFailed();
        AfterCapture();
        CaptureRefused();
        CaptureEndsWhatWasAsked();
        NextSession();
        KeptByHandAsksNoEstimateByItself();
        ValueSemantics();
        NoDrift();
        Fields();
        LayerTwoFields();
        BeyondEnvelope();
        HandStepBuildsOnTheBase();
        HandSumDoesNotDependOnTheOrder();
        HandStepBeforeTheDraw();
        HandBurstAcrossTheDrawWindows();
        HandStepRefused();
        HandStepWithdrawsTheEstimate();
        HandSumComesBackToZero();
        HandStepSizes();
        CaptureFreezesP();
        CaptureResultKeepsP();
        ConditionChangeDropsTheHandPosition();
        HandPositionDoesNotDrift();
        HandStepWinsOverAnEstimateThatComesDuringItsCheck();
        PhotoCorrectionIsTakenAndDrawn();
        PhotoCorrectionIsRefused();
        WhileTheCorrectionWaits();
        PhotoCorrectionNotDrawn();
        BackToAutomatic();
        ResultClosedMark();
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
