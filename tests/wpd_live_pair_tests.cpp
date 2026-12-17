// The progress of a pair of cameras through one Live session (wpd_live_pair.hpp), with a camera type that has only Run() and the state
// fields the Live worker writes. No device, no window, no clock beyond the time points the test sets itself.
#include "a0/phase0/experimental/wpd_live_pair.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
#include <latch>
#include <memory>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
using Clock=std::chrono::steady_clock;

namespace {
struct FakeCamera {
    std::string alias;
    std::wstring id;
    std::wstring failure_status{L"unset"};
    bool opened{},start_attempted{},stopped{},closed{};
    std::atomic<bool> done{},failed{};
    Clock::time_point first{},last{};
    std::atomic<int> runs{};
    std::latch* hold{};                    // the worker waits here before it ends
    PreviewShutdownStages* stages{};       // the worker passes both barriers, as the Live worker does
    void Run(){
        ++runs;
        if(hold)hold->wait();
        if(stages){stages->TransfersDrained();stages->StopsAttempted();}
        done=true;
    }
};
using Cameras=std::array<std::unique_ptr<FakeCamera>,2>;
using Workers=std::array<std::jthread,2>;

Cameras ClosedPair(){
    Cameras cameras;
    for(auto& camera:cameras){
        camera=std::make_unique<FakeCamera>();
        camera->opened=camera->start_attempted=camera->stopped=camera->closed=true;
    }
    return cameras;
}
}

