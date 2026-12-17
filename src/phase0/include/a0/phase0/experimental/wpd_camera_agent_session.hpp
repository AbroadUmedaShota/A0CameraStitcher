// The session of the product camera agent for the two-camera Live View (stage 1): what the pipe dispatcher asks for (hello, state, press,
// frame, the 50 ms tick, the ending) is answered here, and the two Live workers are started and stopped here.
//
// Included inside the anonymous namespace of the host's main file, after wpd_live_camera_core.hpp and the camera (wpd_product_live_camera.hpp
// for the agent), with the host's Log(const std::string&) defined, and after the host included at file scope: wpd_camera_agent_protocol.hpp,
// wpd_camera_agent_dispatcher.hpp, wpd_live_pair.hpp and <algorithm>, <array>, <atomic>, <chrono>, <concepts>, <condition_variable>,
// <memory>, <mutex>, <optional>, <stdexcept>, <string>, <thread>, <vector>. The camera type and the backend are template arguments: the
// agent instantiates the product camera and the product backend; the tests instantiate a fake camera and a fake backend. No instance is
// chosen at run time, and nothing is read from the command line or the environment.
//
// What the session never does:
//   - It does not open a body at start, in hello, in state, in frame or in the tick. Reading which aliases are registered reads the
//     identity map file only. Finding the bodies on the bus (Backend::Discover, which opens each body once to read its identity) is called
//     from one place, the starter thread that an allowed StartLive press makes, and from nowhere else.
//   - It does not start by itself. A start, a stop and an acknowledgement come from a press and from nothing else. After a failure or after
//     the end of a session it does not start again: the next session is the next StartLive press, with a new camera pair, a new gate and new
//     counters.
//   - The Live commands run on the camera workers. The run's watchdog calls CancelStalled on its own COM thread. The host and session
//     locks are free while the driver handles cancellation.
//
// Threads. Looking for the bodies takes seconds, so the press does not do it: an allowed StartLive press only marks the session as starting
// and makes the starter thread, and returns at once. The starter thread looks for the bodies, then makes the cameras and their workers (or
// notes the failure) under the session's own mutex. The pipe thread and the tick thread, which the dispatcher serialises with its host lock,
// and the starter thread meet at that mutex, which is held for short steps only and never while a body is opened. The ending
// (RequestStop, then StopAndClose) is therefore never held up by a press: RequestStop only sets a flag, and the starter, when it comes
// back, sees it and starts nothing. StopAndClose runs once, outside the host lock, and waits for the starter, workers and watchdog.
//
// The states of the pair:
//   closed       no session. Both cameras say stopped. StartLive is allowed (when two aliases are registered), StopLive is not.
//   starting     the starter thread is looking for the bodies. Both cameras say starting. StopLive is allowed (it cancels the start: when
//                the starter comes back it starts nothing); StartLive is not.
//   running      workers run. The cameras say starting (no frame yet), live (a frame was decoded), stopping (a stop was asked, by a press or
//                by a failure) or failed. StopLive is allowed until a stop has been asked; StartLive is not.
//   finished     every worker ended and was joined. When no camera failed the session is dropped at once and the pair is closed again. When a
//                camera failed it stays: that camera says failed with its sentence, and only a StopLive press (an acknowledgement) drops it.
//   start failed no session could be made (none of the registered bodies was found, two bodies answered under one registered identity,
//                the registered identities or the list of devices could not be used, or what was found did not fit the registered
//                aliases). Both cameras say failed with a fixed sentence, and the log line says the cause as one fixed word
//                (live_start_failed=bodies reason=<word>, the words of LiveLookRefusalWord). Only a StopLive press (an acknowledgement)
//                clears it. A D810 that no registered alias names, or that cannot be opened or read, is no cause: the look leaves it out.
//   blocked      a session ended without a confirmed Stop and Close, or its workers could not be started. Nothing starts any more in this
//                process; both cameras say failed. The operator closes the application and starts again.
//
// One body that was not found. Two aliases are registered (StartRefusal), and when the bodies are looked for, a registered body that is not
// on the bus is left out and the Live goes on with the others (at least one). A D810 on the bus that is not registered (another program's
// camera, for instance) is left out of the look too, and so is one that cannot be opened or whose identity cannot be read: neither is
// opened again, sent to or given a camera, and neither stops the Live of the registered bodies. The look is still refused when no
// registered body is found, when two bodies answer under one registered identity, or when the registered identities or the list of
// devices cannot be used; the refusal is logged with its fixed word, never with the text of an exception. Only that look decides which body is absent, and it decides
// once, for the whole session; a body that comes later is not taken up, and no session looks again by itself. The absent body has no
// camera and no worker: its slot in the run is empty, nothing is opened for it and nothing is sent to it, and its camera says stopped,
// with no frame and no failure sentence, whatever the other camera does. AbsentAliases says which aliases those are while the session
// runs. With both bodies found nothing differs from a pair: the same cameras, the same workers, the same lines.

