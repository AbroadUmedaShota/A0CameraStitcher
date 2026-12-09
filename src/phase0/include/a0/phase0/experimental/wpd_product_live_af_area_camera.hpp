// The camera of the product camera agent in the build with A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON and the move of the AF frame: the camera
// of wpd_product_live_focus_camera.hpp with the move of the AF frame added. Everything below that is not about the AF frame is the same as
// there and in wpd_product_live_camera.hpp; change the three together.
//
// What is added: the words of the AF frame are read from the header of each decoded frame and kept (the newest, and the newest eight frames
// with their number and picture size, so that a click can name the frame it was made on); one reservation of the focus turn can be the move
// of the AF frame (ProductLiveAfAreaStep runs it between two frames, before a focus press); its result is kept; and the one send statement
// chooses between the three admissions of the gate. Send is still the only place in this camera that calls SendCommand.
//
// Send is the only place in this camera that calls SendCommand. Every request reaches it through the product Live View send gate
// (wpd_product_live_gate.hpp): the ordinary requests through Admit, the one focus drive of a press through AdmitFocus, the one request of an
// AF frame move through AdmitAfArea, in the same statement, right before the send guard and the one SendCommand. The gate is a member of
// the camera, held by value, and a new camera (a new session) has a new gate. The turn is a member too, made with the gate, so the turn
// lives and ends with this opened camera.
// This header includes none of the development preview's headers: no development allowlist, no probe, no settings, no still capture, no
// diagnostic mode and no test replacement. The identity map is found by AgentIdentityMapPath alone.
//
// Included inside the anonymous namespace of the host's main file, after wpd_live_camera_core.hpp, and after the host included at file
// scope: wpd_product_live_gate.hpp, wpd_product_live_focus.hpp, wpd_product_live_af_area.hpp, wpd_agent_paths.hpp and <atomic>, <cstdint>,
// <filesystem>, <mutex>, <optional>, <span>, <string>, <thread>, <vector>.
struct ProductLiveCamera final:LiveCameraCore<ProductLiveCamera> {
    ProductLiveCamera(LivePairShared& shared,std::string camera_alias,std::wstring camera_id):
        LiveCameraCore<ProductLiveCamera>(shared,std::move(camera_alias),std::move(camera_id)){}
    // The send port. In this order: the caller is this camera's worker thread; the I/O lock is taken; the session is open, the request has
    // an admitted shape (or, for the drive of a focus press or the move of the AF frame, this camera's own turn and no ordinary shape), the
    // deadline and the stop request allow it; the gate admits it (called last: Admit with the request alone, AdmitFocus or AdmitAfArea with
    // this camera's turn, which spends the reservation); the request is sent at once; the reply goes to the gate. If the send throws, the
    // gate is told that it failed.
    WpdLiveViewExchange Send(IPortableDeviceValues* request,ProductLiveFocusTurn* focus=nullptr,bool af_area=false){
        if(!CallerIsWorker())throw std::runtime_error("the product Live path sends from the thread of its own worker only");
        std::lock_guard io_lock(wpd_io_mutex);
        const auto shape=ClassifyProductLiveRequest(request);
        const bool drive=focus!=nullptr;
        ComPtr<IPortableDevice> current;
        {std::lock_guard lock(mutex);current=device;}
        if((drive?(shape.has_value() || focus!=&focus_turn_):!shape) || !opened || closed || !current)
            Refuse("WPD request not admitted: no open session or not a request of the product Live path",drive);
        const bool cleanup=shape && (shape->operation==ProductLiveOperation::EndTransfer || shape->operation==ProductLiveOperation::Stop);
        if(!cleanup && Clock::now()>=send_deadline)Refuse("WPD request not admitted: deadline passed",drive);
        if(stopping && (drive || shape->operation==ProductLiveOperation::Start || shape->operation==ProductLiveOperation::Frame))
            Refuse("WPD request not admitted: stop requested",drive);
        if(drive?(af_area?!gate_.AdmitAfArea(*focus,request,Clock::now()):!gate_.AdmitFocus(*focus,request,Clock::now())):!gate_.Admit(request))Refuse("WPD request not admitted by the product Live View gate",drive);
        ProductLiveSendGuard guard{*this};
        {std::lock_guard lock(mutex);busy=true;busy_since=Clock::now();cancelled=false;}
        if(shape && shape->operation==ProductLiveOperation::Frame)frame_dispatched=true;
        const bool control=shape && (shape->operation==ProductLiveOperation::Start || shape->operation==ProductLiveOperation::Stop);
        if(control)Log(alias+(shape->operation==ProductLiveOperation::Start?" transport_control_dispatch_begin=1 opcode=0x9201":
            " transport_control_dispatch_begin=1 opcode=0x9202"));
        if(drive)Log(alias+(af_area?" af_area_dispatch_begin=1":" focus_dispatch_begin=1"));
        WpdLiveViewExchange reply;reply.status=current->SendCommand(0,request,&reply.results);
        {std::lock_guard lock(mutex);busy=false;}
        guard.Answered(reply);
        const auto outcome=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),false);
        if(!outcome.Ok()){
            std::ostringstream event;event<<alias<<" transport_command_failed=1 operation="<<(shape?static_cast<int>(shape->operation):-1)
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
    // The turn of this camera, for the session's focus entrance (wpd_product_live_focus_session.hpp) and the entrance of the AF frame move
    // (wpd_product_live_af_area_session.hpp). Reserve and View only.
    ProductLiveFocusTurn& FocusTurn(){return focus_turn_;}
    // What the common core asks of the product camera.
    std::filesystem::path IdentityMapPath() const {return AgentIdentityMapPath();}
    bool RunCleanupOnly(){return false;}
    // Between two frames: a reserved press runs, then the turn is taken for the next frame before its BEGIN.
    void BetweenFrames(){(void)ProductLiveFocusBetweenFrames(focus_turn_,*this);}
    void OnTransferFailed(const WpdLiveViewTransferResult&){focus_turn_.EndFrame(std::nullopt);}
    // The END of the frame was confirmed: the turn is given back before the decode, so a press can be reserved while the frame is decoded,
    // and a press made during this transfer becomes pending for the next BetweenFrames.
    void OnTransferEnded(){focus_turn_.TransferEnded();}
    // Called by the worker after the decode of this frame succeeded: keeps the bytes that were decoded (the worker's own copy) and the words
    // of the AF frame of its header, valid for the size of the picture that was decoded.
    void OnFrame(std::span<const unsigned char> payload,const Pixels& decoded){
        const auto jpeg=D810PreviewJpeg(payload);
        pending_.bytes.assign(jpeg.begin(),jpeg.end());pending_.width=decoded.width;pending_.height=decoded.height;
        pending_af_words_=D810PreviewAfWords(payload);
        pending_af_reject_=D810AfReject::ImageSize;
        pending_af_=D810PreviewAfFrame(payload,decoded.width,decoded.height,&pending_af_reject_);
    }
    void OnFirstFrameLocked(){}
    // Called by the worker after the frame was counted: publishes the kept bytes together with the number that the count reached, and the
    // header of that frame with it. The turn learns the time of this decoded frame: a press is reserved only while the newest decoded frame
    // is fresh.
    void OnFrameStored(const std::optional<D810LevelSample>&){
        const auto stored=Clock::now();
        {
            std::lock_guard lock(mutex);
            pending_.number=frames;
            af_.frame=pending_af_;af_.frame_at=stored;af_.reject=pending_af_reject_;
            af_frames_.push_back(ProductLiveAfAreaFrame{frames,pending_.width,pending_.height,pending_af_,stored});
            if(af_frames_.size()>kAfAreaFrameHistory)af_frames_.erase(af_frames_.begin());
            latest_=std::move(pending_);pending_=DecodedJpeg{};
        }
        focus_turn_.FrameDecoded(Clock::now());
        if(af_.log.ShouldLog(pending_af_words_,pending_af_reject_,stored))Log(alias+" "+DescribeD810AfWords(pending_af_words_,pending_af_reject_));
    }
    // The worker leaves its loop (a stop, a failure, the end): the turn is discarded before the Live View is stopped.
    void OnLoopEnd(){focus_turn_.Retire();}
    void OnWorkerEnd(){focus_turn_.Retire();}
    // What the turn asks of the worker (ProductLiveFocusWorker). Each runs on this camera's worker thread, between two frames.
    std::optional<DWORD> FocusReady(Clock::time_point deadline){
        send_deadline=deadline;
        DWORD completion{};
        if(!WaitReady(deadline,&completion))return {};
        return completion;
    }
    DWORD FocusMode(Clock::time_point deadline){return ReadPreviewProperty(0xd061,false,deadline);}
    std::optional<WpdLiveViewCommandResult> FocusDrive(WpdValues request,Clock::time_point deadline){
        send_deadline=deadline;
        WpdLiveViewExchange reply;
        try{reply=Send(request.Get(),&focus_turn_);}
        catch(const ProductLiveFocusRefused&){Log(alias+" focus_dispatch_refused=1");return {};}
        const auto result=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),true);
        std::ostringstream event;event<<alias<<" focus_reply error="<<static_cast<int>(result.error)
            <<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.dispatch_status)<<" command=0x"
            <<static_cast<unsigned long>(result.command_status)<<" mtp=0x"<<result.mtp_response;Log(event.str());
        return result;
    }
    // A press whose result is not known stops both cameras through the flag they share. This camera fails; nothing starts again by itself.
    void FocusStopPair(){
        {std::lock_guard lock(mutex);failure_status=LiveFocusText(LiveFocusAction::AutoFocus,{LiveFocusResult::Uncertain});}
        Log(alias+" focus_uncertain=1 pair_stopping=1");
        failed=true;stopping=true;
    }
    bool FocusStopping() const {return stopping.load();}

    // ---- The move of the AF frame ----------------------------------------------------------------------------------------------------
    // The newest eight frames are kept, so that a click names the frame it was made on and the Agent can still convert it a moment later.
    static constexpr std::size_t kAfAreaFrameHistory=8;
    // What the camera keeps about the AF frame, in one piece under the camera's lock (the throttle of the log is the worker's alone).
    ProductLiveAfAreaKept AfAreaView(){
        std::lock_guard lock(mutex);
        ProductLiveAfAreaKept kept;
        kept.frame=af_.frame;kept.frame_at=af_.frame_at;kept.reject=af_.reject;kept.request=af_.request;
        if(!af_frames_.empty())kept.newest=af_frames_.back();
        kept.result=af_result_;kept.end=af_end_;
        return kept;
    }
    // The kept frame with this number, when it is one of the newest eight.
    std::optional<ProductLiveAfAreaFrame> AfAreaFrameNumbered(std::uint64_t number){
        std::lock_guard lock(mutex);
        for(auto at=af_frames_.rbegin();at!=af_frames_.rend();++at)if(at->number==number)return *at;
        return {};
    }
    // A move was reserved for this position: the red outline follows it, and the result of the move before is not this one's.
    void AfAreaRequested(const LiveAfPoint& point,std::chrono::steady_clock::time_point now){
        std::lock_guard lock(mutex);
        af_.request=LiveAfMark{point.x,point.y,point.width,point.height,now};
        af_result_.reset();af_end_.reset();
    }
    // What the move needs of the worker (ProductLiveAfAreaWorker). Each runs on this camera's worker thread, between two frames.
    std::optional<DWORD> AfAreaReady(Clock::time_point deadline){return FocusReady(deadline);}
    DWORD AfAreaMode(Clock::time_point deadline){return FocusMode(deadline);}
    std::optional<LiveAfBounds> AfAreaBounds(){
        std::lock_guard lock(mutex);
        return LiveAfBoundsFrom(af_.frame,af_.frame_at);
    }
    std::optional<WpdLiveViewExchange> AfAreaDrive(IPortableDeviceValues* request,Clock::time_point deadline){
        send_deadline=deadline;
        WpdLiveViewExchange reply;
        try{reply=Send(request,&focus_turn_,true);}
        catch(const ProductLiveFocusRefused&){Log(alias+" af_area_dispatch_refused=1");return {};}
        const auto result=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),true);
        std::ostringstream event;event<<alias<<" af_area_reply error="<<static_cast<int>(result.error)
            <<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.dispatch_status)<<" command=0x"
            <<static_cast<unsigned long>(result.command_status)<<" mtp=0x"<<result.mtp_response;Log(event.str());
        return reply;
    }
    void AfAreaFinished(const LiveAfResult& result,ProductLiveAfAreaEnd end){
        {std::lock_guard lock(mutex);af_result_=result;af_end_=end;}
        Log(alias+" af_area_end="+std::to_string(static_cast<int>(end)));
    }
    // A move whose result is not known stops both cameras through the flag they share. This camera fails; nothing starts again by itself.
    void AfAreaStopPair(){
        {
            std::lock_guard lock(mutex);
            failure_status=LiveAfResultText(LiveAfResult{LiveAfOutcome::Uncertain});
            // An exception that left the move after the request may have been sent ends it here without a result of the flow.
            if(!af_result_ || af_result_->outcome!=LiveAfOutcome::Uncertain)af_result_=LiveAfResult{LiveAfOutcome::Uncertain};
            af_end_=ProductLiveAfAreaEnd::Uncertain;
        }
        Log(alias+" af_area_uncertain=1 pair_stopping=1");
        failed=true;stopping=true;
    }
    bool AfAreaStopping() const {return stopping.load();}
    // The step that the shared worker step (ProductLiveFocusBetweenFrames) calls first: a reserved move runs here, a focus press does not.
    void AfAreaBetweenFrames(){(void)ProductLiveAfAreaStep(focus_turn_,*this);}
