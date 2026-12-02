// The camera of the development preview: the registered A/B lookup, the still lane, the settings read, and DevPreviewCamera, the Live worker
// of one body with its own send port and its own gate. This header contains the development send port (DevPreviewCamera::Send, the
// allowlist and the admission of the development Live path, the AF frame and the focus drive) and the development hooks, so the
// product camera agent does not read it.
// Included once by wpd_dual_preview_main.cpp, inside its anonymous namespace, after wpd_live_camera_core.hpp (the common core: Open, Identity,
// Pixels, Decode and LiveCameraCore), the shared state (the stop flags, the output lock, the WPD I/O lock, the shutdown stages,
// live_pair_shared, cleanup_only, recovery_workflow_mutex), Log, Check, ComScope and Values, and after the headers that file includes at its top.
std::array<std::wstring,2> Discover(){
    auto path=AgentIdentityMapPath();IdentityMap map(path);
    if(!map.FindIdentity("CAM-A") || !map.FindIdentity("CAM-B"))throw std::runtime_error("registered A/B map required");
    ComPtr<IPortableDeviceManager> manager;Check(CoCreateInstance(CLSID_PortableDeviceManager,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&manager)),"manager");
    Check(manager->RefreshDeviceList(),"refresh");DWORD count{};Check(manager->GetDevices(nullptr,&count),"device count");
    if(count>32)throw std::runtime_error("device count limit");
    std::vector<PWSTR> ids(count,nullptr);
    struct Free {std::vector<PWSTR>& ids;~Free(){for(auto id:ids)CoTaskMemFree(id);}} free{ids};
    Check(manager->GetDevices(ids.data(),&count),"devices");std::array<std::wstring,2> result{};unsigned matched=0;
    for(DWORD i=0;i<count;++i){
        DWORD n{};if(manager->GetDeviceFriendlyName(ids[i],nullptr,&n)!=S_OK || n==0 || n>4096)continue;
        std::wstring name(n,L'\0');Check(manager->GetDeviceFriendlyName(ids[i],name.data(),&n),"friendly name");
        if(name.find(L"D810")==std::wstring::npos)continue;
        auto device=Open(ids[i],GENERIC_READ);std::string identity;
        try{identity=Identity(device.Get());}catch(...){device->Close();throw;}
        Check(device->Close(),"discovery close");auto alias=map.FindAlias(identity);
        if(!alias || (*alias!="CAM-A" && *alias!="CAM-B"))throw std::runtime_error("unbound D810");
        auto& slot=result[*alias=="CAM-A"?0:1];if(!slot.empty())throw std::runtime_error("duplicate binding");slot=ids[i];++matched;
    }
    if(matched!=2){Log("inventory bound_A="+std::to_string(!result[0].empty())+" bound_B="+std::to_string(!result[1].empty()));throw std::runtime_error("exactly two registered D810 required");}
    Log("inventory bound_A=1 bound_B=1 SDK=0");return result;
}
using StillCaptureOutcome=VerifiedStillOriginal;
// One body's WPD still session: open, the exposure steps, close. A single
// capture runs them back to back; a pair transaction (#389) interleaves the two
// bodies' steps so both shutters precede either import. Steps do not throw: a
// failure is recorded in the outcome and logged once, and Finish() always closes
// the session and the private partial. Not movable: the channel and watchdog
// refer to this object.
class StillLane final {
public:
    StillLane(std::wstring id,std::string alias,Clock::time_point outer_deadline,bool preflight_only):
        id_(std::move(id)),alias_(std::move(alias)),preflight_only_(preflight_only),
        deadline_(std::min(outer_deadline,Clock::now()+std::chrono::seconds(180))),
        evidence_(std::in_place,WpdAppDataFolder()/(preflight_only?"wpd-preflights":"wpd-captures"),NewRunId(),"wpd-public-ptp-sdram-development"){
        partial_path_=evidence_->RunRoot()/(alias_+"-transport.jpg.partial");
    }
    StillLane(const StillLane&)=delete;
    StillLane& operator=(const StillLane&)=delete;
    ~StillLane(){try{Finish();}catch(...){}}
    bool OpenSession(){
        bool identity_mismatch=false;
        try{
            device_=Open(id_,GENERIC_READ|GENERIC_WRITE);opened_=true;
            auto map_path=AgentIdentityMapPath();IdentityMap map(map_path);
            if(map.FindAlias(Identity(device_.Get()))!=std::optional<std::string>(alias_)){identity_mismatch=true;throw std::runtime_error("still camera alias mismatch");}
            if(!preflight_only_){
                partial_=CreateFileW(partial_path_.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_WRITE_THROUGH,nullptr);
                if(partial_==INVALID_HANDLE_VALUE)throw std::runtime_error("cannot create private capture partial");
            }
            watchdog_=std::jthread([this](std::stop_token stop){
                const HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                if(FAILED(hr)){cancelled_=true;Log(alias_+" capture watchdog COM initialization failed");return;}
                while(!stop.stop_requested()){
                    if(busy_ && GetTickCount64()-busy_tick_.load()>12000 && !cancelled_.exchange(true)){
                        Log(alias_+" capture watchdog cancelling stalled I/O; lease retained");device_->Cancel();
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
                CoUninitialize();
            });
            channel_=std::make_unique<Channel>(*this);
            evidence_->RecordState(preflight_only_?"preflight":"capture","BothLiveViewsClosed",alias_);
            return true;
        }catch(const std::exception& error){
            refusal_.kind=identity_mismatch?StillPreflightKind::Identity:StillPreflightKind::Transport;
            Fail(error.what(),dynamic_cast<const WpdStillOutOfFocus*>(&error)!=nullptr);return false;
        }
    }
    // Non-exposing check: Ready, capture profile and a clean event baseline. Every notice the
    // reads returned is logged by code and count, whether or not the check passed (#430).
    void RunPreflightOnly(){
        try{
            Log(alias_+" preflight_only=1 shutter_commands=0 setting_writes=0");
            ReadWpdStillPreflight(*channel_,[this]{return Admitted();},&preflight_record_);outcome_.success=true;
            Log(alias_+" "+DescribeWpdStillPreflightEvents("check",preflight_record_,nullptr));
        }catch(const std::exception& error){
            refusal_=ClassifyWpdStillRefusal(error);
            if(refusal_.kind==StillPreflightKind::Transport && !Admitted())refusal_.kind=StillPreflightKind::DeadlineStop;
            Log(alias_+" "+DescribeWpdStillPreflightEvents("check",preflight_record_,&refusal_));
            Fail(error.what(),dynamic_cast<const WpdStillOutOfFocus*>(&error)!=nullptr);
        }
    }
    // Recheck the capture state of this open body. No exposure.
    StillPairPrepared PrepareForExposure(){
        StillPairPrepared prepared;
        try{
            acquisition_entered_=true;
            run_.emplace(*channel_,[this]{return Admitted();},[this](std::span<const unsigned char> bytes){
                DWORD written{};if(!WriteFile(partial_,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr) || written!=bytes.size())throw std::runtime_error("capture partial write failed");
            },&observed_);
            WpdStillRefusal refusal;
            prepared=PrepareWpdStillRun(*run_,&preflight_record_,&refusal);
            Log(alias_+" "+DescribeWpdStillPreflightEvents("recheck",preflight_record_,prepared.ready?nullptr:&refusal));
        }catch(const std::exception& error){prepared.error=error.what();}
        if(!prepared.ready)Fail(prepared.error,prepared.out_of_focus);
        return prepared;
    }
    StillShutterOutcome SendShutter(){
        auto outcome=SendWpdStillShutter(*run_);
        // The exchange refuses a stop that raced the admission check before it
        // reaches the transport; the dispatched flag is the truth for NotSent.
        if(!shutter_dispatched_)outcome.state=StillShutterState::NotSent;
        return outcome;
    }
    // After an uncertain shutter: private partial only, never an original.
    void Rescue(){if(run_)run_->RetainUncertainShutterCandidate();}
    StillCaptureOutcome Collect(){
        try{
            auto payload=run_->Collect();
            if(!FlushFileBuffers(partial_))throw std::runtime_error("capture partial flush failed");
            CloseHandle(partial_);partial_=INVALID_HANDLE_VALUE;
            const auto saved=PersistVerifiedWpdStill(*evidence_,alias_,std::move(payload),deadline_);
            outcome_.success=saved.success;outcome_.published=saved.published;outcome_.path=saved.path;outcome_.bytes=saved.bytes;outcome_.sha256=saved.sha256;
            Log(alias_+" original_saved=1 bytes="+std::to_string(saved.bytes)+" sha256="+saved.sha256);
            std::wcout<<L"saved_original="<<saved.path.wstring()<<std::endl;
        }catch(const std::exception& error){Fail(error.what(),dynamic_cast<const WpdStillOutOfFocus*>(&error)!=nullptr);}
        return outcome_;
    }
    // One body, one shutter, then its import: the single-capture path.
    void CaptureSingle(){
        if(!PrepareForExposure().ready)return;
        const auto shutter=SendShutter();
        if(shutter.state!=StillShutterState::Sent){
            if(shutter.state==StillShutterState::Uncertain)Rescue();
            Fail(shutter.error,false);return;
        }
        Collect();
    }
    const std::string& Error()const{return outcome_.error;}
    // Why the read-only preflight stopped, for the pair transaction (#430).
    WpdStillRefusal Refusal()const{return refusal_;}
    void RecordCaptureHoldCleared(std::string_view alias){evidence_->RecordState("capture","HoldCleared",alias);}
    // Always closes the session and the partial. `external_error` names a failure
    // decided outside this lane (e.g. its shutter was never sent) so the log and
    // the journal state agree with the pair result.
    StillCaptureOutcome Finish(const std::string& external_error={}){
        if(finished_)return outcome_;
        finished_=true;
        if(!outcome_.success && outcome_.error.empty() && !external_error.empty())Fail(external_error,false);
        // One line per capture, success or failure: was this capture's completion
        // event read before the session closed (#381). Not a success condition.
        if(acquisition_entered_){
            // #430: a dispatched shutter whose capture failed before the completion wait still
            // reads the notice queue once, bounded, so the completion it is about to emit is not
            // left for the next press. Read-only notices; nothing is imported or resent.
            if(run_ && shutter_dispatched_ && opened_ && !cancelled_)run_->ObserveCompletionBeforeClose();
            if(run_)outcome_.holds=observed_.holds;
            Log(alias_+" capture_completion "+DescribeWpdStillCaptureObservation(observed_));
            if(observed_.shutter_attempted)Log(alias_+" completion_wait "+DescribeWpdStillCompletionWait(observed_));
            if(observed_.failure.result!=WpdStillFailureObservationResult::NotRun){
                Log(alias_+" completion_after_failure "+DescribeWpdStillFailureObservation(observed_.failure));
                outcome_.late_object_event=observed_.failure.late_object_event;
            }
        }
        if(preflight_only_)outcome_.holds=preflight_record_.holds;
        if(partial_!=INVALID_HANDLE_VALUE){CloseHandle(partial_);partial_=INVALID_HANDLE_VALUE;}
        if(opened_){
            busy_tick_=GetTickCount64();busy_=true;const auto hr=device_->Close();busy_=false;
            outcome_.closed=hr==S_OK;opened_=false;
            if(!outcome_.closed){outcome_.success=false;outcome_.error+="; still session close failed";}
        }
        if(watchdog_.joinable()){watchdog_.request_stop();watchdog_.join();}
        ApplyStillDeadline(outcome_,Clock::now(),deadline_);
        if(outcome_.success)evidence_->RecordState(preflight_only_?"preflight":"capture","Complete",alias_);
        else evidence_->RecordState(preflight_only_?"preflight":"capture","FailedPartial",alias_,outcome_.error);
        Log(alias_+(preflight_only_?" preflight_session_closed=":" capture_session_closed=")+std::to_string(outcome_.closed)+
            (preflight_only_?" preflight_ready=":" capture_complete=")+std::to_string(outcome_.success));
        return outcome_;
    }
private:
    class Channel final:public WpdStillCaptureChannel {
    public:
        explicit Channel(StillLane& lane):
            WpdStillCaptureChannel([&lane]{return lane.Admitted();},[&lane]{return lane.opened_;}),lane_(lane){}
    private:
        WpdLiveViewExchange Exchange(IPortableDeviceValues* request)override{return lane_.Send(request);}
        StillLane& lane_;
    };
    // A dispatched shutter keeps its import admitted after a stop request; an
    // undispatched one does not. Nothing is admitted after cancel or deadline.
    bool Admitted()const{return !cancelled_ && Clock::now()<deadline_ && (shutter_dispatched_ || !capture_stop_requested);}
    void Fail(const std::string& error,bool out_of_focus){
        outcome_.error=error;outcome_.success=false;outcome_.out_of_focus=out_of_focus;
        Log(alias_+(preflight_only_?" preflight_failure: ":" capture_failure: ")+error);
    }
    WpdLiveViewExchange Send(IPortableDeviceValues* request){
        if(preflight_only_ && !AllowedWpdStillRequest(request,false,{}))throw std::runtime_error("preflight forbids shutter/object request");
        DWORD code{};request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&code);
        if(code==0x90c0){
            if(capture_stop_requested)throw std::runtime_error("capture stopped before shutter dispatch");
            shutter_dispatched_=true;Log(alias_+" shutter_no_af_once=1 card_write_command=0");
        }
        busy_tick_=GetTickCount64();busy_=true;WpdLiveViewExchange reply;reply.status=device_->SendCommand(0,request,&reply.results);busy_=false;
        if(code==0x90c0){auto status=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),true);std::ostringstream line;
            line<<alias_<<" shutter_result_error="<<static_cast<int>(status.error)<<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(status.dispatch_status)<<" command=0x"<<static_cast<unsigned long>(status.command_status)<<" mtp=0x"<<status.mtp_response;Log(line.str());}
        return reply;
    }
    std::wstring id_;std::string alias_;bool preflight_only_{};Clock::time_point deadline_;
    std::optional<EvidenceWriter> evidence_;
    std::filesystem::path partial_path_;
    ComPtr<IPortableDevice> device_;
    HANDLE partial_{INVALID_HANDLE_VALUE};
    bool opened_{},shutter_dispatched_{},acquisition_entered_{},finished_{};
    std::atomic<bool> cancelled_{},busy_{};std::atomic<ULONGLONG> busy_tick_{};
    WpdStillCaptureObservation observed_;
    WpdStillPreflightRecord preflight_record_;
    WpdStillRefusal refusal_{StillPreflightKind::None,std::nullopt};
    StillCaptureOutcome outcome_;
    std::unique_ptr<Channel> channel_;
    std::optional<WpdStillCaptureRun> run_;
    std::jthread watchdog_; // Last: joined first, before the state it reads goes away.
};
// `refusal` (preflight only, #430) receives why a refused preflight stopped.
StillCaptureOutcome RunStillOnce(const std::wstring& id,const std::string& alias,bool both_live_sessions_closed,
    Clock::time_point outer_deadline,bool preflight_only,WpdStillRefusal* refusal=nullptr,std::optional<StillLane>* retained_lane=nullptr){
    StillCaptureOutcome outcome;
    outcome.holds.shutter_not_sent=true;
    if(!both_live_sessions_closed){outcome.error="both Live View sessions must be closed before capture";return outcome;}
    const auto deadline=std::min(outer_deadline,Clock::now()+std::chrono::seconds(180));
    if(Clock::now()>=deadline || capture_stop_requested){
        outcome.error="capture deadline/stop before open";
        if(refusal)*refusal=WpdStillRefusal{StillPreflightKind::DeadlineStop,std::nullopt};
        return outcome;
    }
    std::optional<StillLane> local_lane;
    auto& lane=(retained_lane?*retained_lane:local_lane).emplace(id,alias,outer_deadline,preflight_only);
    if(lane.OpenSession()){
        if(preflight_only)lane.RunPreflightOnly();else lane.CaptureSingle();
    }
    outcome=lane.Finish();
    if(refusal)*refusal=lane.Refusal();
    return outcome;
}
StillCaptureOutcome SaveStillOnce(const std::wstring& id,const std::string& alias,bool both_live_sessions_closed,
    Clock::time_point deadline=Clock::time_point::max()){
    return RunStillOnce(id,alias,both_live_sessions_closed,deadline,false);
}
VerifiedStillPreflight CheckStillOnce(const std::wstring& id,const std::string& alias,Clock::time_point deadline){
    WpdStillRefusal refusal;
    const auto result=RunStillOnce(id,alias,true,deadline,true,&refusal);
    VerifiedStillPreflight status{result.success,result.closed,result.error,result.out_of_focus,StillPreflightKind::None,std::nullopt};
    status.holds=result.holds;
    if(!result.success){
        // A Close that failed, or a deadline that passed after a clean read, is not the camera's own state.
        status.kind=refusal.kind;status.event_code=refusal.event_code;
        if(!result.closed && (status.kind==StillPreflightKind::None || StillPreflightIsBodyState(status.kind)))status.kind=StillPreflightKind::Close;
        else if(status.kind==StillPreflightKind::None)status.kind=StillPreflightKind::DeadlineStop;
    }
    return status;
}
// A and B as one 180 s transaction (#389): both bodies stay open from the
// exposure recheck until both imports are saved. Closing A or opening B between
// the shutters would put the slow open/preflight/import back into the gap.
VerifiedStillPair CaptureStillPairShutterFirst(const std::array<std::wstring,2>& ids,Clock::time_point deadline){
    std::array<std::unique_ptr<StillLane>,2> lanes;
    const auto alias=[](int i){return i==0?"CAM-A":"CAM-B";};
    StillPairSteps steps;
    steps.preflight=[&](int i,Clock::time_point end){return CheckStillOnce(ids[i],alias(i),end);};
    steps.prepare=[&](int i,Clock::time_point end){
        if(i==0)Log("pair_preflight_both_ready=1 both_closed=1");
        lanes[i]=std::make_unique<StillLane>(ids[i],alias(i),end,false);
        if(!lanes[i]->OpenSession())return StillPairPrepared{false,lanes[i]->Error(),false};
        return lanes[i]->PrepareForExposure();
    };
    steps.shutter=[&](int i){return lanes[i]->SendShutter();};
    steps.collect=[&](int i){return lanes[i]->Collect();};
    steps.rescue=[&](int i){lanes[i]->Rescue();};
    steps.close=[&](int i,VerifiedStillOriginal& original){if(lanes[i])original=lanes[i]->Finish(original.error);};
    steps.log=[](const std::string& line){Log(line);};
    return CaptureStillPairShutterFirstOnce(steps,[]{return !capture_stop_requested.load();},deadline);
}
// Read-only camera settings (#416 stage A). One body at a time: open, check the
// registered identity, DeviceReady, Live state, one property description per
// table entry, Close. Only the read-only settings gate (wpd_settings_read.hpp)
// stands between this function and the device: no property write, shutter,
// Live View control or mode change exists on this path. A stalled call is
// cancelled after 12 s as in StillLane; after the deadline or a stop request
// only the Close remains.
struct SettingsCameraResult {
    D810CameraSettingsRead read;
    bool clean_close{true}; // never opened, or Close returned S_OK
};
void MarkSettingsUnread(SettingsCameraResult& result,const char* reason){
    result.read.stop_reason=reason;result.read.readings.clear();
    for(const auto& spec:kD810SettingSpecs)result.read.readings.push_back(UnavailableD810Setting(spec.id,"not_read"));
}
SettingsCameraResult ReadCameraSettings(const std::wstring& id,const std::string& alias,Clock::time_point deadline,const std::atomic<bool>& stop){
    SettingsCameraResult result;result.read.alias=alias;
    if(stop.load() || Clock::now()>=deadline){MarkSettingsUnread(result,"not_started");return result;}
    ComPtr<IPortableDevice> device;bool opened=false;
    std::atomic<bool> busy{},cancelled{};std::atomic<ULONGLONG> tick{};std::jthread watchdog;
    try{
        device=Open(id,GENERIC_READ|GENERIC_WRITE);opened=true;
        auto map_path=AgentIdentityMapPath();IdentityMap map(map_path);
        if(map.FindAlias(Identity(device.Get()))!=std::optional<std::string>(alias))MarkSettingsUnread(result,"identity_mismatch");
        else{
            watchdog=std::jthread([&](std::stop_token token){
                if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))){cancelled=true;return;}
                while(!token.stop_requested()){
                    if(busy && GetTickCount64()-tick.load()>12000 && !cancelled.exchange(true)){
                        Log(alias+" settings watchdog cancelling stalled I/O; lease retained");device->Cancel();
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
                CoUninitialize();
            });
            WpdSettingsReadSession session([&](IPortableDeviceValues* request){
                    WpdLiveViewExchange reply;tick=GetTickCount64();busy=true;
                    reply.status=device->SendCommand(0,request,&reply.results);busy=false;return reply;
                },
                [&]{return !cancelled && !stop.load() && Clock::now()<deadline;},[&]{return opened;});
            result.read=session.ReadAll(alias,[](const std::string& line){Log(line);});
        }
    }catch(const std::exception& error){
        Log(alias+" settings_read_failure: "+error.what());
        if(result.read.readings.empty())MarkSettingsUnread(result,opened?"exception":"open_failed");
    }
    if(opened){
        tick=GetTickCount64();busy=true;const auto hr=device->Close();busy=false;
        result.clean_close=hr==S_OK;opened=false;
        Log(alias+" settings_session_closed="+std::to_string(result.clean_close));
    }
    if(watchdog.joinable()){watchdog.request_stop();watchdog.join();}
    return result;
}
struct SettingsReadOutcome {
    std::array<SettingsCameraResult,2> cameras;
    bool CleanClose()const{return cameras[0].clean_close && cameras[1].clean_close;}
    bool Complete()const{return cameras[0].read.Complete() && cameras[1].read.Complete();}
    // "Everything matches" is a claim about the whole read: both reads ran to the end, both bodies were
    // closed cleanly, and no compared row is different or unreadable.
    bool EverythingMatches(const D810ComparisonSummary& summary)const{return Complete() && CleanClose() && summary.AllSame();}
};
using SettingsBackend=std::function<SettingsCameraResult(int index,const std::wstring& id,Clock::time_point deadline,const std::atomic<bool>& stop)>;
SettingsCameraResult RealSettingsBackend(int index,const std::wstring& id,Clock::time_point deadline,const std::atomic<bool>& stop){
    return ReadCameraSettings(id,index==0?"CAM-A":"CAM-B",deadline,stop);
}
// A is read and closed before B is opened; the two are never open together.
SettingsReadOutcome ReadBothSettings(const std::array<std::wstring,2>& ids,Clock::time_point deadline,const std::atomic<bool>& stop,const SettingsBackend& backend){
    SettingsReadOutcome outcome;
    for(int i=0;i<2;++i)outcome.cameras[i]=backend(i,ids[i],deadline,stop);
    return outcome;
}
void LogSettingsOutcome(const SettingsReadOutcome& outcome){
    for(const auto& camera:outcome.cameras){
        const auto& read=camera.read;
        Log(read.alias+" settings_read_result complete="+std::to_string(read.Complete())+" stop_reason="+(read.stop_reason.empty()?std::string("none"):read.stop_reason)+
            " closed="+std::to_string(camera.clean_close)+" setting_writes=0");
    }
    const auto rows=CompareD810Settings(outcome.cameras[0].read.readings,outcome.cameras[1].read.readings);
    for(const auto& row:rows)Log("settings_compare name="+row.name+" A=\""+row.a_text+"\" B=\""+row.b_text+"\" difference="+D810DifferenceToken(row.difference));
    const auto summary=SummarizeD810Comparison(rows);
    Log("settings_compare same="+std::to_string(summary.same)+" different="+std::to_string(summary.different)+" unreadable="+std::to_string(summary.unknown)+
        " all_match="+(outcome.EverythingMatches(summary)?"1":"0")+" setting_writes=0");
}
// Explicit read-only entry (#416): prints what each body answers for every table
// code and the two diagnostic codes, so a person can compare against the camera.
int RunSettingsReadDiagnostics(const std::array<std::wstring,2>& ids){
    Log("settings_read_diagnostics=1 shutter_commands=0 setting_writes=0 live_start_commands=0");
    const std::atomic<bool> stop{false};
    const auto outcome=ReadBothSettings(ids,Clock::now()+std::chrono::seconds(30),stop,RealSettingsBackend);
    LogSettingsOutcome(outcome);
    const bool passed=outcome.Complete() && outcome.CleanClose();
    Log(std::string("settings_read_diagnostics_result=")+(passed?"PASS":"FAIL")+" setting_writes=0");
    return passed?0:1;
}
// The level header of a frame of camera `alias`: when the body says near horizontal, a tilt against the mat measured before that is
// marked old (#440, wpd_dual_preview_ui.hpp). Makes no number.
void MatTiltNoteBodyLevel(const std::string& alias,const std::optional<D810LevelSample>& level);
struct DevPreviewCamera final:LiveCameraCore<DevPreviewCamera> {
    DevPreviewCamera():LiveCameraCore<DevPreviewCamera>(live_pair_shared){}
    std::uint64_t painted{},paint_sequence{};
    LevelHeld<D810LevelPresentation> level_held; // the level text as shown, renewed once per second; guarded by `mutex` (#440)
    std::uint64_t level_painted{},level_paint_sequence{};
    PreviewFocusMailbox focus_mailbox;
    std::wstring focus_status{L"AF / 微調整: 準備中"};
    std::array<unsigned,3> focus_success{};unsigned focus_requests{};
    PreviewAfState af; // AF frame the body reports (#426); guarded by `mutex`
    void UpdateAfFrame(std::span<const unsigned char> payload,unsigned width,unsigned height); // wpd_dual_preview_af.hpp
    void ApplyAfPoint(const PreviewAfPointRequest& point); // one AF frame move; the worker only
    WpdLiveViewExchange DispatchAfPoint(IPortableDeviceValues* request); // its own gate; Send refuses 0x9205
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    // Live-open capture probe (ADR-0044): who may send to this session. The worker owns it while Live.
    PreviewSessionOwner owner;
    std::atomic<int> probe_frame_state{0}; // 0 none, 1 one frame asked for, 2 read, 3 not in Live View, 4 failed
    std::atomic<unsigned> probe_frame_mtp{0};
    std::atomic<unsigned> held_dispatch_refused{0}; // Live-path commands refused while the session was held or lent
    std::optional<D810AfHeader> af_words_last;D810AfReject af_reject_last{}; // latest frame header words; guarded by `mutex`
    void HoldAtFrameBoundary(); // wpd_dual_preview_live_probe.hpp
#endif
    struct FocusDispatchStopped {};
    // The send port of the development Live path: the development allowlist and admission, then the one SendCommand of this camera.
    WpdLiveViewExchange Send(IPortableDeviceValues* request){
        if(!AllowedD810PreviewRequest(request))throw std::runtime_error("request rejected by allowlist");
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        if(!owner.MayLiveSend()){++held_dispatch_refused;throw std::runtime_error("session is held or lent; the Live path does not send");}
#endif
        std::lock_guard io_lock(wpd_io_mutex);
        DWORD operation{};request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&operation);
        const bool stop_requested=stopping;
        const bool deadline_passed=Clock::now()>=send_deadline;
        if(!AdmitD810PreviewDispatch(request,opened && !closed,stop_requested,deadline_passed)){
            if(stop_requested)admission_cancelled=true;
            if((stop_requested || deadline_passed) && (operation==0x90c1 || operation==0x9204))
                throw FocusDispatchStopped{};
            throw std::runtime_error("WPD request not admitted after I/O wait");
        }
        ComPtr<IPortableDevice> current;
        {std::lock_guard lock(mutex);current=device;busy=true;busy_since=Clock::now();cancelled=false;}
        if(operation==0x9203)frame_dispatched=true;
        if(operation==0x9201 || operation==0x9202){std::ostringstream event;
            event<<alias<<" transport_control_dispatch_begin=1 opcode=0x"<<std::hex<<operation;Log(event.str());}
        WpdLiveViewExchange r;r.status=current->SendCommand(0,request,&r.results);
        {std::lock_guard lock(mutex);busy=false;}
        // No per-frame success trace or transfer context/payload dump. Capture
        // the first failing dispatch boundary before later cleanup obscures it.
        const auto status=InspectWpdLiveViewCommand(r.status,r.results.Get(),false);
        if(!status.Ok()){
            DWORD command_id{};request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,&command_id);
            std::ostringstream event;event<<alias<<" transport_command_failed=1 command_id="<<command_id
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
                std::ostringstream info;info<<alias<<" read_opcode=0x"<<std::hex<<opcode<<" begin_error="<<std::dec<<static_cast<int>(begin.result.error)<<" has_context="<<!begin.context.empty()
                    <<" size_hr=0x"<<std::hex<<static_cast<unsigned long>(size_hr)<<" size_type="<<std::dec<<size.vt
                    <<" size="<<(size.vt==VT_UI8?size.uhVal.QuadPart:0)<<" hint_hr=0x"<<std::hex<<static_cast<unsigned long>(hint_hr)
                    <<" hint_type="<<std::dec<<hint.vt<<" hint="<<(hint.vt==VT_UI4?hint.ulVal:0);Log(info.str());
                PropVariantClear(&size);PropVariantClear(&hint);
            }
        }
        return r;
    }
    // What the common core asks of the development camera. Each one stands where the same lines stood in the worker.
    std::filesystem::path IdentityMapPath() const {
        return AgentIdentityMapPath();
    }
    // The explicit cleanup run (no start, no focus): true when it ran, false when the ordinary worker follows.
    bool RunCleanupOnly(){
        if(!cleanup_only)return false;
        std::lock_guard recovery_lock(recovery_workflow_mutex);
        Log(alias+" explicit_cleanup_only=1 no_start=1 no_focus=1");
        const auto status=ReadPreviewProperty(0xd1a2,true);
        if(status>1)throw std::runtime_error("unknown Live View status");
        if(status==1){Control(WpdLiveViewOperation::Stop);stopped=true;}
        if(ReadPreviewProperty(0xd1a2,true)!=0)throw std::runtime_error("Live View off not confirmed");
        ReadPreviewProperty(0xd061,true);
        live_off_confirmed=true;
        return true;
    }
    void BetweenFrames(){
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        HoldAtFrameBoundary(); // a hold request is answered here, between two frames, before any command of the turn
#endif
        if(const auto action=focus_mailbox.Take())ApplyFocus(*action);
        else if(const auto point=focus_mailbox.TakeAfPoint())ApplyAfPoint(*point);
    }
    void OnTransferFailed(const WpdLiveViewTransferResult& result){
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        if(probe_frame_state==1){probe_frame_mtp=result.command_failure?static_cast<unsigned>(result.command_failure->mtp_response):0u;probe_frame_state=PreviewCameraEnded(result)?3:4;}
#else
        (void)result;
#endif
    }
    void OnFrame(std::span<const unsigned char> payload,const Pixels& next){
        UpdateAfFrame(payload,next.width,next.height);
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        {int expected=1;if(probe_frame_state.compare_exchange_strong(expected,2))owner.RequestHold();} // the one frame after the probe: hold again at the next boundary
#endif
    }
    // With `mutex` held, when the first frame is stored.
    void OnFirstFrameLocked(){
        focus_status=(focus_mode==3 || focus_mode==4)?L"本体・レンズのAF/MスイッチをAF側にしてください":
            focus_mode==2?L"AF可 / 微調整にはAF-S設定が必要です":L"AF / 微調整: 操作できます";
    }
    void OnFrameStored(const std::optional<D810LevelSample>& next_level){
        MatTiltNoteBodyLevel(alias,next_level);
    }
    void OnLoopEnd(){focus_mailbox.Disable();}
    void OnWorkerEnd(){
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        owner.Retire();
#endif
    }
    void FocusStatus(std::wstring text){std::lock_guard lock(mutex);focus_status=std::move(text);}
    void ApplyFocus(PreviewFocusAction action){
        struct Complete {PreviewFocusMailbox& mailbox;~Complete(){mailbox.Complete();}} complete{focus_mailbox};
        FocusStatus(action==PreviewFocusAction::AutoFocus?L"AF 実行中…":L"ピント微調整中…");
        const auto deadline=Clock::now()+std::chrono::seconds(10);
        send_deadline=deadline;
        bool initial_ready=true;
        const auto outcome=RunLiveFocus(action,
            [&]() -> std::optional<DWORD> {
                DWORD completion{};
                if(!WaitReady(deadline,&completion))return {};
                if(!initial_ready){std::ostringstream line;line<<alias<<" focus_ready=0x"<<std::hex<<completion;Log(line.str());}
                initial_ready=false;
                return completion;
            },
            [&]{
                const auto mode=ReadPreviewProperty(0xd061,false,deadline);
                if(AdmitPreviewFocusMode(action,mode)!=PreviewFocusAdmission::Allow)
                    Log(alias+" focus_blocked mode="+std::to_string(mode));
                return mode;
            },
            [&]{return !stopping && Clock::now()<deadline;},
            [&](LiveFocusAction drive) -> std::optional<WpdLiveViewCommandResult> {
                if(stopping || Clock::now()>=deadline)return {};
                auto request=BuildPreviewFocusRequest(drive);
                WpdLiveViewExchange reply;
                try{reply=Dispatch(request.Get());}
                catch(const FocusDispatchStopped&){return {};}
                const auto result=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),true);
                {std::lock_guard lock(mutex);++focus_requests;}
                std::ostringstream log;log<<alias<<" focus="<<static_cast<int>(action)<<" error="<<static_cast<int>(result.error)
                    <<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.dispatch_status)<<" command=0x"
                    <<static_cast<unsigned long>(result.command_status)<<" mtp=0x"<<result.mtp_response;Log(log.str());
                return result;
            });
        FocusStatus(LiveFocusText(action,outcome));
        if(outcome.result==LiveFocusResult::Uncertain)throw std::runtime_error("focus command completion uncertain; not retried");
        if(outcome.result==LiveFocusResult::Completed){std::lock_guard lock(mutex);++focus_success[static_cast<size_t>(action)];}
    }
};