constexpr std::size_t kAgentLiveCameraCount=2;
// How long StopAndClose waits for the starter and then for the workers: a frame in flight (10 s) and a Stop (10 s) each have a deadline of
// their own, and a stalled call is cancelled after 12 s. Provisional.
constexpr std::chrono::milliseconds kAgentCloseBudget{45000};
constexpr std::uint32_t kAgentMaxFrameDimension=1024;

// The sentences that leave the agent. Each one is fixed: no path, no identifier, no text of an exception.
constexpr const char* kAgentReasonRunning="ライブは動いています";
constexpr const char* kAgentReasonStarting="ライブを開始しています。しばらくお待ちください";
constexpr const char* kAgentReasonStopping="ライブを停止しています。終わるまでお待ちください";
constexpr const char* kAgentReasonStopped="ライブは止まっています";
constexpr const char* kAgentReasonNotTwo="登録済みのカメラが 2 台そろっていません";
constexpr const char* kAgentReasonAcknowledge="前の失敗の表示が残っています。停止を押して消してから、もう一度開始してください";
constexpr const char* kAgentReasonBlocked="ライブの後片付けを確認できていません。撮影用のアプリを閉じて、やり直してください";
constexpr const char* kAgentReasonClosing="カメラの係を終了しています";
constexpr const char* kAgentFailureDiscover="登録済みの 2 台のカメラを確認できませんでした。接続と電源を確認してください";
constexpr const char* kAgentFailureBlocked="ライブの開始または後片付けを確認できませんでした。撮影用のアプリを閉じて、やり直してください";
constexpr const char* kAgentFailureGeneric="映像取得・制御に失敗しました";

// What the session needs of a camera: the common core's members (read under `mutex` while the worker runs, plain after it was joined) and
// the newest decoded frame.
template<class Camera>
concept WpdAgentLiveCamera=std::constructible_from<Camera,LivePairShared&,std::string,std::wstring> && requires(Camera& camera){
    camera.Run();
    camera.CancelStalled();
    {camera.alias}->std::convertible_to<std::string>;
    {camera.id}->std::convertible_to<std::wstring>;
    {camera.failure_status}->std::convertible_to<std::wstring>;
    {camera.frames}->std::convertible_to<std::uint64_t>;
    {camera.first}->std::convertible_to<Clock::time_point>;
    {camera.last}->std::convertible_to<Clock::time_point>;
    {camera.opened}->std::convertible_to<bool>;
    {camera.start_attempted}->std::convertible_to<bool>;
    {camera.stopped}->std::convertible_to<bool>;
    {camera.closed}->std::convertible_to<bool>;
    {camera.done.load()}->std::convertible_to<bool>;
    {camera.failed.load()}->std::convertible_to<bool>;
    std::lock_guard<std::mutex>{camera.mutex};
    camera.LatestJpeg()->bytes;
    camera.LatestJpeg()->number;
    camera.LatestJpeg()->width;
    camera.LatestJpeg()->height;
};

// What the session needs of the place where the registered bodies come from. A backend is copied into the starter thread.
//   ReadRegisteredAliases  the aliases that the identity map names, in map order. Reads the map file; opens nothing.
//   Discover               the registered bodies that are on the bus, each with the id it answers under, in the order of the registered
//                          aliases, at least one (a registered body that is not on the bus is left out, and so is a D810 that no alias names
//                          or that cannot be read). Opens every D810 once, for reading. A look that finds no body throws LiveLookRefused with
//                          the fixed word of its cause; any other exception is logged as the word "other".
template<class Backend>
concept WpdAgentBackend=std::copy_constructible<Backend> && requires(Backend& backend){
    {backend.ReadRegisteredAliases()}->std::same_as<std::vector<std::string>>;
    {backend.Discover()}->std::same_as<std::vector<RegisteredCamera>>;
};

