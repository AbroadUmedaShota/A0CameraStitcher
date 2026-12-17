#pragma once
// How a pair of cameras goes through one Live session: both workers start (and when only the first can be made it is stopped and
// joined), both ends are waited for, the one-line summary and its verdict, when a restart may start, and the sentence that says which
// camera failed. It is written for any camera type, so the development preview and the product camera agent use the same functions.
//
// A camera type has: `Run()`, `std::string alias`, `std::wstring id`, `std::wstring failure_status`, and the state that the Live worker
// writes: `opened`, `start_attempted`, `stopped`, `closed` (plain bool, read after the worker has been joined), `done`, `failed`
// (read with `if(...)`), `first`, `last` (time points).
//
// This header has no window, no way to send a command to a camera, no environment variable and no test replacement. It does not log by
// itself: the host gives the function that writes a line. It never starts a camera by itself and never starts one again after a
// failure; the caller decides when a session starts. Compile it with /utf-8 (one sentence below is Japanese).
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace a0::phase0::experimental {
// The start could make only the first `started` workers: the stop flag is raised, the barrier of the shutdown stages is told how many
// workers are missing (so the ones that run do not wait for them), and the workers that did start are joined.
template<std::size_t N>
void StopLiveStartedWorkers(std::array<std::jthread,N>& workers,std::size_t started,std::atomic<bool>& stopping,PreviewShutdownStages& shutdown){
    stopping=true;
    for(std::size_t missing=started;missing<N;++missing)shutdown.MissingWorker();
    for(std::size_t i=0;i<started;++i)workers[i].join();
}
// Makes every camera of the pair, then starts its worker. The first worker is started outside the guard: when it cannot be started
// nothing is running and the exception goes on. When a later worker cannot be started, the ones that did start are stopped and joined
// (StopLiveStartedWorkers) before the exception goes on. No worker is started again.
template<class Camera,std::size_t N,class Make>
void StartLiveCameras(std::array<std::unique_ptr<Camera>,N>& cameras,std::array<std::jthread,N>& workers,
    const std::array<std::wstring,N>& ids,const std::array<std::string,N>& aliases,
    std::atomic<bool>& stopping,PreviewShutdownStages& shutdown,Make&& make){
    static_assert(N>=1,"a pair has at least one camera");
    for(std::size_t i=0;i<N;++i){cameras[i]=make();cameras[i]->id=ids[i];cameras[i]->alias=aliases[i];}
    workers[0]=std::jthread([camera=cameras[0].get()]{camera->Run();});
    std::size_t started=1;
    try{
        for(;started<N;++started)workers[started]=std::jthread([camera=cameras[started].get()]{camera->Run();});
    }catch(...){
        StopLiveStartedWorkers(workers,started,stopping,shutdown);
        throw;
    }
}
// Waits for every worker that is still running to end.
template<std::size_t N>
void JoinLiveCameras(std::array<std::jthread,N>& workers){
    for(auto& worker:workers)if(worker.joinable())worker.join();
}
// Every camera's worker has reached its end (it has not been joined yet).
template<class Camera,std::size_t N>
bool LiveCamerasDone(const std::array<std::unique_ptr<Camera>,N>& cameras){
    for(const auto& camera:cameras)if(!camera->done)return false;
    return true;
}
// The same for a session in which a body that was not found has no camera: its slot is empty (a null pointer), has no worker, and counts
// as done. With no empty slot the answer is the one of LiveCamerasDone.
template<class Camera,std::size_t N>
bool LiveCamerasDonePresent(const std::array<std::unique_ptr<Camera>,N>& cameras){
    for(const auto& camera:cameras)if(camera && !camera->done)return false;
    return true;
}
// The summary of a session that was joined: one line per camera (the host words it and the host decides whether the camera passed), then
// the overlap of the time when the frames came in, and the verdict. The overlap must be at least two seconds unless the host says it is
// not required. Returns the verdict. `emit` takes each line.
template<class Camera,std::size_t N,class Line,class Passes,class Emit>
bool LiveCamerasSummary(const std::array<std::unique_ptr<Camera>,N>& cameras,bool require_overlap,Line&& line,Passes&& passes,Emit&& emit){
    static_assert(N>=1,"a pair has at least one camera");
    bool passed=true;
    for(const auto& camera:cameras){
        const auto& c=*camera;
        emit(line(c));
        passed=passed && passes(c);
    }
    auto latest_first=cameras[0]->first;auto earliest_last=cameras[0]->last;
    for(const auto& camera:cameras){latest_first=(std::max)(latest_first,camera->first);earliest_last=(std::min)(earliest_last,camera->last);}
    const auto overlap=std::chrono::duration<double>(earliest_last-latest_first).count();
    if(require_overlap)passed=passed && overlap>=2;
    emit("simultaneous_overlap_seconds="+std::to_string(overlap)+" result="+(passed?"PASS":"FAIL"));
    return passed;
}
// The summary of a session in which a body that was not found has no camera (its slot is a null pointer): the lines and the verdict are
// those of LiveCamerasSummary for the cameras that are there, in slot order. The overlap line and the overlap rule need two cameras, so
// with one camera there is no such line and no such rule. With no empty slot the lines and the verdict are those of LiveCamerasSummary.
template<class Camera,std::size_t N,class Line,class Passes,class Emit>
bool LiveCamerasSummaryPresent(const std::array<std::unique_ptr<Camera>,N>& cameras,bool require_overlap,Line&& line,Passes&& passes,Emit&& emit){
    static_assert(N>=1,"a pair has at least one camera");
    bool passed=true;
    std::size_t present=0;
    const Camera* head=nullptr;
    for(const auto& camera:cameras)if(camera){
        const auto& c=*camera;
        emit(line(c));
        passed=passed && passes(c);
        if(!head)head=&c;
        ++present;
    }
    if(present<2)return passed;
    auto latest_first=head->first;auto earliest_last=head->last;
    for(const auto& camera:cameras)if(camera){latest_first=(std::max)(latest_first,camera->first);earliest_last=(std::min)(earliest_last,camera->last);}
    const auto overlap=std::chrono::duration<double>(earliest_last-latest_first).count();
    if(require_overlap)passed=passed && overlap>=2;
    emit("simultaneous_overlap_seconds="+std::to_string(overlap)+" result="+(passed?"PASS":"FAIL"));
    return passed;
}
// Both Live sessions are joined and closed, and nothing else holds the cameras: the state in which a restart or a settings read may
// start. PreviewRestartAllowed is written for a pair. The cameras are not read before the workers are joined.
template<class Camera,std::size_t N>
bool LiveCamerasStoppedAndClosed(const std::array<std::unique_ptr<Camera>,N>& cameras,bool joined,bool closing,bool cleanup_only,bool capture_blocked){
    static_assert(N==2,"PreviewRestartAllowed decides for a pair");
    if(!joined)return false;
    std::array<PreviewClosedState,2> state;
    for(std::size_t i=0;i<2;++i){const auto& c=*cameras[i];state[i]={c.opened,c.start_attempted,c.stopped,c.closed};}
    return PreviewRestartAllowed(joined,closing,cleanup_only,capture_blocked,state);
}
// The same for a session in which a body that was not found has no camera (its slot is a null pointer). Such a slot was never opened, never
// started and never closed, which is the state of a closed body, so it does not hold the restart back. With no empty slot the answer is
// the one of LiveCamerasStoppedAndClosed. The cameras are not read before the workers are joined.
template<class Camera,std::size_t N>
bool LiveCamerasStoppedAndClosedPresent(const std::array<std::unique_ptr<Camera>,N>& cameras,bool joined,bool closing,bool cleanup_only,bool capture_blocked){
    static_assert(N==2,"PreviewRestartAllowed decides for a pair");
    if(!joined)return false;
    std::array<PreviewClosedState,2> state;
    for(std::size_t i=0;i<2;++i)if(cameras[i]){const auto& c=*cameras[i];state[i]={c.opened,c.start_attempted,c.stopped,c.closed};}
    return PreviewRestartAllowed(joined,closing,cleanup_only,capture_blocked,state);
}
// A string of UTF-16 code units as UTF-8. A lone surrogate becomes U+FFFD.
inline std::string LiveUtf8FromUtf16(std::wstring_view text){
    std::string out;
    out.reserve(text.size()*3);
    for(std::size_t i=0;i<text.size();++i){
        std::uint32_t code=static_cast<std::uint16_t>(text[i]);
        if(code>=0xD800 && code<=0xDBFF && i+1<text.size()){
            const std::uint32_t low=static_cast<std::uint16_t>(text[i+1]);
            if(low>=0xDC00 && low<=0xDFFF){code=0x10000+((code-0xD800)<<10)+(low-0xDC00);++i;}
        }
        if(code>=0xD800 && code<=0xDFFF)code=0xFFFD;
        if(code<0x80)out+=static_cast<char>(code);
        else if(code<0x800){out+=static_cast<char>(0xC0|(code>>6));out+=static_cast<char>(0x80|(code&0x3F));}
        else if(code<0x10000){out+=static_cast<char>(0xE0|(code>>12));out+=static_cast<char>(0x80|((code>>6)&0x3F));out+=static_cast<char>(0x80|(code&0x3F));}
        else{out+=static_cast<char>(0xF0|(code>>18));out+=static_cast<char>(0x80|((code>>12)&0x3F));out+=static_cast<char>(0x80|((code>>6)&0x3F));out+=static_cast<char>(0x80|(code&0x3F));}
    }
    return out;
}
// "CAM-A" is said "A: ", "CAM-B" is said "B: ". Another name is said as it is.
inline std::string LiveCameraLabel(const std::string& alias){
    if(alias.size()==5 && alias.compare(0,4,"CAM-")==0)return std::string(1,alias[4])+": ";
    return alias+": ";
}
// The sentence for a Live that stopped: each camera that failed, one after another, with the reason that its worker kept; when no
// camera failed, that the Live was stopped. UTF-8, no path.
template<class Camera,std::size_t N>
std::string LiveCamerasFailureText(const std::array<std::unique_ptr<Camera>,N>& cameras){
    std::string text;
    for(const auto& camera:cameras)if(camera->failed){
        if(!text.empty())text+=" / ";
        text+=LiveCameraLabel(camera->alias);text+=LiveUtf8FromUtf16(camera->failure_status);
    }
    if(text.empty())text="ライブビューを停止しました。";
    return text;
}
}
