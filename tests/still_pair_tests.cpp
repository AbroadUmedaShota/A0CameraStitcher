#include "a0/phase0/experimental/still_pair.hpp"
#include "a0/phase0/experimental/still_pair_text.hpp"
#include "a0/phase0/experimental/pair_cycle_probe.hpp"
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
using namespace a0::phase0::experimental;
namespace {
using Clock=std::chrono::steady_clock;
struct Scripted {
    // What each step does for each body; unset means success.
    std::array<bool,2> preflight_ready{true,true},preflight_throws{},prepare_ready{true,true},prepare_throws{},collect_ok{true,true},collect_throws{},close_throws{};
    std::array<bool,2> preflight_out_of_focus{},prepare_out_of_focus{};
    // #430: why a refused preflight stopped, whether its Close was confirmed, and a hook that runs
    // after each preflight step (to revoke admission or let the deadline pass).
    std::array<StillPreflightKind,2> preflight_kind{};std::array<std::optional<std::uint16_t>,2> preflight_code{};std::array<bool,2> preflight_unclosed{};
    std::function<void(int)> after_preflight;
    std::array<StillShutterState,2> shutter{StillShutterState::Sent,StillShutterState::Sent};
    std::array<bool,2> shutter_throws{};
    std::vector<std::string> calls,log;
    Clock::time_point origin=Clock::now();
    std::chrono::milliseconds gap{137};
};
VerifiedStillOriginal Original(int i){return VerifiedStillOriginal{true,false,i==0?"CAM-A/original.jpg":"CAM-B/original.jpg",100,std::string(64,i==0?'a':'b'),{}};}
std::string StepTag(const char* step,int i){return std::string(step)+std::to_string(i);}
StillPairSteps MakeSteps(Scripted& s){
    StillPairSteps steps;
    steps.preflight=[&](int i,Clock::time_point){
        s.calls.push_back(StepTag("preflight",i));if(s.preflight_throws[i])throw std::runtime_error("preflight refused");
        VerifiedStillPreflight status{s.preflight_ready[i],!s.preflight_unclosed[i],s.preflight_ready[i]?"":"preflight not ready",s.preflight_out_of_focus[i],s.preflight_kind[i],s.preflight_code[i]};
        if(s.after_preflight)s.after_preflight(i);
        return status;};
    steps.prepare=[&](int i,Clock::time_point){
        s.calls.push_back(StepTag("prepare",i));if(s.prepare_throws[i])throw std::runtime_error("open refused");
        return StillPairPrepared{s.prepare_ready[i],s.prepare_ready[i]?"":"recheck refused",s.prepare_out_of_focus[i]};};
    steps.shutter=[&](int i){
        s.calls.push_back(StepTag("shutter",i));if(s.shutter_throws[i])throw std::runtime_error("shutter threw");
        StillShutterOutcome outcome;outcome.state=s.shutter[i];
        if(outcome.state!=StillShutterState::NotSent)outcome.dispatched_at=s.origin+(i==0?std::chrono::milliseconds(0):s.gap);
        if(outcome.state!=StillShutterState::Sent)outcome.error=outcome.state==StillShutterState::Uncertain?"shutter unconfirmed":"shutter refused";
        return outcome;};
    steps.collect=[&](int i){
        s.calls.push_back(StepTag("collect",i));if(s.collect_throws[i])throw std::runtime_error("collect threw");
        auto original=Original(i);if(!s.collect_ok[i]){original.success=false;original.error="import failed";}return original;};
    steps.rescue=[&](int i){s.calls.push_back(StepTag("rescue",i));};
    steps.close=[&](int i,VerifiedStillOriginal& original){
        s.calls.push_back(StepTag("close",i));if(s.close_throws[i])throw std::runtime_error("close refused");original.closed=true;};
    steps.log=[&](const std::string& line){s.log.push_back(line);};
    return steps;
}
VerifiedStillPair Run(Scripted& s,std::function<bool()> admission=[]{return true;},Clock::time_point deadline=Clock::now()+std::chrono::seconds(10)){
    return CaptureStillPairShutterFirstOnce(MakeSteps(s),admission,deadline);
}
VerifiedStillPair RunOne(Scripted& s,int target,std::function<bool()> admission=[]{return true;},Clock::time_point deadline=Clock::now()+std::chrono::seconds(10)){
    return CaptureStillOneShutterOnce(MakeSteps(s),target,admission,deadline);
}
VerifiedStillPair RunOnePresent(Scripted& s,int target,std::array<bool,2> present,std::function<bool()> admission=[]{return true;},Clock::time_point deadline=Clock::now()+std::chrono::seconds(10)){
    return CaptureStillOneShutterOnce(MakeSteps(s),target,admission,deadline,present);
}
using Calls=std::vector<std::string>;
bool Called(const Scripted& s,const std::string& call){for(const auto& c:s.calls)if(c==call)return true;return false;}
}
int main(){
    int checks=0,failures=0;auto check=[&](bool value,int line=__builtin_LINE()){++checks;if(!value){++failures;std::cerr<<"check failed at line "<<line<<"\n";}};
    // Order: preflight both, open+recheck both, shutter A then B, import A then B,
    // close both. Both shutters precede either import.
    {Scripted s;const auto r=Run(s);
        check(r.complete && r.preflight_complete && r.error.empty() && r.shutter_dispatched[0] && r.shutter_dispatched[1]);
        check(s.calls==Calls{"preflight0","preflight1","prepare0","prepare1","shutter0","shutter1","collect0","collect1","close0","close1"});
        check(r.shutter_gap_ms==137 && s.log==std::vector<std::string>{"pair_shutters shutter_gap_ms=137"});
        check(r.originals[0].path=="CAM-A/original.jpg" && r.originals[1].path=="CAM-B/original.jpg" && r.originals[0].sha256!=r.originals[1].sha256);
        check(r.originals[0].closed && r.originals[1].closed);}
    // Preflight (open, read-only check, Close) refusal stops both bodies before any exposure.
    for(int refused:{0,1})for(int failure:{0,1,2}){
        Scripted s;if(failure==0)s.preflight_ready[refused]=false;if(failure==1)s.preflight_throws[refused]=true;
        if(failure==2){s.preflight_ready[refused]=false;s.preflight_out_of_focus[refused]=true;}
        const auto r=Run(s);
        check(!r.complete && !r.preflight_complete && !r.error.empty() && !r.shutter_dispatched[0] && !r.shutter_dispatched[1]);
        check(s.calls==(refused==0?Calls{"preflight0"}:Calls{"preflight0","preflight1"}));
        check(r.originals[0].path.empty() && r.originals[1].path.empty() && (failure!=2 || r.out_of_focus));
    }
    // A ready check whose Close is unconfirmed is also a refusal: no exposure.
    for(int refused:{0,1}){
        Scripted t;StillPairSteps steps;steps.preflight=[&](int i,Clock::time_point){return VerifiedStillPreflight{true,i!=refused,{},false};};
        steps.prepare=[&](int,Clock::time_point){t.calls.push_back("prepare");return StillPairPrepared{true,{},false};};
        const auto closed=CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(10));
        check(!closed.complete && t.calls.empty() && closed.error.find("readiness/close unconfirmed")!=std::string::npos);}
    // #466: a preflight that throws leaves the notices unread unless the caller can say that nothing consequential was handed to that body.
    for(int thrower:{0,1})for(int mode:{0,1,2}){
        Scripted s;s.preflight_throws[thrower]=true;auto steps=MakeSteps(s);
        std::array<bool,2> sent{mode==1,mode==1};
        if(mode!=0)steps.consequential_command_sent=[&](int i){return mode==1?sent[static_cast<std::size_t>(i)]:false;};
        const auto r=CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(10));
        // mode 0: unknown (unset); mode 1: something was sent; mode 2: nothing was sent.
        check(!r.complete && r.error=="preflight refused" && r.preflight[thrower].holds.notification_read_complete==(mode==2) &&
            r.holds[thrower].notification_read_complete==(mode==2) && r.holds[thrower].shutter_not_sent);
    }
    // #466: the capture core's statement that the acknowledged shutter made no photograph reaches the facts of that body only.
    for(int body:{0,1})for(auto reason:{CaptureNoPhotograph::out_of_focus,CaptureNoPhotograph::no_photograph_notice}){
        Scripted s;auto steps=MakeSteps(s);
        steps.collect=[&](int i){
            VerifiedStillOriginal original=Original(i);
            if(i==body){original.success=false;original.published=false;original.error="no photograph";original.holds.no_photograph=reason;}
            else original.published=true;
            return original;};
        const auto r=CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(10));
        check(!r.complete && r.shutter_dispatched[0] && r.shutter_dispatched[1] && r.holds[body].no_photograph==reason &&
            r.holds[1-body].no_photograph==CaptureNoPhotograph::none && !r.holds[body].original_published_and_verified);
    }
    // A statement on a body whose original was published, or whose shutter was not sent, is dropped.
    {
        Scripted s;auto steps=MakeSteps(s);
        steps.collect=[&](int i){VerifiedStillOriginal original=Original(i);original.published=true;original.holds.no_photograph=CaptureNoPhotograph::out_of_focus;return original;};
        const auto r=CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(10));
        check(r.holds[0].no_photograph==CaptureNoPhotograph::none && r.holds[1].no_photograph==CaptureNoPhotograph::none);
    }
    for(int target:{0,1}){
        // The one-camera engine carries the statement of the target the same way.
        Scripted s;auto steps=MakeSteps(s);
        steps.collect=[&](int i){VerifiedStillOriginal original=Original(i);original.success=false;original.published=false;original.error="no photograph";
            original.holds.no_photograph=CaptureNoPhotograph::no_photograph_notice;return original;};
        const auto r=CaptureStillOneShutterOnce(steps,target,[]{return true;},Clock::now()+std::chrono::seconds(10));
        check(r.shutter_dispatched[target] && r.holds[target].no_photograph==CaptureNoPhotograph::no_photograph_notice &&
            r.holds[1-target].no_photograph==CaptureNoPhotograph::none);
    }
    // #466 (H1, H2): what the preflight reads of a body saw (a completion notice, the first unclassified code) reaches the facts of that body
    // and of no other, from the check or from the recheck, in the pair engine and in the one-camera engine.
    for(int where:{0,1})for(int body:{0,1}){
        const auto reaches=[&](const VerifiedStillPair& r){
            const auto& own=r.holds[body];const auto& other=r.holds[1-body];
            return own.completion_notice_at_preflight && own.unclassified_notice_code==0x4009 &&
                !other.completion_notice_at_preflight && other.unclassified_notice_code==0;
        };
        {Scripted s;auto steps=MakeSteps(s);
         if(where==0){const auto base=steps.preflight;
             steps.preflight=[=](int i,Clock::time_point t){auto status=base(i,t);
                 if(i==body){status.holds.completion_notice_at_preflight=true;status.holds.unclassified_notice_code=0x4009;}return status;};}
         else{const auto base=steps.collect;
             steps.collect=[=](int i){auto original=base(i);
                 if(i==body){original.holds.completion_notice_at_preflight=true;original.holds.unclassified_notice_code=0x4009;}return original;};}
         check(reaches(CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(10))));}
        {Scripted s;auto steps=MakeSteps(s);
         if(where==0){const auto base=steps.preflight;
             steps.preflight=[=](int i,Clock::time_point t){auto status=base(i,t);
                 if(i==body){status.holds.completion_notice_at_preflight=true;status.holds.unclassified_notice_code=0x4009;}return status;};}
         else{const auto base=steps.collect;
             steps.collect=[=](int i){auto original=base(i);
                 if(i==body){original.holds.completion_notice_at_preflight=true;original.holds.unclassified_notice_code=0x4009;}return original;};}
         check(reaches(CaptureStillOneShutterOnce(steps,body,[]{return true;},Clock::now()+std::chrono::seconds(10))));}
    }
    // #430: A refused for the camera's own state with its Close confirmed: B is still checked and
    // closed, so one press reads what both bodies hold. No shutter or exposure recheck either way.
    // #426: LiveViewOff (the check of a capture on a Live session that stays open found Live View off) is such a state too.
    for(auto kind:{StillPreflightKind::Event,StillPreflightKind::LiveViewOn,StillPreflightKind::Quality,StillPreflightKind::Size,StillPreflightKind::NotSettled,StillPreflightKind::NotReady,StillPreflightKind::OutOfFocus,StillPreflightKind::LiveViewOff}){
        Scripted s;s.preflight_ready[0]=false;s.preflight_kind[0]=kind;if(kind==StillPreflightKind::Event)s.preflight_code[0]=0xc102;
        s.preflight_out_of_focus[0]=kind==StillPreflightKind::OutOfFocus;
        const auto r=Run(s);
        check(s.calls==Calls{"preflight0","preflight1"} && !r.complete && !r.preflight_complete && !r.shutter_dispatched[0] && !r.shutter_dispatched[1]);
        check(r.preflight_checked[0] && r.preflight_checked[1] && !r.preflight[0].ready && r.preflight[1].ready && r.preflight[1].closed);
        check(r.error=="CAM-A preflight: preflight not ready" && r.out_of_focus==(kind==StillPreflightKind::OutOfFocus) && !r.preflight[1].out_of_focus);
        check(r.originals[0].path.empty() && r.originals[1].path.empty());
        check(s.log.size()==1 && s.log[0].find("pair_preflight_result a=refused b=ready a_kind=")==0 && s.log[0].find("shutter_commands=0")!=std::string::npos);
    }
    {Scripted s;s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Event;s.preflight_code[0]=0xc102;const auto r=Run(s);
        check(!r.complete && s.log==std::vector<std::string>{"pair_preflight_result a=refused b=ready a_kind=event b_kind=none a_code=0xc102 b_code=none shutter_commands=0"});}
    // #426: the new kind has its own word in the log, is the camera's own state, and moved the value of no kind that was there before
    // (it stands after the last one). Live View on keeps its word; neither is the other.
    {Scripted s;s.preflight_ready[1]=false;s.preflight_kind[1]=StillPreflightKind::LiveViewOff;const auto r=Run(s);
        check(!r.complete && !r.preflight_complete && r.preflight[1].kind==StillPreflightKind::LiveViewOff && !r.shutter_dispatched[0] && !r.shutter_dispatched[1]);
        check(s.calls==Calls{"preflight0","preflight1"} &&
            s.log==std::vector<std::string>{"pair_preflight_result a=ready b=refused a_kind=none b_kind=live_view_off a_code=none b_code=none shutter_commands=0"});}
    check(StillPreflightIsBodyState(StillPreflightKind::LiveViewOff) && StillPreflightIsBodyState(StillPreflightKind::LiveViewOn));
    check(std::string(StillPreflightKindText(StillPreflightKind::LiveViewOff))=="live_view_off" && std::string(StillPreflightKindText(StillPreflightKind::LiveViewOn))=="live_view_on");
    check(static_cast<int>(StillPreflightKind::None)==0 && static_cast<int>(StillPreflightKind::LiveViewOn)==2 &&
        static_cast<int>(StillPreflightKind::DeadlineStop)==12 && static_cast<int>(StillPreflightKind::LiveViewOff)==13);
    for(auto kind:{StillPreflightKind::None,StillPreflightKind::Identity,StillPreflightKind::Transport,StillPreflightKind::Close,StillPreflightKind::DeadlineStop})
        check(!StillPreflightIsBodyState(kind));
    // Both refused: both reasons are in the error and the log, in A then B order.
    {Scripted s;s.preflight_ready={false,false};s.preflight_kind={StillPreflightKind::Event,StillPreflightKind::Event};s.preflight_code={0xc102,0x4005};
        const auto r=Run(s);
        check(s.calls==Calls{"preflight0","preflight1"} && !r.complete && r.preflight_checked[0] && r.preflight_checked[1]);
        check(r.error=="CAM-A preflight: preflight not ready; CAM-B preflight: preflight not ready");
        check(r.preflight[0].event_code==0xc102 && r.preflight[1].event_code==0x4005);
        check(s.log==std::vector<std::string>{"pair_preflight_result a=refused b=refused a_kind=event b_kind=event a_code=0xc102 b_code=0x4005 shutter_commands=0"});}
    // A refused for its own state, B's preflight throws: the pair still stops and names both.
    {Scripted s;s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Event;s.preflight_throws[1]=true;const auto r=Run(s);
        check(s.calls==Calls{"preflight0","preflight1"} && !r.complete && r.error=="CAM-A preflight: preflight not ready; CAM-B preflight: preflight refused");
        check(r.preflight_checked[1] && r.preflight[1].kind==StillPreflightKind::Transport && !r.preflight[1].closed);}
    // A stops for anything but the camera's own state, or its Close is unconfirmed: B is never opened.
    for(auto kind:{StillPreflightKind::None,StillPreflightKind::Identity,StillPreflightKind::Transport,StillPreflightKind::Close,StillPreflightKind::DeadlineStop}){
        Scripted s;s.preflight_ready[0]=false;s.preflight_kind[0]=kind;const auto r=Run(s);
        check(s.calls==Calls{"preflight0"} && !r.complete && !r.preflight_checked[1] && r.error=="CAM-A preflight: preflight not ready");
        check(s.log.size()==1 && s.log[0].find("a=refused b=not_checked")!=std::string::npos);}
    {Scripted s;s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Event;s.preflight_unclosed[0]=true;const auto r=Run(s);
        check(s.calls==Calls{"preflight0"} && !r.preflight_checked[1] && !r.complete);}
    // A stop request or the deadline right after A's refusal: B is not opened, A's refusal is the error.
    {Scripted s;bool active=true;s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Event;s.after_preflight=[&](int i){if(i==0)active=false;};
        const auto r=Run(s,[&]{return active;});
        check(s.calls==Calls{"preflight0"} && !r.complete && !r.preflight_checked[1] && r.error=="CAM-A preflight: preflight not ready");}
    // The deadline leaves a whole second for the pair to start, so a loaded machine does not find it passed at the first check, and
    // A's preflight step then sleeps until just after it: the deadline has always passed when A's refusal is read.
    {Scripted s;s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Event;
        const auto deadline=Clock::now()+std::chrono::seconds(1);
        s.after_preflight=[&](int i){if(i==0)std::this_thread::sleep_until(deadline+std::chrono::milliseconds(20));};
        const auto r=Run(s,[]{return true;},deadline);
        check(s.calls==Calls{"preflight0"} && !r.complete && !r.preflight_checked[1] && r.error=="CAM-A preflight: preflight not ready");}
    // A ready and B refused is what it always was: same call order, same error, plus the new log line.
    {Scripted s;s.preflight_ready[1]=false;s.preflight_kind[1]=StillPreflightKind::Event;s.preflight_code[1]=0x4005;const auto r=Run(s);
        check(s.calls==Calls{"preflight0","preflight1"} && r.error=="CAM-B preflight: preflight not ready" && r.preflight_checked[0] && r.preflight_checked[1]);
        check(s.log==std::vector<std::string>{"pair_preflight_result a=ready b=refused a_kind=none b_kind=event a_code=none b_code=0x4005 shutter_commands=0"});}
    // Operator sentences (#430). Codes in brackets; nothing else from the notice.
    {const auto contains=[](const std::wstring& text,const wchar_t* part){return text.find(part)!=std::wstring::npos;};
        const auto both=[&](StillPreflightKind kind_a,std::uint16_t code_a,StillPreflightKind kind_b,std::uint16_t code_b){
            VerifiedStillPair pair;
            for(int i=0;i<2;++i){pair.preflight_checked[i]=true;pair.preflight[i].closed=true;}
            pair.preflight[0].kind=kind_a;pair.preflight[0].ready=kind_a==StillPreflightKind::None;if(code_a)pair.preflight[0].event_code=code_a;
            pair.preflight[1].kind=kind_b;pair.preflight[1].ready=kind_b==StillPreflightKind::None;if(code_b)pair.preflight[1].event_code=code_b;
            return DescribeStillPairPreflightRefusal(pair);};
        const auto leftover=both(StillPreflightKind::Event,0xc102,StillPreflightKind::Event,0xc102);
        check(contains(leftover,L"撮影前の点検で止めました。A・B どちらもシャッターは切っていません。") &&
            contains(leftover,L"A：前の撮影の『撮影終了』の知らせが本体に残っていました（0xC102）。") && contains(leftover,L"B：前の撮影の『撮影終了』の知らせが本体に残っていました（0xC102）。"));
        check(contains(leftover,L"アプリを閉じて起動し直してください。残っていた知らせは読み取ったので、次は通る見込みです。") && !contains(leftover,L"担当者に知らせてください。"));
        const auto removed=both(StillPreflightKind::None,0,StillPreflightKind::Event,0x4005);
        check(contains(removed,L"A：点検は通りました。") && contains(removed,L"B：本体から『記録先が外れた』という知らせが届いていました（0x4005）。USB の抜き差し後に出ることがあります。"));
        const auto image=both(StillPreflightKind::Event,0xc101,StillPreflightKind::Event,0xc102);
        check(contains(image,L"A：PC に取り込んでいない画像が本体にある、という知らせがありました（0xC101）。") && contains(image,L"この画面を閉じて、担当者に知らせてください。") && !contains(image,L"次は通る見込み"));
        const auto unknown=both(StillPreflightKind::Event,0x4fff,StillPreflightKind::NotSettled,0);
        check(contains(unknown,L"A：想定していない知らせがありました（0x4FFF）。") && contains(unknown,L"B：本体の状態が続けて変わったので止めました。"));
        const auto settings=both(StillPreflightKind::Quality,0,StillPreflightKind::Size,0);
        check(contains(settings,L"A：画質が JPEG Fine になっていません。") && contains(settings,L"B：画像サイズが L になっていません。") && contains(settings,L"本体の設定を直し、アプリを閉じて起動し直してから"));
        const auto live=both(StillPreflightKind::LiveViewOn,0,StillPreflightKind::NotReady,0);
        check(contains(live,L"A：ライブビューが止まり切っていませんでした。") && contains(live,L"B：本体が 10 秒たっても準備中のままでした。") && contains(live,L"次は通る見込みです。") && !contains(live,L"本体の設定を直し"));
        const auto focus=both(StillPreflightKind::OutOfFocus,0,StillPreflightKind::None,0);
        check(contains(focus,L"A：ピントが合っていないと本体が答えました。") && contains(focus,L"アプリを閉じて起動し直し、AF で確かめてから撮影してください。") && !contains(focus,L"担当者に知らせてください。"));
        // A leftover notice and a focus miss share the one sentence (restart, check AF, then shoot).
        const auto notice_focus=both(StillPreflightKind::OutOfFocus,0,StillPreflightKind::Event,0xc102);
        check(contains(notice_focus,L"AF で確かめてから撮影してください。") && !contains(notice_focus,L"担当者に知らせてください。") && contains(notice_focus,L"A：ピントが合っていないと") && contains(notice_focus,L"B：前の撮影"));
        // The next step is the second line, ahead of the per-body lines, so a narrow status row cannot cut it.
        {const auto first_break=leftover.find(L'\n'),second_break=leftover.find(L'\n',first_break+1);
            check(first_break!=std::wstring::npos && second_break!=std::wstring::npos && leftover.substr(first_break+1,second_break-first_break-1).find(L"アプリを閉じて起動し直してください。")==0);}
        // Causes that call for different steps get the one general step, so the row stays within four lines.
        for(const auto& mixed:{both(StillPreflightKind::Event,0xc102,StillPreflightKind::Quality,0),both(StillPreflightKind::Size,0,StillPreflightKind::OutOfFocus,0)}){
            check(contains(mixed,L"この画面を閉じて、担当者に知らせてください。") && !contains(mixed,L"次は通る見込み") && !contains(mixed,L"本体の設定を直し、") && !contains(mixed,L"AF で確かめて"));
            check(contains(mixed,L"A：") && contains(mixed,L"B："));}
        // B not checked because A's connection could not be confirmed: said so, and escalated.
        VerifiedStillPair partial;partial.preflight_checked[0]=true;partial.preflight[0].kind=StillPreflightKind::Close;
        const auto skipped=DescribeStillPairPreflightRefusal(partial);
        check(contains(skipped,L"A：点検の後の接続の終了を確かめられませんでした。") && contains(skipped,L"B：点検していません（A の接続を確かめられなかったため）。") && contains(skipped,L"この画面を閉じて、担当者に知らせてください。"));
        // Not a preflight stop: no text, so the screen keeps its earlier sentence.
        VerifiedStillPair done;done.preflight_complete=true;done.preflight_checked={true,true};
        check(DescribeStillPairPreflightRefusal(done).empty() && DescribeStillPairPreflightRefusal(VerifiedStillPair{}).empty());
        VerifiedStillPair exposed;exposed.preflight_checked[0]=true;exposed.preflight[0].kind=StillPreflightKind::Event;exposed.shutter_dispatched[0]=true;
        check(DescribeStillPairPreflightRefusal(exposed).empty());
        // Late image notices (a body that read 0xC101 while waiting for its completion).
        VerifiedStillPair late;late.originals[1].late_object_event=true;
        const auto late_text=DescribeStillPairLateObjects(late);
        check(contains(late_text,L"B：撮影は完了できませんでしたが、本体に取り込んでいない画像が残っているかもしれません。") && !contains(late_text,L"A：") && contains(late_text,L"担当者に知らせてください。"));
        check(DescribeStillPairLateObjects(VerifiedStillPair{}).empty());
        const auto single_late=DescribeStillSingleLateObject();
        check(contains(single_late,L"本体に取り込んでいない画像が残っているかもしれません。") && contains(single_late,L"担当者に知らせてください。") && !contains(single_late,L"A：") && !contains(single_late,L"B："));}
    // Exposure recheck refusal: no shutter for either body; every opened body closes.
    for(int refused:{0,1})for(int failure:{0,1,2}){
        Scripted s;if(failure==0)s.prepare_ready[refused]=false;if(failure==1)s.prepare_throws[refused]=true;
        if(failure==2){s.prepare_ready[refused]=false;s.prepare_out_of_focus[refused]=true;}
        const auto r=Run(s);
        check(!r.complete && r.preflight_complete && !r.shutter_dispatched[0] && !r.shutter_dispatched[1] && !r.shutter_gap_ms && (failure!=2 || r.out_of_focus));
        check(!Called(s,"shutter0") && !Called(s,"shutter1") && !Called(s,"collect0") && !Called(s,"collect1"));
        check(Called(s,"close0") && Called(s,"close1")==(refused==1));
        check(!Called(s,"prepare1") || refused==1);}
    // A's shutter does not complete: B is never exposed, nothing is imported, and
    // an uncertain A (sent but unconfirmed, or thrown) gets one private-partial rescue.
    for(int mode:{0,1,2}){
        Scripted s;if(mode==0)s.shutter[0]=StillShutterState::NotSent;if(mode==1)s.shutter[0]=StillShutterState::Uncertain;if(mode==2)s.shutter_throws[0]=true;
        const auto r=Run(s);
        check(!r.complete && !Called(s,"shutter1") && !Called(s,"collect0") && !Called(s,"collect1") && !r.shutter_gap_ms);
        check(Called(s,"rescue0")==(mode!=0) && !Called(s,"rescue1") && Called(s,"close0") && Called(s,"close1"));
        check(r.shutter_dispatched[0]==(mode!=0) && !r.shutter_dispatched[1] && !r.originals[0].success && !r.originals[1].success && !r.originals[0].error.empty());}
    // B's shutter does not complete: A's original is kept, B is rescued only if its
    // shutter may have exposed, and no shutter is sent twice.
    for(int mode:{0,1,2}){
        Scripted s;if(mode==0)s.shutter[1]=StillShutterState::NotSent;if(mode==1)s.shutter[1]=StillShutterState::Uncertain;if(mode==2)s.shutter_throws[1]=true;
        const auto r=Run(s);
        check(!r.complete && r.originals[0].success && r.originals[0].closed && !r.originals[1].success && !Called(s,"collect1"));
        check(Called(s,"collect0") && Called(s,"rescue1")==(mode!=0) && !Called(s,"rescue0") && Called(s,"close0") && Called(s,"close1"));
        check(r.shutter_dispatched[1]==(mode!=0) && r.shutter_gap_ms.has_value()==(mode==1) && !r.error.empty());
        int shutters=0;for(const auto& c:s.calls)shutters+=c.rfind("shutter",0)==0;check(shutters==2);
        check(s.calls.back()=="close1" && s.log.size()==1);}
    // Import failure of either body: B has been exposed before A is read, so B is
    // still imported once; the pair fails with the first failing body's error and
    // the other body's saved original is kept.
    for(int failed_camera:{0,1})for(int failure:{0,1}){
        Scripted s;if(failure==0)s.collect_ok[failed_camera]=false;else s.collect_throws[failed_camera]=true;
        const auto r=Run(s);
        check(!r.complete && !r.error.empty() && Called(s,"collect0") && Called(s,"collect1") && Called(s,"close0") && Called(s,"close1"));
        check(!r.originals[failed_camera].success && r.originals[1-failed_camera].success && r.originals[1-failed_camera].path==Original(1-failed_camera).path);
        check(!Called(s,"rescue0") && !Called(s,"rescue1"));}
    // OutOfFocus reported by an import is carried to the result.
    {Scripted s;StillPairSteps steps;steps.preflight=[](int,Clock::time_point){return VerifiedStillPreflight{true,true,{},false};};
        steps.prepare=[](int,Clock::time_point){return StillPairPrepared{true,{},false};};
        steps.shutter=[](int){StillShutterOutcome o;o.state=StillShutterState::Sent;o.dispatched_at=Clock::now();return o;};
        steps.collect=[](int i){auto o=Original(i);if(i==0){o.success=false;o.out_of_focus=true;o.error="OutOfFocus";}return o;};
        steps.rescue=[](int){};steps.close=[](int,VerifiedStillOriginal& o){o.closed=true;};
        const auto r=CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(10));
        check(!r.complete && r.out_of_focus && r.error=="OutOfFocus" && r.originals[1].success);}
    // Invalid or unclosed originals never complete a pair.
    for(int mutation:{0,1,2,3,4})for(int camera:{0,1}){
        StillPairSteps steps;steps.preflight=[](int,Clock::time_point){return VerifiedStillPreflight{true,true,{},false};};
        steps.prepare=[](int,Clock::time_point){return StillPairPrepared{true,{},false};};
        steps.shutter=[](int){StillShutterOutcome o;o.state=StillShutterState::Sent;o.dispatched_at=Clock::now();return o;};
        steps.collect=[&](int i){auto o=Original(i);if(i==camera){if(mutation==0)o.success=false;if(mutation==2)o.sha256="";if(mutation==3)o.bytes=0;if(mutation==4)o.sha256=std::string(64,'Z');}return o;};
        steps.rescue=[](int){};steps.close=[&](int i,VerifiedStillOriginal& o){o.closed=!(mutation==1 && i==camera);};
        const auto r=CaptureStillPairShutterFirstOnce(steps,[]{return true;},Clock::now()+std::chrono::seconds(10));
        check(!r.complete && !r.error.empty());}
    // A close that throws fails that body; the other body still closes.
    for(int camera:{0,1}){Scripted s;s.close_throws[camera]=true;const auto r=Run(s);
        check(!r.complete && Called(s,"close0") && Called(s,"close1") && !r.originals[camera].success && r.originals[camera].error.find("session close failed")!=std::string::npos && r.originals[1-camera].success);}
    // Deadline or stop before the start: nothing is called.
    {Scripted s;const auto r=Run(s,[]{return true;},Clock::now()-std::chrono::seconds(1));check(!r.complete && s.calls.empty());}
    {Scripted s;const auto r=Run(s,[]{return false;});check(!r.complete && s.calls.empty());}
    // Admission revoked at each point: before any shutter nothing is exposed and
    // everything opened closes; after A's shutter B is not exposed but A is imported;
    // after both shutters both are imported but the pair is not complete.
    for(int revoked_after:{0,1,2,3,4}){
        Scripted s;bool active=true;StillPairSteps steps;
        steps.preflight=[&](int i,Clock::time_point){s.calls.push_back("preflight"+std::to_string(i));if(revoked_after==i)active=false;return VerifiedStillPreflight{true,true,{},false};};
        steps.prepare=[&](int i,Clock::time_point){s.calls.push_back("prepare"+std::to_string(i));if(revoked_after==2+i)active=false;return StillPairPrepared{true,{},false};};
        steps.shutter=[&](int i){s.calls.push_back("shutter"+std::to_string(i));if(i==0 && revoked_after==4)active=false;StillShutterOutcome o;o.state=StillShutterState::Sent;o.dispatched_at=Clock::now();return o;};
        steps.collect=[&](int i){s.calls.push_back("collect"+std::to_string(i));return Original(i);};
        steps.rescue=[](int){};steps.close=[&](int i,VerifiedStillOriginal& o){s.calls.push_back("close"+std::to_string(i));o.closed=true;};
        const auto r=CaptureStillPairShutterFirstOnce(steps,[&]{return active;},Clock::now()+std::chrono::seconds(10));
        check(!r.complete);
        if(revoked_after<=3){check(!Called(s,"shutter0") && !Called(s,"shutter1"));}
        if(revoked_after==4){check(Called(s,"shutter0") && !Called(s,"shutter1") && Called(s,"collect0") && !Called(s,"collect1"));}
        // Only bodies that were opened are closed; B is never opened if admission
        // ended before its turn.
        check(Called(s,"close0")==Called(s,"prepare0") && Called(s,"close1")==Called(s,"prepare1"));
        if(revoked_after==1)check(!Called(s,"prepare0"));
        if(revoked_after==2)check(Called(s,"prepare0") && !Called(s,"prepare1"));
        if(revoked_after>=3)check(Called(s,"prepare0") && Called(s,"prepare1"));}
    {Scripted s;bool active=true;StillPairSteps steps;
        steps.preflight=[](int,Clock::time_point){return VerifiedStillPreflight{true,true,{},false};};
        steps.prepare=[](int,Clock::time_point){return StillPairPrepared{true,{},false};};
        steps.shutter=[&](int i){if(i==1)active=false;StillShutterOutcome o;o.state=StillShutterState::Sent;o.dispatched_at=Clock::now();return o;};
        steps.collect=[&](int i){s.calls.push_back("collect"+std::to_string(i));return Original(i);};
        steps.rescue=[](int){};steps.close=[](int,VerifiedStillOriginal& o){o.closed=true;};
        const auto r=CaptureStillPairShutterFirstOnce(steps,[&]{return active;},Clock::now()+std::chrono::seconds(10));
        check(!r.complete && r.error=="pair completed after deadline/admission" && s.calls==Calls{"collect0","collect1"} && r.originals[0].success && r.originals[1].success);}
    // One camera (#351): CaptureStillOneShutterOnce exposes only the target. Both bodies get the read-only preflight in the pair's order;
    // the other body is then neither opened, exposed, imported nor closed. The result is not a pair's: `complete` and `published` say a
    // pair and stay false whatever happens; the target is read with StillOneShutterTargetCaptured and from `originals[target]`.
    {const auto alias=[](int i){return i==0?"CAM-A":"CAM-B";};
        const auto other_untouched=[](const Scripted& s,int other){const auto n=std::to_string(other);
            return !Called(s,"prepare"+n) && !Called(s,"shutter"+n) && !Called(s,"collect"+n) && !Called(s,"rescue"+n) && !Called(s,"close"+n);};
        const auto count_shutters=[](const Scripted& s){int n=0;for(const auto& c:s.calls)n+=c.rfind("shutter",0)==0;return n;};
        // T1: whichever body is the target, both are preflighted, only the target is opened, shot, imported and closed, and the other
        // body's facts say its shutter was not sent.
        for(int target:{0,1}){
            const int other=1-target;
            Scripted s;const auto r=RunOne(s,target);
            check(StillOneShutterTargetCaptured(r,target) && !StillOneShutterTargetCaptured(r,other) && !r.complete && !r.published && r.preflight_complete && r.error.empty() && r.shutter_dispatched[target] && !r.shutter_dispatched[other] && !r.shutter_gap_ms);
            check(s.calls==(target==0?Calls{"preflight0","preflight1","prepare0","shutter0","collect0","close0"}:Calls{"preflight0","preflight1","prepare1","shutter1","collect1","close1"}));
            check(r.originals[target].success && r.originals[target].closed && r.originals[target].path==Original(target).path);
            check(r.originals[other].path.empty() && !r.originals[other].success && !r.originals[other].closed && r.originals[other].error.empty());
            check(r.holds[other].alias==alias(other) && r.holds[target].alias==alias(target) && r.holds[other].shutter_not_sent && !r.holds[target].shutter_not_sent);
            check(r.holds[other].notification_read_complete && !r.holds[other].original_published_and_verified && !r.holds[other].shutter_uncertain && !r.holds[other].card_image);
            check(s.log==std::vector<std::string>{std::string("one_shutter target=")+alias(target)+" dispatched=1"});
            check(count_shutters(s)==1 && other_untouched(s,other));
            // Whatever the other body's later steps would do, they are never called.
            Scripted broken;broken.prepare_ready[other]=false;broken.prepare_throws[other]=true;broken.collect_ok[other]=false;broken.collect_throws[other]=true;
            broken.close_throws[other]=true;broken.shutter[other]=StillShutterState::Uncertain;broken.shutter_throws[other]=true;
            const auto b=RunOne(broken,target);
            check(StillOneShutterTargetCaptured(b,target) && !b.complete && !b.published && b.error.empty() && other_untouched(broken,other) && count_shutters(broken)==1 && b.originals[target].path==Original(target).path);
            // What the other body's preflight read is carried into its facts.
            Scripted carried;auto steps=MakeSteps(carried);const auto preflight=steps.preflight;
            steps.preflight=[=](int i,Clock::time_point end){auto status=preflight(i,end);if(i==other){status.holds.card_image=true;status.holds.object_at_preflight=true;}return status;};
            const auto c=CaptureStillOneShutterOnce(steps,target,[]{return true;},Clock::now()+std::chrono::seconds(10));
            check(StillOneShutterTargetCaptured(c,target) && !c.complete && !c.published && c.holds[other].card_image && c.holds[other].object_at_preflight && c.holds[other].shutter_not_sent && !c.holds[target].card_image);
            // A published original is the target's: its `published` and its fact are true and the other body's stay false, and the result's
            // own `published` (a pair's: both originals) stays false. The other body's original is empty and was never closed.
            Scripted published;auto publishing=MakeSteps(published);
            publishing.collect=[&](int i){published.calls.push_back(StepTag("collect",i));auto o=Original(i);o.published=true;return o;};
            const auto p=CaptureStillOneShutterOnce(publishing,target,[]{return true;},Clock::now()+std::chrono::seconds(10));
            check(StillOneShutterTargetCaptured(p,target) && !p.complete && !p.published && p.originals[target].published && p.holds[target].original_published_and_verified);
            check(!p.originals[other].published && !p.holds[other].original_published_and_verified && p.originals[other].path.empty() && !p.originals[other].success &&
                !p.originals[other].closed && !p.preflight[other].holds.card_image && p.preflight[other].closed);
        }
        for(int bad:{-1,2,7}){
            Scripted s;const auto r=RunOne(s,bad);
            check(!StillOneShutterTargetCaptured(r,bad) && !r.complete && s.calls.empty() && !r.shutter_dispatched[0] && !r.shutter_dispatched[1] && r.holds[0].shutter_not_sent && r.holds[1].shutter_not_sent && !r.error.empty() && !r.published);
        }
        for(int target:{0,1}){
            {Scripted s;const auto r=RunOne(s,target,[]{return true;},Clock::now()-std::chrono::seconds(1));
                check(!StillOneShutterTargetCaptured(r,target) && !r.complete && s.calls.empty() && r.error=="one-camera preflight deadline/admission");}
            {Scripted s;const auto r=RunOne(s,target,[]{return false;});
                check(!StillOneShutterTargetCaptured(r,target) && !r.complete && s.calls.empty() && r.error=="one-camera preflight deadline/admission");}
        }
        // T2: a refusal of either body's preflight, by the camera's own state, stops the transaction with no shutter. Both bodies are
        // read first (#430), whichever one is the target.
        for(int target:{0,1})for(int refused:{0,1}){
            Scripted s;s.preflight_ready[refused]=false;s.preflight_kind[refused]=StillPreflightKind::Event;s.preflight_code[refused]=0xc102;
            const auto r=RunOne(s,target);
            check(s.calls==Calls{"preflight0","preflight1"} && !StillOneShutterTargetCaptured(r,target) && !r.complete && !r.preflight_complete && r.preflight_checked[0] && r.preflight_checked[1]);
            check(r.error==std::string(alias(refused))+" preflight: preflight not ready" && !r.shutter_dispatched[0] && !r.shutter_dispatched[1] && !r.shutter_gap_ms);
            check(!Called(s,"prepare0") && !Called(s,"prepare1") && !Called(s,"shutter0") && !Called(s,"shutter1") && !Called(s,"collect0") && !Called(s,"collect1") &&
                !Called(s,"close0") && !Called(s,"close1"));
            check(r.holds[0].shutter_not_sent && r.holds[1].shutter_not_sent && r.originals[0].path.empty() && r.originals[1].path.empty());
            check(s.log.size()==1 && s.log[0].find(std::string("pair_preflight_result ")+(refused==0?"a=refused b=ready":"a=ready b=refused"))==0 &&
                s.log[0].find("shutter_commands=0")!=std::string::npos);
        }
        // A stop that is not the camera's own state leaves the second body unopened; a preflight that throws is a transport stop.
        for(int target:{0,1})for(auto kind:{StillPreflightKind::Identity,StillPreflightKind::Transport,StillPreflightKind::Close,StillPreflightKind::DeadlineStop}){
            Scripted s;s.preflight_ready[0]=false;s.preflight_kind[0]=kind;const auto r=RunOne(s,target);
            check(s.calls==Calls{"preflight0"} && !StillOneShutterTargetCaptured(r,target) && !r.complete && !r.preflight_checked[1] && r.error=="CAM-A preflight: preflight not ready");
            check(s.log.size()==1 && s.log[0].find("a=refused b=not_checked")!=std::string::npos && count_shutters(s)==0);
        }
        // As in the pair's transaction, a preflight that throws as the first refusal ends it before the body is marked as checked.
        for(int target:{0,1})for(int thrower:{0,1}){
            Scripted s;s.preflight_throws[thrower]=true;const auto r=RunOne(s,target);
            check(!StillOneShutterTargetCaptured(r,target) && !r.complete && r.error=="preflight refused" && !r.preflight_checked[thrower] && r.preflight[thrower].kind==StillPreflightKind::Transport && !r.holds[thrower].notification_read_complete);
            check(s.calls==(thrower==0?Calls{"preflight0"}:Calls{"preflight0","preflight1"}) && !Called(s,"prepare0") && !Called(s,"prepare1") && count_shutters(s)==0);
        }
        // The preflight of the one-camera transaction reads, stops, logs and reports exactly as the pair's does, except where the other
        // body's refusal is one that the one-camera capture sets aside (#458): those cases are checked below and skipped here.
        {const auto set_aside=[](const Scripted& s,int other){
                VerifiedStillPreflight status{s.preflight_ready[other],!s.preflight_unclosed[other],{},false,s.preflight_kind[other],s.preflight_code[other]};
                return !s.preflight_throws[other] && StillOneCameraOtherMayStay(status);};
            const std::vector<std::function<void(Scripted&)>> scenarios{
            [](Scripted& s){s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Event;s.preflight_code[0]=0xc102;},
            [](Scripted& s){s.preflight_ready[1]=false;s.preflight_kind[1]=StillPreflightKind::Event;s.preflight_code[1]=0x4005;},
            [](Scripted& s){s.preflight_ready={false,false};s.preflight_kind={StillPreflightKind::Event,StillPreflightKind::Quality};s.preflight_code[0]=0xc102;},
            [](Scripted& s){s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Identity;},
            [](Scripted& s){s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Event;s.preflight_unclosed[0]=true;},
            [](Scripted& s){s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::Event;s.preflight_throws[1]=true;},
            [](Scripted& s){s.preflight_throws[0]=true;},
            [](Scripted& s){s.preflight_ready[0]=false;s.preflight_kind[0]=StillPreflightKind::OutOfFocus;s.preflight_out_of_focus[0]=true;}};
            for(const auto& scenario:scenarios)for(int target:{0,1}){
                Scripted base;scenario(base);
                if(set_aside(base,1-target))continue;
                auto pair_script=base;auto one_script=base;
                const auto p=Run(pair_script);const auto o=RunOne(one_script,target);
                check(!p.complete && !o.complete && !StillOneShutterTargetCaptured(o,target) && !o.published && pair_script.calls==one_script.calls && pair_script.log==one_script.log);
                check(p.error==o.error && p.out_of_focus==o.out_of_focus && p.preflight_complete==o.preflight_complete && p.preflight_checked==o.preflight_checked);
                for(int i=0;i<2;++i)
                    check(p.preflight[i].kind==o.preflight[i].kind && p.preflight[i].event_code==o.preflight[i].event_code &&
                        p.holds[i].shutter_not_sent==o.holds[i].shutter_not_sent && p.holds[i].notification_read_complete==o.holds[i].notification_read_complete);
            }
        }
        // #458 OneCameraOtherBodyStateDoesNotStop: a state of the other body alone (not ready, out of focus, live view on, quality, size,
        // recording media), read with its Close confirmed, its notices read to the end and no image at the preflight, does not stop the
        // one-camera capture. The other body's preflight is still called once; it gets no prepare, shutter, collect, rescue or close.
        // #426: live view off (the other body of a capture on Live sessions that stay open) joins these states.
        const auto preflight_calls=[](const Scripted& s,int i){int n=0;for(const auto& c:s.calls)n+=c==StepTag("preflight",i);return n;};
        for(int target:{0,1})for(auto kind:{StillPreflightKind::NotReady,StillPreflightKind::OutOfFocus,StillPreflightKind::LiveViewOn,
                StillPreflightKind::LiveViewOff,StillPreflightKind::Quality,StillPreflightKind::Size,StillPreflightKind::RecordingMedia}){
            const int other=1-target;const auto t=std::to_string(target);Scripted s;
            s.preflight_ready[other]=false;s.preflight_kind[other]=kind;s.preflight_out_of_focus[other]=kind==StillPreflightKind::OutOfFocus;
            const auto r=RunOne(s,target);
            check(StillOneShutterTargetCaptured(r,target) && r.error.empty() && r.preflight_complete && !r.complete && !r.published && !r.out_of_focus);
            check(s.calls==Calls{"preflight0","preflight1","prepare"+t,"shutter"+t,"collect"+t,"close"+t} && count_shutters(s)==1 && other_untouched(s,other));
            check(preflight_calls(s,0)==1 && preflight_calls(s,1)==1 && r.preflight_checked[0] && r.preflight_checked[1]);
            check(r.preflight_tolerated[other] && !r.preflight_tolerated[target] && r.preflight[other].kind==kind && !r.preflight[other].ready);
            check(r.shutter_dispatched[target] && !r.shutter_dispatched[other] && r.holds[other].shutter_not_sent && r.holds[other].notification_read_complete);
            check(s.log==std::vector<std::string>{std::string("one_camera_other_tolerated body=")+alias(other)+" kind="+StillPreflightKindText(kind),
                std::string("one_shutter target=")+alias(target)+" dispatched=1"});
            // The pair never sets a refusal aside: the same body state stops it with no shutter.
            Scripted pair_script;pair_script.preflight_ready[other]=false;pair_script.preflight_kind[other]=kind;
            const auto p=Run(pair_script);
            check(!p.complete && !p.preflight_complete && !p.shutter_dispatched[0] && !p.shutter_dispatched[1] && !p.preflight_tolerated[0] && !p.preflight_tolerated[1]);
        }
        // #458 OneCameraOtherBodyNoticeStillStops: the other body's notices, an unsettled body, identity, transport, Close, the deadline or a
        // stop, a preflight that throws, and a set-aside kind whose Close was not confirmed, whose notices were not read to the end or that
        // reported an image at the preflight or on the card, still stop the one-camera capture with no shutter.
        for(int target:{0,1}){
            const int other=1-target;
            const auto run_with=[&](Scripted& s,const std::function<void(VerifiedStillPreflight&)>& change){
                auto steps=MakeSteps(s);const auto preflight=steps.preflight;
                steps.preflight=[=](int i,Clock::time_point end){auto status=preflight(i,end);if(i==other)change(status);return status;};
                return CaptureStillOneShutterOnce(steps,target,[]{return true;},Clock::now()+std::chrono::seconds(10));};
            const auto stopped=[&](const Scripted& s,const VerifiedStillPair& r){
                return !StillOneShutterTargetCaptured(r,target) && !r.preflight_complete && !r.error.empty() && count_shutters(s)==0 &&
                    !Called(s,"prepare0") && !Called(s,"prepare1") && !r.shutter_dispatched[0] && !r.shutter_dispatched[1] &&
                    !r.preflight_tolerated[0] && !r.preflight_tolerated[1] && preflight_calls(s,other)==1;};
            for(auto kind:{StillPreflightKind::Event,StillPreflightKind::NotSettled,StillPreflightKind::Identity,StillPreflightKind::Transport,
                    StillPreflightKind::Close,StillPreflightKind::DeadlineStop}){
                Scripted s;s.preflight_ready[other]=false;s.preflight_kind[other]=kind;
                if(kind==StillPreflightKind::Event)s.preflight_code[other]=0xc101;
                const auto r=RunOne(s,target);
                check(stopped(s,r));
            }
            {Scripted s;s.preflight_throws[other]=true;const auto r=RunOne(s,target);check(stopped(s,r));}
            {Scripted s;s.preflight_ready[other]=false;s.preflight_kind[other]=StillPreflightKind::OutOfFocus;s.preflight_unclosed[other]=true;
                const auto r=RunOne(s,target);check(stopped(s,r));}
            // #426: live view off of the other body is set aside under the same conditions only: an unconfirmed Close still stops.
            {Scripted s;s.preflight_ready[other]=false;s.preflight_kind[other]=StillPreflightKind::LiveViewOff;s.preflight_unclosed[other]=true;
                const auto r=RunOne(s,target);check(stopped(s,r));}
            // The target's own live view off stops the capture: only the other body's is set aside.
            {Scripted s;s.preflight_ready[target]=false;s.preflight_kind[target]=StillPreflightKind::LiveViewOff;
                const auto r=RunOne(s,target);check(!StillOneShutterTargetCaptured(r,target) && count_shutters(s)==0 && !r.preflight_tolerated[target] && !r.preflight_complete);}
            for(int hold:{0,1,2}){
                Scripted s;s.preflight_ready[other]=false;s.preflight_kind[other]=StillPreflightKind::Quality;
                const auto r=run_with(s,[hold](VerifiedStillPreflight& status){
                    if(hold==0)status.holds.notification_read_complete=false;
                    if(hold==1)status.holds.object_at_preflight=true;
                    if(hold==2)status.holds.card_image=true;});
                check(stopped(s,r));
            }
            // The target's own state still stops the capture.
            {Scripted s;s.preflight_ready[target]=false;s.preflight_kind[target]=StillPreflightKind::OutOfFocus;s.preflight_out_of_focus[target]=true;
                const auto r=RunOne(s,target);check(!StillOneShutterTargetCaptured(r,target) && count_shutters(s)==0 && r.out_of_focus && !r.preflight_tolerated[target]);}
        }
        // The exposure recheck of the target refuses: no shutter, the target closes, the other body is untouched.
        for(int target:{0,1})for(int failure:{0,1,2}){
            const int other=1-target;Scripted s;
            if(failure==0)s.prepare_ready[target]=false;
            if(failure==1)s.prepare_throws[target]=true;
            if(failure==2){s.prepare_ready[target]=false;s.prepare_out_of_focus[target]=true;}
            const auto r=RunOne(s,target);
            check(!StillOneShutterTargetCaptured(r,target) && !r.complete && r.preflight_complete && !r.shutter_dispatched[0] && !r.shutter_dispatched[1] && count_shutters(s)==0 && !Called(s,"collect"+std::to_string(target)));
            check(Called(s,"close"+std::to_string(target)) && other_untouched(s,other) && (failure!=2 || r.out_of_focus));
            check(r.error==std::string(alias(target))+" exposure preflight: "+(failure==1?"open refused":"recheck refused"));
        }
        // T3: a shutter that does not complete is never resent. An uncertain one is rescued as a private partial and never imported.
        for(int target:{0,1})for(int mode:{0,1,2}){
            const int other=1-target;const auto t=std::to_string(target);Scripted s;
            if(mode==0)s.shutter[target]=StillShutterState::NotSent;
            if(mode==1)s.shutter[target]=StillShutterState::Uncertain;
            if(mode==2)s.shutter_throws[target]=true;
            const auto r=RunOne(s,target);
            check(!StillOneShutterTargetCaptured(r,target) && !r.complete && r.preflight_complete && !Called(s,"collect"+t) && !r.error.empty() && !r.originals[target].success && !r.shutter_gap_ms);
            check(Called(s,"rescue"+t)==(mode!=0) && Called(s,"close"+t) && other_untouched(s,other) && count_shutters(s)==1);
            check(r.shutter_dispatched[target]==(mode!=0) && !r.shutter_dispatched[other] && r.holds[target].shutter_not_sent==(mode==0) && r.holds[target].shutter_uncertain==(mode!=0));
            check(!r.holds[other].shutter_uncertain && r.holds[other].shutter_not_sent);
        }
        // The target's import fails or throws: it is attempted once, the session closes, nothing is rescued or resent.
        for(int target:{0,1})for(int failure:{0,1}){
            const int other=1-target;const auto t=std::to_string(target);Scripted s;
            if(failure==0)s.collect_ok[target]=false;else s.collect_throws[target]=true;
            const auto r=RunOne(s,target);
            check(!StillOneShutterTargetCaptured(r,target) && !r.complete && Called(s,"collect"+t) && Called(s,"close"+t) && !Called(s,"rescue"+t) && other_untouched(s,other) && count_shutters(s)==1);
            check(r.error==(failure==0?"import failed":"collect threw") && r.shutter_dispatched[target] && !r.originals[target].success && r.holds[target].notification_read_complete==(failure==0));
        }
        for(int target:{0,1}){
            Scripted s;s.close_throws[target]=true;const auto r=RunOne(s,target);
            check(!StillOneShutterTargetCaptured(r,target) && !r.complete && !r.originals[target].success && !r.originals[target].closed && r.originals[target].error.find("session close failed")!=std::string::npos);
        }
        for(int mutation:{0,1,2,3,4})for(int target:{0,1}){
            Scripted s;auto steps=MakeSteps(s);
            steps.collect=[&](int i){auto o=Original(i);if(mutation==0)o.success=false;if(mutation==2)o.sha256="";if(mutation==3)o.bytes=0;if(mutation==4)o.sha256=std::string(64,'Z');return o;};
            steps.close=[&](int,VerifiedStillOriginal& o){o.closed=mutation!=1;};
            const auto r=CaptureStillOneShutterOnce(steps,target,[]{return true;},Clock::now()+std::chrono::seconds(10));
            check(!StillOneShutterTargetCaptured(r,target) && !r.complete && !r.error.empty());
        }
        {Scripted s;auto steps=MakeSteps(s);
            steps.collect=[](int i){auto o=Original(i);o.success=false;o.out_of_focus=true;o.error="OutOfFocus";return o;};
            const auto r=CaptureStillOneShutterOnce(steps,0,[]{return true;},Clock::now()+std::chrono::seconds(10));
            check(!StillOneShutterTargetCaptured(r,0) && !r.complete && r.out_of_focus && r.error=="OutOfFocus");}
        // T3: a stop request or the deadline. Before the shutter nothing is exposed and the opened target closes; a dispatched shutter is
        // still imported, but the transaction is not complete.
        for(int target:{0,1})for(int revoked_at:{0,1,2,3}){
            const int other=1-target;const auto t=std::to_string(target);Scripted s;bool active=true;
            s.after_preflight=[&](int i){if(revoked_at==i)active=false;};
            auto steps=MakeSteps(s);const auto prepare=steps.prepare;const auto shutter=steps.shutter;
            steps.prepare=[&,prepare](int i,Clock::time_point end){const auto prepared=prepare(i,end);if(revoked_at==2)active=false;return prepared;};
            steps.shutter=[&,shutter](int i){const auto outcome=shutter(i);if(revoked_at==3)active=false;return outcome;};
            const auto r=CaptureStillOneShutterOnce(steps,target,[&]{return active;},Clock::now()+std::chrono::seconds(10));
            check(!StillOneShutterTargetCaptured(r,target) && !r.complete && Called(s,"close"+t)==Called(s,"prepare"+t) && other_untouched(s,other));
            if(revoked_at<=2)check(count_shutters(s)==0 && !r.shutter_dispatched[target]);
            if(revoked_at==0)check(!Called(s,"preflight1") && r.error=="one-camera preflight deadline/admission");
            if(revoked_at==1)check(Called(s,"preflight1") && !Called(s,"prepare"+t) && r.error=="one-camera shutter deadline/admission");
            if(revoked_at==2)check(Called(s,"prepare"+t) && r.error=="one-camera shutter deadline/admission");
            if(revoked_at==3)check(count_shutters(s)==1 && Called(s,"collect"+t) && r.originals[target].success && r.error=="one-camera completed after deadline/admission");
        }
        // #460 OneCameraAbsentBody: a body that Live View did not find (`present` false) and that is not the target is not opened at all. Its
        // preflight is not called, it is marked unchecked, and its facts are those of a body that was never opened. Whatever the script says
        // for that body is never consulted, so an absence is never read from a refusal: it comes only from `present`.
        for(int target:{0,1}){
            const int other=1-target;const auto t=std::to_string(target);const auto o=std::to_string(other);
            std::array<bool,2> present{true,true};present[other]=false;
            Scripted s;const auto r=RunOnePresent(s,target,present);
            check(StillOneShutterTargetCaptured(r,target) && r.error.empty() && r.preflight_complete && !r.complete && !r.published);
            check(s.calls==Calls{"preflight"+t,"prepare"+t,"shutter"+t,"collect"+t,"close"+t} && count_shutters(s)==1 && other_untouched(s,other) && !Called(s,"preflight"+o));
            check(r.preflight_checked[target] && !r.preflight_checked[other] && !r.preflight_tolerated[other] && !r.recheck_refused[other]);
            check(r.originals[other].path.empty() && !r.originals[other].success && !r.originals[other].closed && r.originals[other].error.empty());
            check(r.holds[other].alias==alias(other) && r.holds[other].shutter_not_sent && r.holds[other].notification_read_complete && !r.holds[other].original_published_and_verified &&
                !r.holds[other].shutter_uncertain && !r.holds[other].authorized_import_incomplete && !r.holds[other].object_after_failure &&
                !r.holds[other].additional_unattributed_object && !r.holds[other].object_at_preflight && !r.holds[other].card_image);
            check(!r.shutter_dispatched[other] && r.shutter_dispatched[target] && !r.shutter_gap_ms);
            check(s.log==std::vector<std::string>{std::string("one_camera_other_absent body=")+alias(other),std::string("one_shutter target=")+alias(target)+" dispatched=1"});
            // What the absent body's script says is never read: a refusal, a throw, a notice, an image on its card.
            Scripted loud;loud.preflight_ready[other]=false;loud.preflight_kind[other]=StillPreflightKind::Event;loud.preflight_code[other]=0xc102;loud.preflight_throws[other]=true;
            loud.prepare_throws[other]=true;loud.close_throws[other]=true;
            const auto l=RunOnePresent(loud,target,present);
            check(StillOneShutterTargetCaptured(l,target) && l.error.empty() && loud.calls==s.calls && loud.log==s.log && !l.holds[other].card_image && l.holds[other].shutter_not_sent);
            // The target's own refusal still stops the capture, with no shutter and without opening the absent body.
            Scripted refused;refused.preflight_ready[target]=false;refused.preflight_kind[target]=StillPreflightKind::Event;refused.preflight_code[target]=0xc102;
            const auto f=RunOnePresent(refused,target,present);
            check(!StillOneShutterTargetCaptured(f,target) && !f.preflight_complete && refused.calls==Calls{"preflight"+t} && count_shutters(refused)==0 && !f.preflight_checked[other]);
            check(f.error==std::string(alias(target))+" preflight: preflight not ready" && !f.shutter_dispatched[0] && !f.shutter_dispatched[1] && f.holds[other].shutter_not_sent);
            check(refused.log.size()==2 && refused.log.back().find("shutter_commands=0")!=std::string::npos && refused.log.back().find(std::string(target==0?"a=refused b=not_checked":"a=not_checked b=refused"))!=std::string::npos);
            // A preflight that throws for the target ends the transaction in the same way: the absent body is still not opened.
            Scripted thrown;thrown.preflight_throws[target]=true;const auto x=RunOnePresent(thrown,target,present);
            check(!StillOneShutterTargetCaptured(x,target) && x.error=="preflight refused" && thrown.calls==Calls{"preflight"+t} && count_shutters(thrown)==0);
            // The recheck of the target refuses: the target closes, the absent body is untouched, nothing is sent.
            Scripted recheck;recheck.prepare_ready[target]=false;const auto k=RunOnePresent(recheck,target,present);
            check(!StillOneShutterTargetCaptured(k,target) && Called(recheck,"close"+t) && other_untouched(recheck,other) && !Called(recheck,"preflight"+o) && count_shutters(recheck)==0);
            // A stop request before the first preflight calls no step at all.
            Scripted stopped;const auto z=RunOnePresent(stopped,target,present,[]{return false;});
            check(!StillOneShutterTargetCaptured(z,target) && stopped.calls.empty() && z.error=="one-camera preflight deadline/admission");
            // Both present, spelled out: the calls, the log and the result are the ones of a call that does not pass `present` (#460).
            Scripted implicit,spelled;const auto a=RunOne(implicit,target);const auto b=RunOnePresent(spelled,target,{true,true});
            check(implicit.calls==spelled.calls && implicit.log==spelled.log && a.error==b.error && a.preflight_checked==b.preflight_checked && a.preflight_tolerated==b.preflight_tolerated &&
                a.shutter_dispatched==b.shutter_dispatched && a.holds[other].shutter_not_sent==b.holds[other].shutter_not_sent &&
                a.holds[other].notification_read_complete==b.holds[other].notification_read_complete);
            check(spelled.calls==(target==0?Calls{"preflight0","preflight1","prepare0","shutter0","collect0","close0"}:Calls{"preflight0","preflight1","prepare1","shutter1","collect1","close1"}));
        }
        // A target that is not present ends the transaction before any step: nothing is opened, read, exposed or closed, and both bodies' facts
        // say no shutter was sent. The other body being present or not does not change that.
        for(int target:{0,1})for(int other_present:{0,1}){
            std::array<bool,2> present{true,true};present[target]=false;present[1-target]=other_present!=0;
            Scripted s;const auto r=RunOnePresent(s,target,present);
            check(!StillOneShutterTargetCaptured(r,target) && s.calls.empty() && s.log.empty() && r.error=="one-camera target is not present" && !r.preflight_complete);
            check(!r.complete && !r.published && !r.shutter_dispatched[0] && !r.shutter_dispatched[1] && r.holds[0].shutter_not_sent && r.holds[1].shutter_not_sent &&
                r.originals[0].path.empty() && r.originals[1].path.empty() && !r.preflight_checked[0] && !r.preflight_checked[1]);
        }
        // An invalid target is refused as before, whatever `present` says.
        for(int bad:{-1,2,7}){
            Scripted s;const auto r=RunOnePresent(s,bad,{true,false});
            check(!StillOneShutterTargetCaptured(r,bad) && s.calls.empty() && !r.error.empty() && !r.shutter_dispatched[0] && !r.shutter_dispatched[1]);
        }
    }
    PairCycleProbe probe;
    PairCycleObservation view{false,true,true,true,1,0,0,0,5};
    check(probe.Next(view)==PairCycleAction::Capture);
    check(probe.Next(view)==PairCycleAction::Wait); // Never send the same shutter twice.
    view.idle=false;check(probe.Next(view)==PairCycleAction::Wait);
    view.idle=true;view.sessions=2;view.reviews=1;view.saved=2;view.review_paints=5;
    view.live_ready=false;check(probe.Next(view)==PairCycleAction::Wait);
    view.live_ready=true;check(probe.Next(view)==PairCycleAction::ShowLive);
    check(probe.Next(view)==PairCycleAction::Wait); // Old C paints cannot prove resumed C.
    view.merge_paints=10;view.merge_ready=false;check(probe.Next(view)==PairCycleAction::Wait);
    view.merge_ready=true;check(probe.Next(view)==PairCycleAction::Wait);
    check(probe.Completed()==1);
    check(probe.Next(view)==PairCycleAction::Capture);
    check(probe.Next(view)==PairCycleAction::Wait);
    view.sessions=3;view.reviews=2;view.saved=4;
    check(probe.Next(view)==PairCycleAction::Wait); // Previous static review cannot count.
    view.review_paints=10;check(probe.Next(view)==PairCycleAction::ShowLive);
    check(probe.Next(view)==PairCycleAction::Wait);
    view.merge_paints=15;check(probe.Next(view)==PairCycleAction::Complete);
    check(probe.Completed()==2 && probe.Next(view)==PairCycleAction::Complete);
    for(int stage:{0,1,2}){
        PairCycleProbe failed;PairCycleObservation state{false,true,true,true,1,0,0,0,5};
        if(stage>0)check(failed.Next(state)==PairCycleAction::Capture);
        if(stage>1){state.sessions=2;state.reviews=1;state.saved=2;state.review_paints=5;check(failed.Next(state)==PairCycleAction::ShowLive);}
        state.failed=true;check(failed.Next(state)==PairCycleAction::Fail);
        state.failed=false;check(failed.Next(state)==PairCycleAction::Fail); // Failure is terminal.
    }
    PairCycleProbe unexpected;view.sessions=1;view.reviews=1;view.saved=2;
    check(unexpected.Next(view)==PairCycleAction::Fail);
    std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