// The product's backend: the identity map of the known folder (AgentIdentityMapPath) and the bus.
struct ProductAgentBackend {
    std::vector<std::string> ReadRegisteredAliases(){
        const IdentityMap map(AgentIdentityMapPath());
        std::vector<std::string> aliases;
        for(const char* alias:{"CAM-A","CAM-B"})if(map.FindIdentity(alias))aliases.emplace_back(alias);
        return aliases;
    }
    // Called only by the session's starter thread, which only an allowed StartLive press makes.
    std::vector<RegisteredCamera> Discover(){return DiscoverRegisteredPresent(AgentIdentityMapPath());}
};

template<WpdAgentLiveCamera Camera,WpdAgentBackend Backend>
class WpdCameraAgentSession final {
public:
    explicit WpdCameraAgentSession(Backend backend=Backend{},std::chrono::milliseconds close_budget=kAgentCloseBudget):
        backend_(std::move(backend)),close_budget_(close_budget),shared_(std::make_shared<Shared>()){}
    WpdCameraAgentSession(const WpdCameraAgentSession&)=delete;
    WpdCameraAgentSession& operator=(const WpdCameraAgentSession&)=delete;

    // ---- what the dispatcher calls ----

    // The registered aliases (hello and the alias check of the codec). Reads the map file once and keeps the answer; opens no body.
    std::vector<std::string> RegisteredAliases(){return Aliases();}

    WpdAgentAnswer<WpdAgentStatePayload> State(){
        const auto& aliases=Aliases();
        if(aliases.empty())return WpdAgentRejection::AgentFailure;
        std::lock_guard lock(shared_->mutex);
        WpdAgentStatePayload state;
        for(std::size_t index=0;index<aliases.size();++index)state.cameras.push_back(CameraStatus(index,aliases[index]));
        const char* start=StartRefusal(aliases.size());
        const char* stop=StopRefusal();
        state.presses.push_back({WpdAgentPress::StartLive,start==nullptr,start?start:""});
        state.presses.push_back({WpdAgentPress::StopLive,stop==nullptr,stop?stop:""});
        return state;
    }

    // The press is judged again here, in the state of the session now. Whatever the application's button or the last state said, a press
    // that is not allowed now changes nothing and sends nothing. An allowed StartLive only makes the starter thread and returns.
    std::optional<WpdAgentRejection> Press(WpdAgentPress press){
        switch(press){
        case WpdAgentPress::StartLive:{
            const auto aliases=Aliases();
            {
                std::lock_guard lock(shared_->mutex);
                if(StartRefusal(aliases.size())!=nullptr)return WpdAgentRejection::PressNotAllowed;
                shared_->starting=true;
                shared_->abort_start=false;
            }
            BeginStart(aliases);
            return std::nullopt;
        }
        case WpdAgentPress::StopLive:{
            std::lock_guard lock(shared_->mutex);
            if(StopRefusal()!=nullptr)return WpdAgentRejection::PressNotAllowed;
            EndOrAcknowledge();
            return std::nullopt;
        }
        }
        return WpdAgentRejection::PressNotAllowed;
    }