int main(){
    int checks=0,failures=0;
    const auto check=[&](bool value,const char* name){
        ++checks;
        if(!value){++failures;std::cerr<<"FAILED: "<<name<<"\n";}
    };
    const std::array<std::wstring,2> ids{L"id-0",L"id-1"};
    const std::array<std::string,2> aliases{"CAM-A","CAM-B"};

    // Start: both cameras are made with their id and alias, both workers run, and the pair is done only when both ended.
    {
        std::atomic<bool> stopping{};PreviewShutdownStages stages;
        Cameras cameras;Workers workers;std::latch hold{1};int made=0;
        StartLiveCameras(cameras,workers,ids,aliases,stopping,stages,[&]{
            ++made;auto camera=std::make_unique<FakeCamera>();camera->hold=&hold;camera->stages=&stages;return camera;});
        check(made==2,"two cameras are made");
        check(cameras[0]->id==L"id-0" && cameras[1]->id==L"id-1","ids are given in order");
        check(cameras[0]->alias=="CAM-A" && cameras[1]->alias=="CAM-B","aliases are given in order");
        check(workers[0].joinable() && workers[1].joinable(),"both workers run");
        check(!stopping.load(),"start does not raise the stop flag");
        check(!LiveCamerasDone(cameras),"not done while both wait");
        hold.count_down();
        JoinLiveCameras(workers);
        check(!workers[0].joinable() && !workers[1].joinable(),"join ends both workers");
        check(cameras[0]->runs==1 && cameras[1]->runs==1,"each worker ran once");
        check(LiveCamerasDone(cameras),"done when both ended");
        JoinLiveCameras(workers); // joining again is harmless
    }
    // Done needs both: one ended is not enough.
    {
        Cameras cameras=ClosedPair();
        cameras[0]->done=true;check(!LiveCamerasDone(cameras),"one done is not done");
        cameras[1]->done=true;check(LiveCamerasDone(cameras),"two done is done");
        cameras[0]->done=false;check(!LiveCamerasDone(cameras),"the other one done is not done either");
    }
    // Only the first worker could be made: the flag is raised, the barrier is told one is missing (the running one is not left waiting
    // for it), and the running one is joined.
    {
        std::atomic<bool> stopping{};PreviewShutdownStages stages;
        FakeCamera first;first.stages=&stages;Workers workers;
        workers[0]=std::jthread([&]{first.Run();});
        StopLiveStartedWorkers(workers,1,stopping,stages);
        check(stopping.load(),"the stop flag is raised");
        check(!workers[0].joinable(),"the first worker is joined");
        check(first.runs==1 && first.done.load(),"the first worker passed both barriers and ended");
    }
    // A later start is not tried again: the helper joins only what started.
    {
        std::atomic<bool> stopping{};PreviewShutdownStages stages;Workers workers;
        std::atomic<bool> finished{};
        workers[0]=std::jthread([&]{stages.TransfersDrained();stages.StopsAttempted();finished=true;});
        StopLiveStartedWorkers(workers,1,stopping,stages);
        check(finished.load() && !workers[1].joinable(),"nothing is joined that was never started");
    }

    // The summary: one line per camera from the host, then the overlap and the verdict.
    {
        Cameras cameras=ClosedPair();
        const auto base=Clock::time_point{}+std::chrono::seconds(100);
        cameras[0]->first=base;cameras[0]->last=base+std::chrono::seconds(10);
        cameras[1]->first=base+std::chrono::seconds(1);cameras[1]->last=base+std::chrono::seconds(4);
        cameras[0]->alias="CAM-A";cameras[1]->alias="CAM-B";
        std::vector<std::string> lines;
        const auto line=[](const FakeCamera& c){return c.alias+" line";};
        const auto ok=[](const FakeCamera& c){return !c.failed;};
        const auto emit=[&](const std::string& text){lines.push_back(text);};
        // overlap = min(last) - max(first) = 4 - 1 = 3 s
        bool verdict=LiveCamerasSummary(cameras,true,line,ok,emit);
        check(verdict,"overlap of three seconds passes");
        check(lines.size()==3 && lines[0]=="CAM-A line" && lines[1]=="CAM-B line","one line per camera, in order");
        check(lines.size()==3 && lines[2]=="simultaneous_overlap_seconds=3.000000 result=PASS","the overlap line says PASS");
        lines.clear();
        cameras[1]->last=base+std::chrono::seconds(2); // overlap 1 s
        verdict=LiveCamerasSummary(cameras,true,line,ok,emit);
        check(!verdict && lines.size()==3 && lines[2]=="simultaneous_overlap_seconds=1.000000 result=FAIL","a short overlap fails when required");
        lines.clear();
        verdict=LiveCamerasSummary(cameras,false,line,ok,emit);
        check(verdict && lines.size()==3 && lines[2]=="simultaneous_overlap_seconds=1.000000 result=PASS","a short overlap passes when not required");
        lines.clear();
        cameras[1]->last=base+std::chrono::seconds(4);cameras[1]->failed=true;
        verdict=LiveCamerasSummary(cameras,true,line,ok,emit);
        check(!verdict && lines.size()==3 && lines[2]=="simultaneous_overlap_seconds=3.000000 result=FAIL","a camera that does not pass fails the pair");
        lines.clear();
        cameras[1]->failed=false;cameras[0]->first=base+std::chrono::seconds(3); // later start: overlap 4 - 3 = 1 s
        verdict=LiveCamerasSummary(cameras,true,line,ok,emit);
        check(!verdict && lines[2]=="simultaneous_overlap_seconds=1.000000 result=FAIL","the later start counts");
    }

    // When a restart may start.
    {
        Cameras none; // never made: nothing may be read before the workers are joined
        check(!LiveCamerasStoppedAndClosed(none,false,false,false,false),"not joined: no, and no camera is read");
        Cameras cameras=ClosedPair();
        check(LiveCamerasStoppedAndClosed(cameras,true,false,false,false),"joined and closed: yes");
        check(!LiveCamerasStoppedAndClosed(cameras,true,true,false,false),"closing: no");
        check(!LiveCamerasStoppedAndClosed(cameras,true,false,true,false),"cleanup only: no");
        check(!LiveCamerasStoppedAndClosed(cameras,true,false,false,true),"capture blocks: no");
        for(std::size_t index=0;index<2;++index){
            auto fresh=ClosedPair();fresh[index]->closed=false;
            check(!LiveCamerasStoppedAndClosed(fresh,true,false,false,false),"opened but not closed: no");
            fresh=ClosedPair();fresh[index]->stopped=false;
            check(!LiveCamerasStoppedAndClosed(fresh,true,false,false,false),"started but not stopped: no");
            fresh=ClosedPair();fresh[index]->opened=false;fresh[index]->start_attempted=false;fresh[index]->stopped=false;fresh[index]->closed=false;
            check(LiveCamerasStoppedAndClosed(fresh,true,false,false,false),"never opened and never started: yes");
            fresh[index]->start_attempted=true;
            check(!LiveCamerasStoppedAndClosed(fresh,true,false,false,false),"start tried without an open: no");
        }
    }

    // A pair in which a body was not found (#460): its slot is a null pointer, has no worker, and is done and closed.
    {
        // Done: an empty slot counts as done, and the other rules are those of LiveCamerasDone.
        Cameras cameras;
        cameras[1]=std::make_unique<FakeCamera>();
        check(!LiveCamerasDonePresent(cameras),"the camera that is there is not done");
        cameras[1]->done=true;
        check(LiveCamerasDonePresent(cameras),"an empty first slot does not hold the end back");
        cameras[1]->done=false;
        Cameras first_only;
        first_only[0]=std::make_unique<FakeCamera>();
        check(!LiveCamerasDonePresent(first_only),"the first camera alone is not done");
        first_only[0]->done=true;
        check(LiveCamerasDonePresent(first_only),"an empty second slot does not hold the end back");
        Cameras full=ClosedPair();
        check(!LiveCamerasDonePresent(full) && LiveCamerasDonePresent(full)==LiveCamerasDone(full),"with no empty slot: the answer of LiveCamerasDone (not done)");
        full[0]->done=true;check(!LiveCamerasDonePresent(full) && LiveCamerasDonePresent(full)==LiveCamerasDone(full),"with no empty slot: one done is not done");
        full[1]->done=true;check(LiveCamerasDonePresent(full) && LiveCamerasDonePresent(full)==LiveCamerasDone(full),"with no empty slot: two done is done");
    }
    {
        // Stopped and closed: an empty slot was never opened and never started, so it does not hold a restart back.
        Cameras none;
        check(!LiveCamerasStoppedAndClosedPresent(none,false,false,false,false),"not joined: no, and no camera is read");
        for(std::size_t index=0;index<2;++index){
            Cameras cameras=ClosedPair();
            cameras[1-index].reset();
            check(LiveCamerasStoppedAndClosedPresent(cameras,true,false,false,false),"one camera closed, the other slot empty: yes");
            check(!LiveCamerasStoppedAndClosedPresent(cameras,false,false,false,false),"not joined: no");
            check(!LiveCamerasStoppedAndClosedPresent(cameras,true,true,false,false),"closing: no");
            check(!LiveCamerasStoppedAndClosedPresent(cameras,true,false,true,false),"cleanup only: no");
            check(!LiveCamerasStoppedAndClosedPresent(cameras,true,false,false,true),"capture blocks: no");
            cameras[index]->closed=false;
            check(!LiveCamerasStoppedAndClosedPresent(cameras,true,false,false,false),"the camera that is there opened but not closed: no");
            cameras[index]->closed=true;cameras[index]->stopped=false;
            check(!LiveCamerasStoppedAndClosedPresent(cameras,true,false,false,false),"the camera that is there started but not stopped: no");
            cameras[index]->opened=cameras[index]->start_attempted=cameras[index]->stopped=cameras[index]->closed=false;
            check(LiveCamerasStoppedAndClosedPresent(cameras,true,false,false,false),"the camera that is there never opened and never started: yes");
            cameras[index]->start_attempted=true;
            check(!LiveCamerasStoppedAndClosedPresent(cameras,true,false,false,false),"start tried without an open: no");
        }
        // With no empty slot the answer is the one of LiveCamerasStoppedAndClosed, for every state of each camera.
        int disagreements=0;
        for(int bits=0;bits<256;++bits){
            Cameras cameras=ClosedPair();
            for(std::size_t index=0;index<2;++index){
                const int part=(bits>>(4*index))&15;
                cameras[index]->opened=(part&1)!=0;cameras[index]->start_attempted=(part&2)!=0;
                cameras[index]->stopped=(part&4)!=0;cameras[index]->closed=(part&8)!=0;
            }
            if(LiveCamerasStoppedAndClosedPresent(cameras,true,false,false,false)!=LiveCamerasStoppedAndClosed(cameras,true,false,false,false))++disagreements;
        }
        check(disagreements==0,"with no empty slot the two functions agree for each of the 256 states of the pair");
    }
    {
        // The summary: the cameras that are there, in slot order. Two cameras: the lines of LiveCamerasSummary. One camera: its line and the
        // verdict of the host, with no overlap line and no overlap rule.
        const auto base=Clock::time_point{}+std::chrono::seconds(100);
        const auto line=[](const FakeCamera& c){return c.alias+" line";};
        const auto ok=[](const FakeCamera& c){return !c.failed;};
        Cameras pair=ClosedPair();
        pair[0]->alias="CAM-A";pair[1]->alias="CAM-B";
        pair[0]->first=base;pair[0]->last=base+std::chrono::seconds(10);
        pair[1]->first=base+std::chrono::seconds(1);pair[1]->last=base+std::chrono::seconds(4);
        std::vector<std::string> old_lines,new_lines;
        const bool old_verdict=LiveCamerasSummary(pair,true,line,ok,[&](const std::string& text){old_lines.push_back(text);});
        const bool new_verdict=LiveCamerasSummaryPresent(pair,true,line,ok,[&](const std::string& text){new_lines.push_back(text);});
        check(old_verdict==new_verdict && old_lines==new_lines && new_lines.size()==3,"with no empty slot: the same lines and verdict as LiveCamerasSummary");
        pair[1]->last=base+std::chrono::seconds(2);
        old_lines.clear();new_lines.clear();
        const bool old_short=LiveCamerasSummary(pair,true,line,ok,[&](const std::string& text){old_lines.push_back(text);});
        const bool new_short=LiveCamerasSummaryPresent(pair,true,line,ok,[&](const std::string& text){new_lines.push_back(text);});
        check(!new_short && old_short==new_short && old_lines==new_lines,"with no empty slot: a short overlap fails the same way");
        for(std::size_t index=0;index<2;++index){
            Cameras one=ClosedPair();
            one[1-index].reset();
            one[index]->alias=index==0?"CAM-A":"CAM-B";
            one[index]->first=base;one[index]->last=base+std::chrono::seconds(1);
            std::vector<std::string> lines;
            const bool verdict=LiveCamerasSummaryPresent(one,true,line,ok,[&](const std::string& text){lines.push_back(text);});
            check(verdict && lines.size()==1 && lines[0]==one[index]->alias+" line","one camera: its line only, and no overlap rule even when the overlap is required");
            one[index]->failed=true;
            lines.clear();
            check(!LiveCamerasSummaryPresent(one,false,line,ok,[&](const std::string& text){lines.push_back(text);}) && lines.size()==1,"one camera that does not pass fails the verdict");
        }
    }
    // The shutdown stages of a pair that has one worker (#460): the barrier is told once that a worker is missing, before the worker runs,
    // and the one worker passes both stages by itself. (Told twice, or not at all, the barrier would be broken or would never open.)
    {
        PreviewShutdownStages stages;
        stages.MissingWorker();
        std::atomic<bool> finished{};
        std::jthread worker([&]{stages.TransfersDrained();stages.StopsAttempted();finished=true;});
        worker.join();
        check(finished.load(),"the one worker passes both stages without a second worker");
    }

    // The sentence for a Live that stopped.
    {
        Cameras cameras=ClosedPair();
        cameras[0]->alias="CAM-A";cameras[1]->alias="CAM-B";
        cameras[0]->failure_status=L"reason a";cameras[1]->failure_status=L"reason b";
        const std::string fallback="ライブビューを停止しました。";
        check(LiveCamerasFailureText(cameras)==fallback,"no failure: the Live was stopped");
        cameras[0]->failed=true;
        check(LiveCamerasFailureText(cameras)=="A: reason a","the first camera failed");
        cameras[0]->failed=false;cameras[1]->failed=true;
        check(LiveCamerasFailureText(cameras)=="B: reason b","the second camera failed");
        cameras[0]->failed=true;
        check(LiveCamerasFailureText(cameras)=="A: reason a / B: reason b","both failed, in order");
        cameras[0]->failure_status=L"電池不足で開始できません";
        check(LiveCamerasFailureText(cameras)=="A: 電池不足で開始できません / B: reason b","the reason is said in UTF-8");
        cameras[0]->failure_status=std::wstring(L"x")+wchar_t(0xD83D)+wchar_t(0xDE00)+L"y";
        check(LiveCamerasFailureText(cameras)=="A: x\xF0\x9F\x98\x80y / B: reason b","a surrogate pair is one character");
        cameras[0]->failure_status=std::wstring(L"x")+wchar_t(0xD83D)+L"y";
        check(LiveCamerasFailureText(cameras)=="A: x\xEF\xBF\xBDy / B: reason b","a lone surrogate is replaced");
        cameras[0]->failure_status=L"";cameras[1]->failed=false;
        check(LiveCamerasFailureText(cameras)=="A: ","an empty reason leaves the camera's name");
        cameras[0]->failed=false;cameras[0]->alias="CAM-C";cameras[0]->failed=true;
        check(LiveCamerasFailureText(cameras)=="C: ","another camera's name is its letter");
        cameras[0]->alias="front";
        check(LiveCamerasFailureText(cameras)=="front: ","a name that is not CAM-x is said as it is");
        // The label function by itself.
        check(LiveCameraLabel("CAM-A")=="A: " && LiveCameraLabel("CAM-B")=="B: ","CAM-A and CAM-B");
        check(LiveCameraLabel("CAM-")=="CAM-: " && LiveCameraLabel("CAM-AB")=="CAM-AB: ","a name with no letter or two letters is said as it is");
    }
    // UTF-8 from UTF-16: one, two, three and four bytes.
    check(LiveUtf8FromUtf16(L"a")=="a" && LiveUtf8FromUtf16(L"é")=="\xC3\xA9" && LiveUtf8FromUtf16(L"あ")=="\xE3\x81\x82","one to three bytes");
    check(LiveUtf8FromUtf16(L"")=="","empty");

    std::cout<<"wpd_live_pair checks="<<checks<<" failures="<<failures<<std::endl;
    return failures==0?0:1;
}
