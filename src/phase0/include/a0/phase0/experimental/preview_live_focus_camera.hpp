// The send port and the focus press of the development window's camera, without the window. DevPreviewCamera
// (src/phase0/experimental/wpd_dual_preview_camera.hpp) calls the two functions below with itself, and
// tests/wpd_product_live_focus_camera_tests.cpp calls them with a camera on a fake body, next to the operator screen's camera
// (wpd_product_live_focus_camera.hpp) on the same fake body, so that the two are compared on what each sends and shows. The flow, the
// decisions and the sentences of a press are the shared ones of live_focus_operation.hpp; this file holds what the development camera
// puts around them: its send port (the development allowlist and admission), its mailbox and its counts.
// Development only: the product camera agent reads none of this.
//
// Included inside the anonymous namespace of the host, after wpd_live_camera_core.hpp, with d810_preview.hpp and preview_focus.hpp
// included at file scope. The camera is a LiveCameraCore that has the members focus_mailbox (PreviewFocusMailbox), focus_status
// (std::wstring), focus_requests (unsigned) and focus_success (std::array<unsigned,3>); the last three are guarded by its `mutex`.

// A focus drive that the development admission refused because of a stop or the deadline: nothing was sent.
struct PreviewFocusDispatchStopped {};

// The development send port: the development allowlist, the host's own check before the I/O lock (before_lock: the capture probe's
// hold in the window, nothing in the tests), the development admission under the I/O lock, then the camera's one SendCommand.
template<class Camera,class BeforeLock>
WpdLiveViewExchange PreviewLiveSend(Camera& camera,IPortableDeviceValues* request,BeforeLock before_lock){
    if(!AllowedD810PreviewRequest(request))throw std::runtime_error("request rejected by allowlist");
    before_lock();
    std::lock_guard io_lock(camera.wpd_io_mutex);
    DWORD operation{};request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&operation);
    const bool stop_requested=camera.stopping;
    const bool deadline_passed=Clock::now()>=camera.send_deadline;
    if(!AdmitD810PreviewDispatch(request,camera.opened && !camera.closed,stop_requested,deadline_passed)){
        if(stop_requested)camera.admission_cancelled=true;
        if((stop_requested || deadline_passed) && (operation==0x90c1 || operation==0x9204))
            throw PreviewFocusDispatchStopped{};
        throw std::runtime_error("WPD request not admitted after I/O wait");
    }
    ComPtr<IPortableDevice> current;
    {std::lock_guard lock(camera.mutex);current=camera.device;camera.busy=true;camera.busy_since=Clock::now();camera.cancelled=false;}
    if(operation==0x9203)camera.frame_dispatched=true;
    if(operation==0x9201 || operation==0x9202){std::ostringstream event;
        event<<camera.alias<<" transport_control_dispatch_begin=1 opcode=0x"<<std::hex<<operation;Log(event.str());}
    WpdLiveViewExchange r;r.status=current->SendCommand(0,request,&r.results);
    {std::lock_guard lock(camera.mutex);camera.busy=false;}
    // No per-frame success trace or transfer context/payload dump. Capture
    // the first failing dispatch boundary before later cleanup obscures it.
    const auto status=InspectWpdLiveViewCommand(r.status,r.results.Get(),false);
    if(!status.Ok()){
        DWORD command_id{};request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,&command_id);
        std::ostringstream event;event<<camera.alias<<" transport_command_failed=1 command_id="<<command_id
            <<" opcode=0x"<<std::hex<<operation<<" dispatch=0x"<<static_cast<unsigned long>(status.dispatch_status)
            <<" command=0x"<<static_cast<unsigned long>(status.command_status)<<" mtp=0x"<<status.mtp_response
            <<" error="<<std::dec<<static_cast<int>(status.error);Log(event.str());
    }
    DWORD opcode{};
    if(request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&opcode)==S_OK && (opcode==0x9203 || opcode==0x1015)){
        auto begin=InspectWpdLiveViewTransferBegin(r.status,r.results.Get());
        if(!begin.result.Ok() && r.results){
            PROPVARIANT size{},hint{};
            const auto size_hr=r.results->GetValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE,&size);
            const auto hint_hr=r.results->GetValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE,&hint);
            std::ostringstream info;info<<camera.alias<<" read_opcode=0x"<<std::hex<<opcode<<" begin_error="<<std::dec<<static_cast<int>(begin.result.error)<<" has_context="<<!begin.context.empty()
                <<" size_hr=0x"<<std::hex<<static_cast<unsigned long>(size_hr)<<" size_type="<<std::dec<<size.vt
                <<" size="<<(size.vt==VT_UI8?size.uhVal.QuadPart:0)<<" hint_hr=0x"<<std::hex<<static_cast<unsigned long>(hint_hr)
                <<" hint_type="<<std::dec<<hint.vt<<" hint="<<(hint.vt==VT_UI4?hint.ulVal:0);Log(info.str());
            PropVariantClear(&size);PropVariantClear(&hint);
        }
    }
    return r;
}