    // The newest frame of one camera that passed the decode, from memory. Nothing is opened or sent.
    WpdAgentAnswer<WpdAgentFramePayload> Frame(const std::string& alias){
        std::lock_guard lock(shared_->mutex);
        auto& s=*shared_;
        if(!s.run||s.block||s.start_failure||s.closing)return WpdAgentRejection::LiveViewFrameUnavailable;
        for(std::size_t index=0;index<s.run->cameras.size();++index){
            if(!s.run->cameras[index])continue;  // a body that was not found has no camera and no frame
            Camera& camera=*s.run->cameras[index];
            if(camera.alias!=alias)continue;
            if(StateOf(camera)!=WpdAgentCameraState::Live)return WpdAgentRejection::LiveViewFrameUnavailable;
            const auto jpeg=camera.LatestJpeg();
            if(!jpeg)return WpdAgentRejection::LiveViewFrameUnavailable;
            const auto& bytes=jpeg->bytes;
            // The decoder accepted these bytes; they are checked once more for the shape that the application checks.
            if(bytes.size()<4||bytes[0]!=0xff||bytes[1]!=0xd8||bytes[bytes.size()-2]!=0xff||bytes.back()!=0xd9||jpeg->number==0||
                jpeg->width==0||jpeg->height==0)return WpdAgentRejection::LiveViewFrameUnavailable;
            if(bytes.size()>kWpdAgentMaxFrameBytes||jpeg->width>kAgentMaxFrameDimension||jpeg->height>kAgentMaxFrameDimension)
                return WpdAgentRejection::LiveViewFrameTooLarge;
            WpdAgentFramePayload payload;
            payload.camera_alias=alias;
            payload.frame_number=static_cast<std::uint32_t>((std::min<std::uint64_t>)(jpeg->number,2147483647u));
            payload.width=jpeg->width;
            payload.height=jpeg->height;
            payload.jpeg=bytes;
            return payload;
        }
        return WpdAgentRejection::LiveViewFrameUnavailable;
    }

    // Every 50 ms. Observes the end of the workers and watchdog. It starts nothing and sends nothing.
    void Tick(){
        std::lock_guard lock(shared_->mutex);
        auto& s=*shared_;
        if(s.closing||!s.run||s.finished)return;
        if(RunCloseReady(*s.run))Finish();
    }

    // The ending begins: no press starts anything any more, a start under way starts nothing, and the workers are asked to stop. Only sets
    // flags, under the mutex that no step holds for long.
    void RequestStop(){
        std::lock_guard lock(shared_->mutex);
        shared_->closing=true;
        if(shared_->run&&!shared_->finished)shared_->run->stopping=true;
    }

    // Outside the host lock, once. Waits for the starter, the camera workers and the watchdog within a single close budget.
    // Throws when any operation is still running or a camera's close could not be confirmed.
    void StopAndClose(){
        auto& s=*shared_;
        const auto limit=Clock::now()+close_budget_;
        {
            std::unique_lock lock(s.mutex);
            s.closing=true;
            if(!s.done_cv.wait_until(lock,limit,[&]{return !s.starting;})){
                s.abandoned=true;
                lock.unlock();
                // Keep owning the thread handle until the host terminates with its lease held.
                (void)starter_.release();
                throw std::runtime_error("the start did not end in time");
            }
        }
        if(starter_&&starter_->joinable())starter_->join();
        std::unique_lock lock(s.mutex);
        if(s.run&&!s.finished){
            s.run->stopping=true;
            while(!RunCloseReady(*s.run)){
                if(Clock::now()>=limit){
                    Abandon();
                    throw std::runtime_error("the Live workers did not end in time");
                }
                lock.unlock();
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                lock.lock();
            }
            Finish();
        }
        if(s.block)throw std::runtime_error("the Live session was not confirmed closed");
    }

    // ---- what a host that draws from the frames reads ----

