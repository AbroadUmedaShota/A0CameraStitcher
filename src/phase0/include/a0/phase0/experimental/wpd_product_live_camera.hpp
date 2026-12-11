// The camera of the product camera agent: the Live worker of one body (LiveCameraCore) with the one send port of the product Live View path.
//
// Send is the only place in this camera that calls SendCommand, and every request reaches it through the product Live View send gate
// (wpd_product_live_gate.hpp). The gate is a member of the camera, held by value, and a new camera (a new session) has a new gate. This
// header includes none of the development preview's headers: no development allowlist, no AF or focus drive, no probe, no settings,
// no still capture, no diagnostic mode and no test replacement. The identity map is found by AgentIdentityMapPath alone.
//
// Included inside the anonymous namespace of the host's main file, after wpd_live_camera_core.hpp, and after the host included at file
// scope: wpd_product_live_gate.hpp, wpd_agent_paths.hpp and <atomic>, <cstdint>, <filesystem>, <mutex>, <optional>, <span>, <string>,
// <thread>, <vector>.
struct ProductLiveCamera final:LiveCameraCore<ProductLiveCamera> {
    ProductLiveCamera(LivePairShared& shared,std::string camera_alias,std::wstring camera_id):
        LiveCameraCore<ProductLiveCamera>(shared,std::move(camera_alias),std::move(camera_id)){}
    // The send port. In this order: the caller is this camera's worker thread; the I/O lock is taken; the session is open, the request has
    // an admitted shape, the deadline and the stop request allow it; the gate admits it (called last, with the request alone); the
    // request is sent at once; the reply goes to the gate. If the send throws, the gate is told that it failed.
    WpdLiveViewExchange Send(IPortableDeviceValues* request){
        if(!CallerIsWorker())throw std::runtime_error("the product Live path sends from the thread of its own worker only");
        std::lock_guard io_lock(wpd_io_mutex);
        const auto shape=ClassifyProductLiveRequest(request);
        ComPtr<IPortableDevice> current;
        {std::lock_guard lock(mutex);current=device;}
        if(!shape || !opened || closed || !current)Refuse("WPD request not admitted: no open session or not a request of the product Live path");
        const bool cleanup=shape->operation==ProductLiveOperation::EndTransfer || shape->operation==ProductLiveOperation::Stop;
        if(!cleanup && Clock::now()>=send_deadline)Refuse("WPD request not admitted: deadline passed");
        if(stopping && (shape->operation==ProductLiveOperation::Start || shape->operation==ProductLiveOperation::Frame))
            Refuse("WPD request not admitted: stop requested");
        if(!gate_.Admit(request))Refuse("WPD request not admitted by the product Live View gate");
        ProductLiveSendGuard guard{*this};
        {std::lock_guard lock(mutex);busy=true;busy_since=Clock::now();cancelled=false;}
        if(shape->operation==ProductLiveOperation::Frame)frame_dispatched=true;
        const bool control=shape->operation==ProductLiveOperation::Start || shape->operation==ProductLiveOperation::Stop;
        if(control)Log(alias+(shape->operation==ProductLiveOperation::Start?" transport_control_dispatch_begin=1 opcode=0x9201":
            " transport_control_dispatch_begin=1 opcode=0x9202"));
        WpdLiveViewExchange reply;reply.status=current->SendCommand(0,request,&reply.results);
        {std::lock_guard lock(mutex);busy=false;}
        guard.Answered(reply);
        const auto outcome=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),false);
        if(!outcome.Ok()){
            std::ostringstream event;event<<alias<<" transport_command_failed=1 operation="<<static_cast<int>(shape->operation)
                <<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(outcome.dispatch_status)
                <<" command=0x"<<static_cast<unsigned long>(outcome.command_status)<<" mtp=0x"<<outcome.mtp_response
                <<" error="<<std::dec<<static_cast<int>(outcome.error);Log(event.str());
        }
        return reply;
    }
    // The newest frame that passed the decode: the JPEG bytes that the decoder was given and accepted, the number of the frame (the count
    // of decoded frames when it was stored) and the size of its pixels. It is the only way a frame leaves the camera; the agent hands on
    // nothing that did not pass the decode.
    struct DecodedJpeg {std::vector<unsigned char> bytes;std::uint64_t number{};UINT width{},height{};};
    // A copy of the newest decoded frame, taken under the camera's lock. Empty until the first frame has been decoded and stored.
    std::optional<DecodedJpeg> LatestJpeg(){std::lock_guard lock(mutex);return latest_;}
    // What the common core asks of the product camera. The product camera has nothing to do between frames and in the cleanup-only run.
    std::filesystem::path IdentityMapPath() const {return AgentIdentityMapPath();}
    bool RunCleanupOnly(){return false;}
    void BetweenFrames(){}
    void OnTransferFailed(const WpdLiveViewTransferResult&){}
    void OnTransferEnded(){}
    // Called by the worker after the decode of this frame succeeded: keeps the bytes that were decoded (the worker's own copy).
    void OnFrame(std::span<const unsigned char> payload,const Pixels& decoded){
        const auto jpeg=D810PreviewJpeg(payload);
        pending_.bytes.assign(jpeg.begin(),jpeg.end());pending_.width=decoded.width;pending_.height=decoded.height;
    }
    void OnFirstFrameLocked(){}
    // Called by the worker after the frame was counted: publishes the kept bytes together with the number that the count reached.
    void OnFrameStored(const std::optional<D810LevelSample>&){
        std::lock_guard lock(mutex);
        pending_.number=frames;latest_=std::move(pending_);pending_=DecodedJpeg{};
    }
    void OnLoopEnd(){}
    void OnWorkerEnd(){}
private:
    // Tells the gate how a request that it admitted ended: Answered(reply) when the body answered, or, when the scope is left without
    // that (the send threw), TransportFailed. Exactly one of the two, on every path.
    struct ProductLiveSendGuard {
        explicit ProductLiveSendGuard(ProductLiveCamera& owner):owner_(owner){}
        ProductLiveSendGuard(const ProductLiveSendGuard&)=delete;
        ProductLiveSendGuard& operator=(const ProductLiveSendGuard&)=delete;
        ~ProductLiveSendGuard(){
            if(answered_)return;
            {std::lock_guard lock(owner_.mutex);owner_.busy=false;}
            owner_.gate_.TransportFailed();
        }
        void Answered(const WpdLiveViewExchange& reply){answered_=true;owner_.gate_.Observe(reply);}
    private:
        ProductLiveCamera& owner_;
        bool answered_{};
    };
    // The first thread that sends is the worker of this camera (the common core sends from its own worker only). Any other thread is refused.
    bool CallerIsWorker(){
        std::thread::id none{};
        const auto self=std::this_thread::get_id();
        return worker_thread_.compare_exchange_strong(none,self) || none==self;
    }
    [[noreturn]] void Refuse(const char* reason){
        if(stopping)admission_cancelled=true;
        throw std::runtime_error(reason);
    }
    WpdProductLiveGate gate_;
    std::atomic<std::thread::id> worker_thread_{std::thread::id{}};
    DecodedJpeg pending_;                // written by the worker alone
    std::optional<DecodedJpeg> latest_;  // guarded by `mutex`
};