// One press of the development window, taken from the camera's mailbox and run by its worker between two frames. The flow is the shared
// RunLiveFocus on the development send port; focus_status shows the shared sentence while the press runs and of its result. A result that
// is not known is not retried: this throws, the worker fails and the pair stops through the shared stop flag. Returns the result otherwise.
template<class Camera>
LiveFocusOutcome ApplyPreviewLiveFocus(Camera& camera,PreviewFocusAction action){
    struct Complete {PreviewFocusMailbox& mailbox;~Complete(){mailbox.Complete();}} complete{camera.focus_mailbox};
    const auto show=[&](std::wstring text){std::lock_guard lock(camera.mutex);camera.focus_status=std::move(text);};
    show(LiveFocusRunningText(action));
    const auto deadline=Clock::now()+std::chrono::seconds(10);
    camera.send_deadline=deadline;
    bool initial_ready=true;
    const auto outcome=RunLiveFocus(action,
        [&]() -> std::optional<DWORD> {
            DWORD completion{};
            if(!camera.WaitReady(deadline,&completion))return {};
            if(!initial_ready){std::ostringstream line;line<<camera.alias<<" focus_ready=0x"<<std::hex<<completion;Log(line.str());}
            initial_ready=false;
            return completion;
        },
        [&]{
            const auto mode=camera.ReadPreviewProperty(0xd061,false,deadline);
            if(AdmitPreviewFocusMode(action,mode)!=PreviewFocusAdmission::Allow)
                Log(camera.alias+" focus_blocked mode="+std::to_string(mode));
            return mode;
        },
        [&]{return !camera.stopping && Clock::now()<deadline;},
        [&](LiveFocusAction drive) -> std::optional<WpdLiveViewCommandResult> {
            if(camera.stopping || Clock::now()>=deadline)return {};
            auto request=BuildPreviewFocusRequest(drive);
            WpdLiveViewExchange reply;
            try{reply=camera.Dispatch(request.Get());}
            catch(const PreviewFocusDispatchStopped&){return {};}
            const auto result=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),true);
            {std::lock_guard lock(camera.mutex);++camera.focus_requests;}
            std::ostringstream log;log<<camera.alias<<" focus="<<static_cast<int>(action)<<" error="<<static_cast<int>(result.error)
                <<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.dispatch_status)<<" command=0x"
                <<static_cast<unsigned long>(result.command_status)<<" mtp=0x"<<result.mtp_response;Log(log.str());
            return result;
        });
    show(LiveFocusText(action,outcome));
    if(outcome.result==LiveFocusResult::Uncertain)throw std::runtime_error("focus command completion uncertain; not retried");
    if(outcome.result==LiveFocusResult::Completed){std::lock_guard lock(camera.mutex);++camera.focus_success[static_cast<size_t>(action)];}
    return outcome;
}