private:
    // The send port refused the drive of a press or a move before it reached the camera: the reservation was spent and nothing was sent.
    struct ProductLiveFocusRefused {};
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
    [[noreturn]] void Refuse(const char* reason,bool drive){
        if(stopping)admission_cancelled=true;
        if(drive)throw ProductLiveFocusRefused{};
        throw std::runtime_error(reason);
    }
    WpdProductLiveGate gate_;
    ProductLiveFocusTurn focus_turn_{gate_};
    std::atomic<std::thread::id> worker_thread_{std::thread::id{}};
    DecodedJpeg pending_;                // written by the worker alone
    std::optional<DecodedJpeg> latest_;  // guarded by `mutex`
    std::optional<D810AfHeader> pending_af_,pending_af_words_; // written by the worker alone
    D810AfReject pending_af_reject_{D810AfReject::ImageSize};  // written by the worker alone
    LiveAfState af_;                     // guarded by `mutex`, except its `log`, which the worker alone touches
    std::vector<ProductLiveAfAreaFrame> af_frames_; // the newest kAfAreaFrameHistory frames, oldest first; guarded by `mutex`
    std::optional<LiveAfResult> af_result_;           // guarded by `mutex`
    std::optional<ProductLiveAfAreaEnd> af_end_;      // guarded by `mutex`
};
// The shared worker step runs a reservation of the move of the AF frame only when the worker has the step: without it the frames would wait
// for a reservation that no one runs.
static_assert(ProductLiveAfAreaWorker<ProductLiveCamera>,"the camera must give the move of the AF frame what ProductLiveAfAreaWorker asks");