    // A session runs and was not asked to stop (by a press, a failure or the ending).
    bool LiveRunning(){
        std::lock_guard lock(shared_->mutex);
        return RunningLocked();
    }
    // The aliases of the registered bodies that the look for the bodies did not find, in the registered order, for as long as the session
    // is there to be read: while it starts its cameras, runs, or stops. Empty when both bodies were found, and empty when there is no such
    // session (nothing started yet, the start failed, the session ended or was acknowledged, or the process is blocked). The answer is fixed for
    // the session: nothing changes it after the look. Takes the session's mutex, so it is not called from inside a Visit callback. Opens
    // nothing and sends nothing.
    [[nodiscard]] std::vector<std::string> AbsentAliases() const {
        std::lock_guard lock(shared_->mutex);
        const auto& s=*shared_;
        if(!s.run||s.finished||s.block||s.start_failure)return {};
        return s.run->absent;
    }
    // The Live session was not confirmed closed, so no StartLive or StopLive press is allowed again in this process. Read only.
    bool LiveBlocked() const {
        std::lock_guard lock(shared_->mutex);
        return shared_->block;
    }
    // No Live worker, starter or close is under way, so the Live session sends nothing more to a camera: no start is in flight, the
    // host is not ending, and a run that is present has joined all of its workers. Read only; sends nothing.
    bool LiveWorkersIdle() const {
        std::lock_guard lock(shared_->mutex);
        const auto& s=*shared_;
        return !s.starting && !s.abandoned && !s.closing && (!s.run || s.finished);
    }
    // Calls `visit(index, camera)` for each camera of a session that runs and was not asked to stop, with the session's mutex held (the
    // camera's members are read under the camera's own mutex by the visitor). Opens nothing and sends nothing. False when no session runs.
    template<class Visit>
    bool VisitRunningCameras(Visit&& visit){
        std::lock_guard lock(shared_->mutex);
        if(!RunningLocked())return false;
        for(std::size_t index=0;index<shared_->run->cameras.size();++index){
            if(shared_->run->cameras[index])visit(index,*shared_->run->cameras[index]);
        }
        return true;
    }
    // Calls `visit(index, camera)` for each camera of the present session, whether it runs, stops or has ended: the cameras stay until the
    // end is acknowledged (StopLive) or a new session starts. With the session's mutex held. Opens nothing and sends nothing. The focus row
    // reads through it the result of a press that stopped both cameras, after they stopped. False when there is no session.
    template<class Visit>
    bool VisitPresentCameras(Visit&& visit){
        std::lock_guard lock(shared_->mutex);
        if(!shared_->run)return false;
        for(std::size_t index=0;index<shared_->run->cameras.size();++index){
            if(shared_->run->cameras[index])visit(index,*shared_->run->cameras[index]);
        }
        return true;
    }

private:
    // Called with the mutex held.
    bool RunningLocked() const {
        const auto& s=*shared_;
        return s.run && !s.finished && !s.block && !s.start_failure && !s.closing && !s.run->stopping;
    }
    // One Live session: the state that both workers share, the cameras and the workers. Heap allocated and never moved, because the
    // cameras hold references into it.
    struct Run {
        std::atomic<bool> stopping{false};
        std::atomic<bool> camera_end_observed{false};
        std::atomic<unsigned> ready_count{0};
        std::atomic<bool> watchdog_done{false};
        std::atomic<bool> watchdog_failed{false};
        std::mutex wpd_io;
        PreviewShutdownStages shutdown;
        LivePairShared shared{stopping,camera_end_observed,ready_count,kAgentLiveCameraCount,wpd_io,shutdown};
        // One slot per registered alias, in the registered order. The slot of a body that was not found stays empty and has no worker.
        std::array<std::unique_ptr<Camera>,kAgentLiveCameraCount> cameras;
        std::array<std::jthread,kAgentLiveCameraCount> workers;
        std::vector<std::string> absent;  // the aliases of the empty slots, in the registered order; written before the run is shown
        std::jthread watchdog;
    };

    static bool RunCloseReady(Run& run){
        if(!LiveCamerasDonePresent(run.cameras))return false;
        run.watchdog.request_stop();
        return run.watchdog_done.load();
    }
    // What the pipe thread, the tick thread, the starter thread and the ending share. Owned by a shared pointer that the starter thread
    // also holds, so that a starter that outlives the session (the ending gave up on it) still has its state.
    struct Shared {
        std::mutex mutex;
        std::condition_variable done_cv;
        std::unique_ptr<Run> run;
        std::vector<std::unique_ptr<Run>> retired;
        bool starting{false};      // the starter thread has not come back yet
        bool abort_start{false};   // a stop was asked while starting
        bool abandoned{false};     // the ending gave up on the starter: it starts nothing
        bool finished{false};      // every worker of `run` ended and was joined
        bool start_failure{false};
        bool block{false};
        bool closing{false};
    };

    const std::vector<std::string>& Aliases(){
        if(aliases_.empty()){
            try{aliases_=backend_.ReadRegisteredAliases();}
            catch(...){aliases_.clear();}
        }
        return aliases_;
    }

