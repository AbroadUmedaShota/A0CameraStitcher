// AF frame of the development preview (#426), Camera side. Included after Camera, inside the
// anonymous namespace of wpd_dual_preview_main.cpp: it holds out-of-class members of Camera so that
// the camera struct itself only declares them.

// Worker thread, once per decoded frame. Reads the AF frame words of the frame header and keeps them
// when they are usable as a coordinate space; otherwise the frame is unknown and nothing is drawn.
// Sends no command.
void DevPreviewCamera::UpdateAfFrame(std::span<const unsigned char> payload,unsigned width,unsigned height){
    const auto words=D810PreviewAfWords(payload);
    D810AfReject reason{};
    const auto frame=D810PreviewAfFrame(payload,width,height,&reason);
    const auto now=Clock::now();
    {std::lock_guard lock(mutex);af.frame=frame;af.frame_at=now;af.reject=reason;
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        af_words_last=words;af_reject_last=reason; // for the line before and after the probe shot
#endif
    }
    if(af.log.ShouldLog(words,reason,now))Log(alias+" "+DescribeD810AfWords(words,reason));
}

// Stage 2. The only route for 0x9205: Dispatch() refuses it because AllowedD810PreviewRequest does not
// list it. Same I/O discipline as Dispatch: the shared WPD mutex, session ownership, stop request and
// the deadline are checked under it, and a result that is not clean is logged once.
WpdLiveViewExchange DevPreviewCamera::DispatchAfPoint(IPortableDeviceValues* request){
    std::optional<LiveAfBounds> bounds;
    {std::lock_guard lock(mutex);bounds=LiveAfBoundsFrom(af.frame,af.frame_at);}
    std::lock_guard io_lock(wpd_io_mutex);
    const auto now=Clock::now();
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    if(!owner.MayLiveSend()){++held_dispatch_refused;throw std::runtime_error("session is held or lent; the AF frame path does not send");}
#endif
    if(!AdmitPreviewAfPointDispatch(request,bounds,now,opened && !closed,stopping,now>=send_deadline)){
        if(stopping)admission_cancelled=true;
        throw std::runtime_error("AF point request not admitted");
    }
    ComPtr<IPortableDevice> current;
    {std::lock_guard lock(mutex);current=device;busy=true;busy_since=Clock::now();cancelled=false;}
    WpdLiveViewExchange reply;reply.status=current->SendCommand(0,request,&reply.results);
    {std::lock_guard lock(mutex);busy=false;}
    const auto status=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),false);
    if(!status.Ok()){
        std::ostringstream event;event<<alias<<" transport_command_failed=1 opcode=0x9205 dispatch=0x"<<std::hex<<static_cast<unsigned long>(status.dispatch_status)
            <<" command=0x"<<static_cast<unsigned long>(status.command_status)<<" mtp=0x"<<status.mtp_response<<" error="<<std::dec<<static_cast<int>(status.error);
        Log(event.str());
    }
    return reply;
}
// One click: at most one 0x9205, never retried, never followed by AF. The flow itself (readiness,
// focus mode, bounds, one send, completion) is the shared RunLiveAfArea and its sentences are the shared
// LiveAfResultText; this only supplies the camera and the request of the development gate. A result that
// is not known (the send, or the completion afterwards) is not retried: this throws, the worker fails and
// the pair stops through the shared stop flag.
void DevPreviewCamera::ApplyAfPoint(const PreviewAfPointRequest& point){
    struct Complete {PreviewFocusMailbox& mailbox;~Complete(){mailbox.Complete();}} complete{focus_mailbox};
    const auto forget_request=[this]{std::lock_guard lock(mutex);af.request.reset();};
    FocusStatus(LiveAfRunningText());
    const auto deadline=Clock::now()+std::chrono::seconds(10);
    send_deadline=deadline;
    LiveAfHooks hooks;
    hooks.wait_ready=[&](DWORD* completion){send_deadline=deadline;return WaitReady(deadline,completion);};
    hooks.read_focus_mode=[&]{const auto mode=ReadPreviewProperty(0xd061,false,deadline);send_deadline=deadline;return mode;};
    hooks.bounds=[&]{std::lock_guard lock(mutex);return LiveAfBoundsFrom(af.frame,af.frame_at);};
    hooks.now=[]{return Clock::now();};
    hooks.stopping=[this]{return stopping.load();};
    hooks.build_request=[](DWORD x,DWORD y){return BuildPreviewAfPointRequest(x,y);};
    hooks.send=[&](IPortableDeviceValues* request){return DispatchAfPoint(request);};
    const auto result=RunLiveAfArea(point,hooks);
    std::ostringstream log;log<<alias<<" af_point x="<<point.x<<" y="<<point.y<<" space="<<point.width<<"x"<<point.height
        <<" dispatches="<<result.dispatches<<" outcome="<<static_cast<int>(result.outcome);
    if(result.dispatches)log<<" error="<<static_cast<int>(result.command.error)<<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.command.dispatch_status)
        <<" command=0x"<<static_cast<unsigned long>(result.command.command_status)<<" mtp=0x"<<result.command.mtp_response<<" ready=0x"<<result.completion;
    else if(result.outcome==LiveAfOutcome::Blocked)log<<" focus_mode="<<result.mode;
    Log(log.str());
    // The red mark of the click stays only while the move is placed.
    if(result.outcome!=LiveAfOutcome::Placed)forget_request();
    if(const auto text=LiveAfResultText(result);!text.empty())FocusStatus(text);
    if(result.outcome==LiveAfOutcome::Uncertain)throw std::runtime_error("AF point command completion uncertain; not retried");
}
