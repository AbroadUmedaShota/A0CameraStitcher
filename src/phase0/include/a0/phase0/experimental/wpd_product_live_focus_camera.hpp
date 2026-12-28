// The camera of the product camera agent in the build with A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON: the camera of
// wpd_product_live_camera.hpp with one focus press per operator press (AF, or one fixed fine step near or far). The standard build reads
// wpd_product_live_camera.hpp instead and none of this file. Everything below that is not about focus is the same as there; change the
// two together.
//
// Send is the only place in this camera that calls SendCommand. Every request reaches it through the product Live View send gate
// (wpd_product_live_gate.hpp): the ordinary requests through Admit, the one focus drive of a press through AdmitFocus, in the same
// statement, right before the send guard and the one SendCommand. The gate is a member of the camera, held by value, and a new camera (a
// new session) has a new gate. The focus turn is a member too, made with the gate, so the turn lives and ends with this opened camera.
// This header includes none of the development preview's headers: no development allowlist, no AF frame move, no probe, no settings, no
// still capture, no diagnostic mode and no test replacement. The identity map is found by AgentIdentityMapPath alone.
//
// The camera can lend its open session to a still capture (wpd_product_live_loan.hpp; this camera and the camera with the move of the AF
// frame have it, the standard camera does not). The loan word is a member, held by value. The worker holds at the frame boundary
// (LiveLoanHold) and sends nothing while it holds; the borrower sends through its own port, not through Send. Send is unchanged by the
// loan and stays the only place in this camera that calls SendCommand.
//
// Included inside the anonymous namespace of the host's main file, after wpd_live_camera_core.hpp, and after the host included at file
// scope: wpd_product_live_gate.hpp, wpd_product_live_focus.hpp (which reads wpd_product_live_loan.hpp), wpd_agent_paths.hpp and <atomic>,
// <chrono>, <cstdint>, <filesystem>, <mutex>, <optional>, <span>, <string>, <thread>, <vector>.
struct ProductLiveCamera final:LiveCameraCore<ProductLiveCamera> {
    ProductLiveCamera(LivePairShared& shared,std::string camera_alias,std::wstring camera_id):
        LiveCameraCore<ProductLiveCamera>(shared,std::move(camera_alias),std::move(camera_id)){}
    // The send port. In this order: the caller is this camera's worker thread; the I/O lock is taken; the session is open, the request has
    // an admitted shape (or, for the drive of a focus press, this camera's own turn and no ordinary shape), the deadline and the stop
    // request allow it; the gate admits it (called last: Admit with the request alone, or AdmitFocus with this camera's turn, which spends
    // the press); the request is sent at once; the reply goes to the gate. If the send throws, the gate is told that it failed.
    WpdLiveViewExchange Send(IPortableDeviceValues* request,ProductLiveFocusTurn* focus=nullptr){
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
        if(drive?!gate_.AdmitFocus(*focus,request,Clock::now()):!gate_.Admit(request))Refuse("WPD request not admitted by the product Live View gate",drive);
        ProductLiveSendGuard guard{*this};
        {std::lock_guard lock(mutex);busy=true;busy_since=Clock::now();cancelled=false;}
        if(shape && shape->operation==ProductLiveOperation::Frame)frame_dispatched=true;
        const bool control=shape && (shape->operation==ProductLiveOperation::Start || shape->operation==ProductLiveOperation::Stop);
        if(control)Log(alias+(shape->operation==ProductLiveOperation::Start?" transport_control_dispatch_begin=1 opcode=0x9201":
            " transport_control_dispatch_begin=1 opcode=0x9202"));
        if(drive)Log(alias+" focus_dispatch_begin=1");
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
    // The turn of this camera, for the session's focus entrance (wpd_product_live_focus_session.hpp). Reserve and View only.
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
    // Called by the worker after the decode of this frame succeeded: keeps the bytes that were decoded (the worker's own copy).
    void OnFrame(std::span<const unsigned char> payload,const Pixels& decoded){
        const auto jpeg=D810PreviewJpeg(payload);
        pending_.bytes.assign(jpeg.begin(),jpeg.end());pending_.width=decoded.width;pending_.height=decoded.height;
    }
    void OnFirstFrameLocked(){}
    // Called by the worker after the frame was counted: publishes the kept bytes together with the number that the count reached. The
    // turn learns the time of this decoded frame: a press is reserved only while the newest decoded frame is fresh.
    void OnFrameStored(const std::optional<D810LevelSample>&){
        {
            std::lock_guard lock(mutex);
            pending_.number=frames;latest_=std::move(pending_);pending_=DecodedJpeg{};
        }
        focus_turn_.FrameDecoded(Clock::now());
    }
    // The worker leaves its loop (a stop, a failure, the end): the turn is discarded before the Live View is stopped, and the loan word is
    // retired, so this camera is not asked to hold and is not lent again. A session that is lent is not stopped under its borrower: the
    // worker waits for the return (the hold step never leaves while the session is lent, so this wait is a second guard).
    void OnLoopEnd(){focus_turn_.Retire();while(!loan_.RetireUnlessLent())std::this_thread::sleep_for(kProductLiveLoanPoll);}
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

    // ---- The loan of the open session to a still capture (wpd_product_live_loan.hpp) ------------------------------------------------
    // The word that says who may send to this camera's session. The host asks for the hold, lends and releases; the worker answers and
    // retires it. Any thread.
    ProductLiveLoan& Loan(){return loan_;}
    // What the worker read of the Live View status of the body (0xD1A2) right before it parked for the hold request that it answered
    // last (Unread when it answered without a read of its own). Any thread; it belongs to the request once the word says Held.
    ProductLiveLoanBefore LoanBefore() const {return loan_before_.load();}
    // The identity that was read from this session when it was opened and that matched the registered alias; empty before that. A
    // borrower compares it with the identity that is registered now, without a read on the session. It is never written to a log.
    std::string OpenedIdentity(){std::lock_guard lock(mutex);return opened_identity;}
    // The open session for its borrower, copied under the camera's lock. Empty when the session is not open (not opened yet, closed, or
    // given up at the close). The borrower may send through it only while this camera's word is lent to its token.
    ComPtr<IPortableDevice> LoanDevice(){std::lock_guard lock(mutex);if(!opened || closed)return {};return device;}
    // The hold step, called by the shared worker step on this camera's worker thread right after the turn was taken for the next frame,
    // before that frame's BEGIN. Without a hold request it is one atomic load. With one, the Live View status is read once through the
    // ordinary send port, the worker answers and then sends nothing: until the host releases the session (the next frame is fetched), or
    // until the pair stops (the word is retired and the worker's loop ends by its one Stop and its Close). While the session is lent the
    // worker waits for the return, also when the pair stops. A status read that fails on the way to the body is a failure of this camera,
    // as a frame that fails; a status read that the body itself refuses is taken as "not on" (LoanLiveStatus below), so the capture of
    // that press is taken with closed sessions and is not lost.
    // A stop that arrives during the status read does not cut the read short (its second argument): a read that was begun is ended, so
    // a stop is not turned into a failure of this camera; the stop is seen right after it.
    void LiveLoanHold(){
        const auto end=ProductLiveLoanHold(loan_,loan_before_,[this]{return stopping.load();},[this]{return LoanLiveStatus();});
        if(end!=ProductLiveLoanHoldEnd::NotAsked)Log(alias+" live_loan_end="+ProductLiveLoanHoldEndName(end));
    }
    // The one read of the Live View status for the hold. A body that answers the read with a response code other than "OK" did not say
    // that its Live View is on: the answer is "not on" (0), the worker parks, and the session is not lent. Every other failed read leaves
    // as before.
    unsigned long LoanLiveStatus(){
        try{return ReadPreviewProperty(0xd1a2,true);}
        catch(const PreviewPropertyRejected&){Log(alias+" live_loan_status_rejected=1");return 0UL;}
    }
private:
    // The send port refused the drive of a press before it reached the camera: the press was spent and nothing was sent.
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
    ProductLiveLoan loan_;               // who may send to this session; held by value, it lives and ends with this opened camera
    std::atomic<ProductLiveLoanBefore> loan_before_{ProductLiveLoanBefore::Unread}; // written by the worker alone
    DecodedJpeg pending_;                // written by the worker alone
    std::optional<DecodedJpeg> latest_;  // guarded by `mutex`
};