    // The reason a StartLive press is not allowed now, or nullptr when it is. The one place that judges it: state and press both ask.
    // Called with the mutex held.
    const char* StartRefusal(std::size_t registered){
        const auto& s=*shared_;
        if(s.closing)return kAgentReasonClosing;
        if(s.block)return kAgentReasonBlocked;
        if(registered!=kAgentLiveCameraCount)return kAgentReasonNotTwo;
        if(s.start_failure)return kAgentReasonAcknowledge;
        if(s.starting)return s.abort_start?kAgentReasonStopping:kAgentReasonStarting;
        if(s.run){
            if(s.finished)return kAgentReasonAcknowledge;
            return s.run->stopping?kAgentReasonStopping:kAgentReasonRunning;
        }
        return nullptr;
    }
    // The reason a StopLive press is not allowed now, or nullptr when it is. Called with the mutex held.
    const char* StopRefusal(){
        const auto& s=*shared_;
        if(s.closing)return kAgentReasonClosing;
        if(s.block)return kAgentReasonBlocked;
        if(s.starting)return s.abort_start?kAgentReasonStopping:nullptr;
        if(s.start_failure)return nullptr;
        if(!s.run)return kAgentReasonStopped;
        if(s.finished)return nullptr;
        return s.run->stopping?kAgentReasonStopping:nullptr;
    }

    static std::string SentenceFor(const std::wstring& text){
        std::string utf8=LiveUtf8FromUtf16(text);
        return IsValidWpdAgentText(utf8)?utf8:std::string(kAgentFailureGeneric);
    }

    // Called with the mutex held and a run present.
    WpdAgentCameraState StateOf(Camera& camera){
        if(camera.failed||shared_->run->watchdog_failed)return WpdAgentCameraState::Failed;
        if(camera.done)return WpdAgentCameraState::Stopped;
        if(shared_->run->stopping)return WpdAgentCameraState::Stopping;
        std::uint64_t frames;
        {std::lock_guard lock(camera.mutex);frames=camera.frames;}
        return frames>0?WpdAgentCameraState::Live:WpdAgentCameraState::Starting;
    }

    // Called with the mutex held.
    WpdAgentCameraStatus CameraStatus(std::size_t index,const std::string& alias){
        const auto& s=*shared_;
        WpdAgentCameraStatus status;
        status.alias=alias;
        if(s.block){
            status.state=WpdAgentCameraState::Failed;
            status.failure_text=kAgentFailureBlocked;
            return status;
        }
        if(s.start_failure){
            status.state=WpdAgentCameraState::Failed;
            status.failure_text=kAgentFailureDiscover;
            return status;
        }
        if(s.starting){
            status.state=s.abort_start?WpdAgentCameraState::Stopping:WpdAgentCameraState::Starting;
            return status;
        }
        if(!s.run||index>=s.run->cameras.size()||!s.run->cameras[index]||s.run->cameras[index]->alias!=alias)return status;
        Camera& camera=*s.run->cameras[index];
        status.state=StateOf(camera);
        std::uint64_t frames;
        Clock::time_point last;
        std::wstring reason;
        {std::lock_guard lock(camera.mutex);frames=camera.frames;last=camera.last;reason=camera.failure_status;}
        status.frame_count=static_cast<std::uint32_t>((std::min<std::uint64_t>)(frames,2147483647u));
        if(frames>0){
            const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-last).count();
            status.frame_age_ms=static_cast<std::uint32_t>((std::clamp<long long>)(age,0,2147483647));
        }
        if(status.state==WpdAgentCameraState::Failed)status.failure_text=SentenceFor(reason);
        return status;
    }

    // The press was allowed and `starting` is set: make the starter thread and return. The starter has its own copies of everything it
    // uses, so it needs nothing of the session that the session could lose.
    void BeginStart(const std::vector<std::string>& aliases){
        try{
            if(starter_&&starter_->joinable())starter_->join();  // the previous starter has come back (`starting` was false)
            starter_=std::make_unique<std::jthread>([shared=shared_,backend=backend_,aliases]()mutable{StartBodies(shared,std::move(backend),aliases);});
        }catch(...){
            {
                std::lock_guard lock(shared_->mutex);
                shared_->starting=false;
                shared_->block=true;
            }
            shared_->done_cv.notify_all();
            Log("live_start_failed=starter");
        }
    }

    // The COM apartment of a starter or watchdog thread, released only when initialization succeeds.
    class LiveThreadApartment final {
    public:
        LiveThreadApartment():status_(CoInitializeEx(nullptr,COINIT_MULTITHREADED)){}
        ~LiveThreadApartment(){if(SUCCEEDED(status_))CoUninitialize();}
        LiveThreadApartment(const LiveThreadApartment&)=delete;
        LiveThreadApartment& operator=(const LiveThreadApartment&)=delete;
        bool Ready() const noexcept{return SUCCEEDED(status_);}
    private:
        HRESULT status_;
    };

    static void WatchLiveCalls(Run& run,std::stop_token stop) noexcept {
        try{
            const LiveThreadApartment apartment;
            if(apartment.Ready()){
                while(!stop.stop_requested()){
                    for(auto& camera:run.cameras){
                        if(stop.stop_requested())break;
                        if(!camera)continue;  // a body that was not found has no camera
                        camera->CancelStalled();
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
            }else run.watchdog_failed=true;
        }catch(...){run.watchdog_failed=true;}
        if(run.watchdog_failed)run.stopping=true;
        run.watchdog_done=true;
    }

    // Whether what the look for the bodies found fits the registered aliases: both aliases are registered, at least one body was found, every
    // body has an id, and the bodies are a part of the registered aliases in their order (no alias twice, none that is not registered).
    // `slots[i]` is then the slot of the i-th body: its position among the registered aliases. A registered alias with no body is no
    // failure; its slot stays empty.
    static bool PlaceFoundBodies(const std::vector<std::string>& aliases,const std::vector<RegisteredCamera>& found,
        std::array<std::size_t,kAgentLiveCameraCount>& slots){
        if(aliases.size()!=kAgentLiveCameraCount||found.empty()||found.size()>kAgentLiveCameraCount)return false;
        std::size_t next=0;
        for(std::size_t index=0;index<found.size();++index){
            if(found[index].id.empty())return false;
            std::size_t slot=next;
            for(;slot<aliases.size()&&aliases[slot]!=found[index].alias;++slot){}
            if(slot>=aliases.size())return false;
            slots[index]=slot;
            next=slot+1;
        }
        return true;
    }

    // The starter thread: looks for the bodies (no mutex held), then, under the mutex, makes the session or notes why it could not. Unless
    // the ending or a stop press came meanwhile: then it starts nothing.
    static void StartBodies(std::shared_ptr<Shared> shared,Backend backend,std::vector<std::string> aliases){
        std::vector<RegisteredCamera> found;
        bool discovered=false;
        // The cause of a failed look, as one of the fixed words of LiveLookRefusalWord. Only this word is kept of a refusal: the text of an
        // exception is never read.
        LiveLookRefusal refusal=LiveLookRefusal::Other;
        {
            // Looking for the bodies goes through COM, and this thread is new: it takes the multithreaded apartment here and gives it
            // back before the mutex is taken, whichever way this block ends.
            const LiveThreadApartment apartment;
            if(apartment.Ready()){
                try{found=backend.Discover();discovered=true;}
                catch(const LiveLookRefused& refused){refusal=refused.reason;}
                catch(...){}
            }
        }
        std::unique_lock lock(shared->mutex);
        auto& s=*shared;
        const auto end=[&]{
            s.starting=false;
            lock.unlock();
            s.done_cv.notify_all();
        };
        try{
            if(s.abandoned){end();return;}
            if(s.closing||s.abort_start){
                s.abort_start=false;
                Log("live_start_cancelled=1");
                end();
                return;
            }
            std::array<std::size_t,kAgentLiveCameraCount> slots{};
            const bool matches=discovered&&PlaceFoundBodies(aliases,found,slots);
            if(!matches){
                s.start_failure=true;
                // A look that found bodies which do not fit the aliases is a placement failure; otherwise the cause is the look's own.
                Log(std::string("live_start_failed=bodies reason=")+LiveLookRefusalWord(discovered?LiveLookRefusal::Placement:refusal));
                end();
                return;
            }
            const std::size_t present=found.size();
            auto run=std::make_unique<Run>();
            // The workers of one pair wait for each other before the Live starts: the count is the bodies that are there.
            run->shared.camera_count=present;
            try{
                for(std::size_t index=0;index<present;++index){
                    run->cameras[slots[index]]=std::make_unique<Camera>(run->shared,found[index].alias,found[index].id);
                }
                for(std::size_t slot=0;slot<kAgentLiveCameraCount;++slot)
                    if(!run->cameras[slot])run->absent.push_back(aliases[slot]);
                run->watchdog=std::jthread([state=run.get()](std::stop_token stop){WatchLiveCalls(*state,stop);});
            }catch(...){
                // No thread has started. Keep the incomplete run until the blocked session ends.
                s.retired.push_back(std::move(run));
                s.block=true;
                Log("live_start_failed=workers");
                end();
                return;
            }
            s.run=std::move(run);
            s.finished=false;
            std::size_t started=0;
            try{
                // A slot with no camera has no worker: the stages of the shutdown wait for one worker less, told before any worker runs.
                for(std::size_t slot=0;slot<kAgentLiveCameraCount;++slot)
                    if(!s.run->cameras[slot])s.run->shutdown.MissingWorker();
                for(;started<present;++started){
                    Camera* camera=s.run->cameras[slots[started]].get();
                    s.run->workers[slots[started]]=std::jthread([camera]{camera->Run();});
                }
                std::string line="live_session_started cameras="+std::to_string(present);
                for(std::size_t index=0;index<s.run->absent.size();++index)line+=(index==0?" absent=":",")+s.run->absent[index];
                Log(line);
            }catch(...){
                // A worker that started may already be in WPD. Let the bounded close path wait for it.
                s.run->stopping=true;
                for(std::size_t missing=started;missing<present;++missing){
                    if(started!=0)s.run->shutdown.MissingWorker();
                    s.run->cameras[slots[missing]]->done=true;
                }
                s.block=true;
                Log("live_start_failed=workers");
            }
            end();
        }catch(...){
            if(lock.owns_lock()){
                s.block=true;
                end();
            }
        }
    }

    // The StopLive press, judged allowed, with the mutex held: cancel a start under way, ask the workers to stop, or, when nothing runs any
    // more, drop what is left of a failure.
    void EndOrAcknowledge(){
        auto& s=*shared_;
        if(s.starting){
            s.abort_start=true;
            Log("live_stop_requested=1");
            return;
        }
        if(s.start_failure){
            s.start_failure=false;
            Log("live_failure_acknowledged=1");
            return;
        }
        if(s.run&&s.finished){
            s.run.reset();
            s.finished=false;
            Log("live_failure_acknowledged=1");
            return;
        }
        if(s.run){
            s.run->stopping=true;
            Log("live_stop_requested=1");
        }
    }

    // The camera workers and watchdog have reached their ends, so the joins under the session mutex wait for no WPD calls.
    void Finish(){
        auto& s=*shared_;
        JoinLiveCameras(s.run->workers);
        if(s.run->watchdog.joinable())s.run->watchdog.join();
        LiveCamerasSummaryPresent(s.run->cameras,false,
            [](const Camera& camera){return camera.alias+" frames="+std::to_string(camera.frames)+" failed="+(camera.failed?"1":"0");},
            [](const Camera& camera){return !camera.failed;},
            [](const std::string& line){Log(line);});
        // `closing` is not passed on: a session is closed or not whatever the host is doing, and the host's own flag is judged by this class.
        // A slot with no camera was never opened, so it is closed.
        const bool closed=LiveCamerasStoppedAndClosedPresent(s.run->cameras,true,false,false,false);
        bool any_failed=s.run->watchdog_failed;
        for(const auto& camera:s.run->cameras)any_failed=any_failed||(camera&&camera->failed);
        s.finished=true;
        if(!closed){
            s.block=true;
            Log("live_session_finished closed=0");
            return;
        }
        Log(std::string("live_session_finished closed=1 failed=")+(any_failed?"1":"0"));
        if(!any_failed){
            s.run.reset();
            s.finished=false;
        }
    }

    // The run still owns its threads and cameras. The host must end with the lease held because cleanup could not be confirmed.
    void Abandon(){
        auto& s=*shared_;
        s.run->watchdog.request_stop();
        (void)s.run.release();
        s.finished=false;
        s.block=true;
        Log("live_session_abandoned=1");
    }

    Backend backend_;
    const std::chrono::milliseconds close_budget_;
    std::vector<std::string> aliases_;  // used by the thread that calls the session (the pipe thread) only
    std::shared_ptr<Shared> shared_;
    std::unique_ptr<std::jthread> starter_;
};
