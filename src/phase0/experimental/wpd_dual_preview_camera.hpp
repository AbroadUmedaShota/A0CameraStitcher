// The camera of the development preview: opening a body, reading its identity, the registered A/B lookup, the still lane, the settings read, and the Live
// worker of one body with its own send port and its own gate. This header contains the development send port (Camera::Dispatch) and the development
// gate, so the product camera agent does not read it.
// Included once by wpd_dual_preview_main.cpp, inside its anonymous namespace, after the shared state (the stop flags, the output lock, the WPD I/O lock,
// the shutdown stages), Log, Check, ComScope and Values, and after the headers that file includes at its top.
ComPtr<IPortableDevice> Open(const std::wstring& id,DWORD access){
    ComPtr<IPortableDevice> device;Check(CoCreateInstance(CLSID_PortableDeviceFTM,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&device)),"device");
    auto client=Values();Check(client->SetStringValue(WPD_CLIENT_NAME,L"A0 WPD Dual Preview"),"client name");
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION,0),"client version");
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION,1),"client version");
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_REVISION,0),"client version");
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS,access),"client access");
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE,SECURITY_IMPERSONATION),"client security");
    Check(device->Open(id.c_str(),client.Get()),"open");return device;
}
std::string Identity(IPortableDevice* device){
    ComPtr<IPortableDeviceContent> content;ComPtr<IPortableDeviceProperties> properties;
    ComPtr<IPortableDeviceKeyCollection> keys;WpdValues values;
    Check(device->Content(&content),"content");Check(content->Properties(&properties),"properties");
    Check(CoCreateInstance(CLSID_PortableDeviceKeyCollection,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&keys)),"keys");
    Check(keys->Add(WPD_DEVICE_SERIAL_NUMBER),"identity key");
    Check(properties->GetValues(WPD_DEVICE_OBJECT_ID,keys.Get(),&values),"identity read");
    PWSTR raw{};Check(values->GetStringValue(WPD_DEVICE_SERIAL_NUMBER,&raw),"identity value");
    std::wstring serial=raw?raw:L"";CoTaskMemFree(raw);
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,serial.data(),static_cast<int>(serial.size()),nullptr,0,nullptr,nullptr);
    if(n<=0 || n>512)throw std::runtime_error("invalid identity");
    std::string utf8(n,'\0');WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,serial.data(),static_cast<int>(serial.size()),utf8.data(),n,nullptr,nullptr);
    return DeriveWpdStableIdentity(utf8);
}
std::array<std::wstring,2> Discover(){
    auto path=DefaultIdentityMapPath();path.replace_filename("camera-map-wpd.json");IdentityMap map(path);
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
        evidence_(std::in_place,DefaultIdentityMapPath().parent_path().parent_path()/(preflight_only?"wpd-preflights":"wpd-captures"),NewRunId(),"wpd-public-ptp-sdram-development"){
        partial_path_=evidence_->RunRoot()/(alias_+"-transport.jpg.partial");
    }
    StillLane(const StillLane&)=delete;
    StillLane& operator=(const StillLane&)=delete;
    ~StillLane(){try{Finish();}catch(...){}}
    bool OpenSession(){
        bool identity_mismatch=false;
        try{
            device_=Open(id_,GENERIC_READ|GENERIC_WRITE);opened_=true;
            auto map_path=DefaultIdentityMapPath();map_path.replace_filename("camera-map-wpd.json");IdentityMap map(map_path);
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
            outcome_.success=saved.success;outcome_.path=saved.path;outcome_.bytes=saved.bytes;outcome_.sha256=saved.sha256;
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
            Log(alias_+" capture_completion "+DescribeWpdStillCaptureObservation(observed_));
            if(observed_.shutter_attempted)Log(alias_+" completion_wait "+DescribeWpdStillCompletionWait(observed_));
            if(observed_.failure.result!=WpdStillFailureObservationResult::NotRun){
                Log(alias_+" completion_after_failure "+DescribeWpdStillFailureObservation(observed_.failure));
                outcome_.late_object_event=observed_.failure.late_object_event;
            }
        }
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
    Clock::time_point outer_deadline,bool preflight_only,WpdStillRefusal* refusal=nullptr){
    StillCaptureOutcome outcome;
    if(!both_live_sessions_closed){outcome.error="both Live View sessions must be closed before capture";return outcome;}
    const auto deadline=std::min(outer_deadline,Clock::now()+std::chrono::seconds(180));
    if(Clock::now()>=deadline || capture_stop_requested){
        outcome.error="capture deadline/stop before open";
        if(refusal)*refusal=WpdStillRefusal{StillPreflightKind::DeadlineStop,std::nullopt};
        return outcome;
    }
    StillLane lane(id,alias,outer_deadline,preflight_only);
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
        auto map_path=DefaultIdentityMapPath();map_path.replace_filename("camera-map-wpd.json");IdentityMap map(map_path);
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
struct Pixels {UINT width{},height{};std::vector<BYTE> bytes;};
Pixels Decode(IWICImagingFactory* factory,std::span<const unsigned char> jpeg){
    ComPtr<IWICStream> stream;ComPtr<IWICBitmapDecoder> decoder;ComPtr<IWICBitmapFrameDecode> frame;ComPtr<IWICFormatConverter> converter;
    Check(factory->CreateStream(&stream),"WIC stream");
    Check(stream->InitializeFromMemory(const_cast<BYTE*>(jpeg.data()),static_cast<DWORD>(jpeg.size())),"WIC memory");
    Check(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder),"JPEG decode");
    GUID format{};Check(decoder->GetContainerFormat(&format),"image format");if(format!=GUID_ContainerFormatJpeg)throw std::runtime_error("not JPEG");
    Check(decoder->GetFrame(0,&frame),"JPEG frame");Pixels p;Check(frame->GetSize(&p.width,&p.height),"JPEG dimensions");
    if(!p.width || !p.height || p.width>2048 || p.height>2048)throw std::runtime_error("preview dimensions exceeded");
    Check(factory->CreateFormatConverter(&converter),"WIC converter");
    Check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom),"WIC convert");
    p.bytes.resize(static_cast<size_t>(p.width)*p.height*4);Check(converter->CopyPixels(nullptr,p.width*4,static_cast<UINT>(p.bytes.size()),p.bytes.data()),"JPEG pixels");return p;
}
struct Camera final:WpdLiveViewCommandChannel {
    std::string alias;std::wstring id;std::mutex mutex;ComPtr<IPortableDevice> device;
    Pixels pixels;std::uint64_t frames{},painted{},changed{},last_hash{},paint_sequence{};
    std::optional<D810LevelSample> level;
    D810LevelHistory level_history; // about the last two seconds of `level`, for the one-second mean (#440)
    LevelHeld<D810LevelPresentation> level_held; // the level text as shown, renewed once per second; guarded by `mutex` (#440)
    std::uint64_t level_frames{},level_missing{},level_painted{},level_paint_sequence{};
    PreviewFocusMailbox focus_mailbox;
    std::wstring focus_status{L"AF / 微調整: 準備中"};
    std::wstring failure_status{L"映像取得・制御に失敗しました"};
    std::array<unsigned,3> focus_success{};unsigned focus_requests{};
    DWORD focus_mode{0xffffffff};
    PreviewAfState af; // AF frame the body reports (#426); guarded by `mutex`
    void UpdateAfFrame(std::span<const unsigned char> payload,unsigned width,unsigned height); // wpd_dual_preview_af.hpp
    void ApplyAfPoint(const PreviewAfPointRequest& point); // one AF frame move; the worker only
    WpdLiveViewExchange DispatchAfPoint(IPortableDeviceValues* request); // its own gate; Dispatch refuses 0x9205
    Clock::time_point first{},last{},busy_since{};std::atomic<bool> done{},failed{};
    Clock::time_point send_deadline{Clock::time_point::max()};
    bool admission_cancelled{},frame_dispatched{};
    std::optional<WpdLiveViewCommandResult> start_result;
    bool busy{},cancelled{},opened{},start_attempted{},started{},stopped{},closed{},live_off_confirmed{},camera_ended{};
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
    // Live-open capture probe (ADR-0044): who may send to this session. The worker owns it while Live.
    PreviewSessionOwner owner;
    std::atomic<int> probe_frame_state{0}; // 0 none, 1 one frame asked for, 2 read, 3 not in Live View, 4 failed
    std::atomic<unsigned> probe_frame_mtp{0};
    std::atomic<unsigned> held_dispatch_refused{0}; // Live-path commands refused while the session was held or lent
    std::optional<D810AfHeader> af_words_last;D810AfReject af_reject_last{}; // latest frame header words; guarded by `mutex`
    void HoldAtFrameBoundary(); // wpd_dual_preview_live_probe.hpp
#endif
    WpdLiveViewExchange Dispatch(IPortableDeviceValues* request) override {
        if(!AllowedD810PreviewRequest(request))throw std::runtime_error("request rejected by allowlist");
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        if(!owner.MayLiveSend()){++held_dispatch_refused;throw std::runtime_error("session is held or lent; the Live path does not send");}
#endif
        std::lock_guard io_lock(wpd_io_mutex);
        DWORD operation{};request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&operation);
        if(!AdmitD810PreviewDispatch(request,opened && !closed,stopping,Clock::now()>=send_deadline)){
            if(stopping)admission_cancelled=true;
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
    void Control(WpdLiveViewOperation op,bool observe_peer_end=false){
        send_deadline=Clock::now()+std::chrono::seconds(10);
        if(op==WpdLiveViewOperation::Start){
            DWORD completion{};const bool ready=WaitReady(send_deadline,&completion);
            std::ostringstream state;state<<alias<<" start_ready=0x"<<std::hex<<completion;Log(state.str());
            if(!ready && stopping)throw PreviewStartInterrupted();
            if(!ready || !PreviewControlReady(op,completion))throw std::runtime_error("not ready for Live View start");
        }
        if(op==WpdLiveViewOperation::Stop && !WaitReady(send_deadline,nullptr,true))throw std::runtime_error("not ready for Live View stop");
        if(op==WpdLiveViewOperation::Stop && observe_peer_end){
            const auto original_deadline=send_deadline;
            Log(alias+" peer_camera_end_observation_begin=1 scheduling_grace_ms=2000 original_stop_deadline=1");
            try{
                const bool off=ObservePreviewPeerEnd(original_deadline,
                    [&](auto deadline){return ReadPreviewProperty(0xd1a2,true,deadline);},
                    []{return Clock::now();},[](auto duration){std::this_thread::sleep_for(duration);});
                Log(alias+" peer_camera_end_live_off_observed="+std::to_string(off)+" stop_commands=0");
            }catch(const std::exception& error){failed=true;Log(alias+" peer_camera_end_observation_failed: "+error.what());}
            send_deadline=original_deadline;
            if(!WaitReady(send_deadline,nullptr,true))throw std::runtime_error("not ready after peer-end observation");
        }
        auto request=BuildWpdLiveViewOperation(op);auto r=Dispatch(request.Get());
        auto result=InspectWpdLiveViewCommand(r.status,r.results.Get(),true);
        if(op==WpdLiveViewOperation::Start)start_result=result;
        std::ostringstream s;s<<alias<<" control="<<static_cast<int>(op)<<" error="<<static_cast<int>(result.error)
            <<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.dispatch_status)<<" command=0x"
            <<static_cast<unsigned long>(result.command_status)<<" mtp=0x"<<result.mtp_response;Log(s.str());
        if(!result.Ok()){
            if(op==WpdLiveViewOperation::Start){std::lock_guard lock(mutex);
                failure_status=result.error==WpdLiveViewResultError::MtpRejected && result.mtp_response==0x2019?
                    L"カメラが開始を拒否しました（DeviceBusy）。本体・USB接続を確認してください":L"ライブビュー開始に失敗しました";}
            throw std::runtime_error("Live View control rejected");
        }
        // An acknowledged Start/Stop is not yet a settled body. Keep the same
        // deadline and wait for completion before publishing started/stopped
        // or allowing Close. Never resend the control operation.
        DWORD completion{};
        const bool settled_ready=WaitReady(send_deadline,&completion,op==WpdLiveViewOperation::Stop);
        if(!settled_ready && op==WpdLiveViewOperation::Start && stopping)throw PreviewStartInterrupted();
        if(!settled_ready || !PreviewControlReady(op,completion))
            throw std::runtime_error("Live View control did not settle before deadline");
        std::ostringstream settled;settled<<alias<<" control_settled="<<static_cast<int>(op)<<" mtp=0x"<<std::hex<<completion;Log(settled.str());
    }
    void FocusStatus(std::wstring text){std::lock_guard lock(mutex);focus_status=std::move(text);}
    bool WaitReady(Clock::time_point deadline,DWORD* completion=nullptr,bool cleanup=false){
        while((cleanup || !stopping) && Clock::now()<deadline){
            auto request=BuildPreviewDeviceReadyRequest();auto reply=Dispatch(request.Get());
            auto result=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),true);
            if(result.Ok() || (result.error==WpdLiveViewResultError::MtpRejected && result.mtp_response==0xa002)){
                if(completion)*completion=result.mtp_response;
                return (cleanup || !stopping) && Clock::now()<deadline;
            }
            if(result.error!=WpdLiveViewResultError::MtpRejected || result.mtp_response!=0x2019)
                throw std::runtime_error("focus DeviceReady query failed");
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if(cleanup || !stopping)throw std::runtime_error("camera readiness deadline exceeded");
        return false;
    }
    void ApplyFocus(PreviewFocusAction action){
        struct Complete {PreviewFocusMailbox& mailbox;~Complete(){mailbox.Complete();}} complete{focus_mailbox};
        FocusStatus(action==PreviewFocusAction::AutoFocus?L"AF 実行中…":L"ピント微調整中…");
        const auto deadline=Clock::now()+std::chrono::seconds(10);
        send_deadline=deadline;
        if(!WaitReady(deadline))return;
        const auto mode=ReadPreviewProperty(0xd061,false,deadline);
        send_deadline=deadline;
        const auto admission=AdmitPreviewFocusMode(action,mode);
        if(admission!=PreviewFocusAdmission::Allow){
            FocusStatus(admission==PreviewFocusAdmission::NeedsAfSwitch?L"本体・レンズのAF/MスイッチをAF側にしてください":
                admission==PreviewFocusAdmission::NeedsAfS?L"微調整にはライブビューのAF-S設定が必要です":L"未対応のフォーカス設定です");
            Log(alias+" focus_blocked mode="+std::to_string(mode));return;
        }
        auto request=BuildPreviewFocusRequest(action);
        if(stopping)return; // Never dispatch a queued drive after close/timeout.
        auto reply=Dispatch(request.Get());
        auto result=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),true);
        {std::lock_guard lock(mutex);++focus_requests;}
        std::ostringstream log;log<<alias<<" focus="<<static_cast<int>(action)<<" error="<<static_cast<int>(result.error)
            <<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.dispatch_status)<<" command=0x"
            <<static_cast<unsigned long>(result.command_status)<<" mtp=0x"<<result.mtp_response;Log(log.str());
        if(!result.Ok() && result.error!=WpdLiveViewResultError::MtpRejected)
            throw std::runtime_error("focus command completion uncertain; not retried");
        DWORD completion{};if(!WaitReady(deadline,&completion))return;
        if(result.Ok() && action==PreviewFocusAction::AutoFocus && completion==0xa002){
            result.error=WpdLiveViewResultError::MtpRejected;result.mtp_response=completion;
        }
        std::ostringstream readiness;readiness<<alias<<" focus_ready=0x"<<std::hex<<completion;Log(readiness.str());
        if(result.Ok()){
            {std::lock_guard lock(mutex);++focus_success[static_cast<size_t>(action)];}
            FocusStatus(action==PreviewFocusAction::AutoFocus?L"AFコマンド完了（合焦は映像で確認）":
                action==PreviewFocusAction::Near?L"近くへ微調整しました":L"遠くへ微調整しました");
        }else{
            std::wostringstream text;text<<L"カメラが操作を拒否: 0x"<<std::hex<<std::uppercase<<result.mtp_response<<L"（AF設定・レンズを確認）";
            FocusStatus(text.str());
        }
    }
    DWORD ReadPreviewProperty(DWORD property,bool cleanup=false,std::optional<Clock::time_point> outer_deadline={}){
        WpdLiveViewTransferOptions options;const auto deadline=outer_deadline.value_or(Clock::now()+std::chrono::seconds(10));
        send_deadline=deadline;
        options.may_continue=[&]{return (cleanup || !stopping) && Clock::now()<deadline;};
        options.may_cleanup=[&]{return opened && !closed;};
        options.begin_request=[&]{return D810PreviewStatusRequest(property);};options.max_payload_bytes=16;options.max_chunk_bytes=16;
        auto result=ReadWpdLiveViewPayload(*this,options);
        if(!result.Ok()){
            std::ostringstream detail;detail<<"Live View diagnostic read failed: "<<static_cast<int>(result.error);
            if(result.command_failure)detail<<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.command_failure->dispatch_status)<<" command=0x"<<static_cast<unsigned long>(result.command_failure->command_status)<<" mtp=0x"<<result.command_failure->mtp_response;
            if(result.end_result)detail<<" end_mtp=0x"<<std::hex<<result.end_result->mtp_response;
            throw std::runtime_error(detail.str());
        }
        if(result.payload.size()!=D810PreviewPropertyBytes(property))throw std::runtime_error("diagnostic size mismatch");
        DWORD number{};for(size_t i=0;i<result.payload.size();++i)number|=static_cast<DWORD>(result.payload[i])<<(8*i);
        std::ostringstream text;text<<alias<<" property=0x"<<std::hex<<property<<" value=0x"<<number;Log(text.str());
        if(property==0xd061){std::lock_guard lock(mutex);focus_mode=number;}
        return number;
    }
    void Run(){
        const HRESULT com_status=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        try{
            Check(com_status,"worker COM initialize");
            try{
                ComPtr<IPortableDevice> local;
                {std::lock_guard io_lock(wpd_io_mutex);
                Log(alias+" transport_open_begin=1");
                local=Open(id,GENERIC_READ|GENERIC_WRITE);
                Log(alias+" transport_open_complete=1");
                {std::lock_guard lock(mutex);device=local;opened=true;}
                // Revalidate registered identity after opening the actual session.
                auto path=DefaultIdentityMapPath();path.replace_filename("camera-map-wpd.json");IdentityMap map(path);
                const auto actual_alias=map.FindAlias(Identity(local.Get()));
                if(!actual_alias || *actual_alias!=alias)throw std::runtime_error("current camera identity does not match registered alias");
                }
                if(stopping)throw std::runtime_error("stopped before start");
                if(cleanup_only){
                    std::lock_guard recovery_lock(recovery_workflow_mutex);
                    Log(alias+" explicit_cleanup_only=1 no_start=1 no_focus=1");
                    const auto status=ReadPreviewProperty(0xd1a2,true);
                    if(status>1)throw std::runtime_error("unknown Live View status");
                    if(status==1){Control(WpdLiveViewOperation::Stop);stopped=true;}
                    if(ReadPreviewProperty(0xd1a2,true)!=0)throw std::runtime_error("Live View off not confirmed");
                    ReadPreviewProperty(0xd061,true);
                    live_off_confirmed=true;
                }else{
                for(DWORD property:{0xd1a2u,0xd1a4u,0xd061u}){
                    const auto number=ReadPreviewProperty(property);
                    if(property==0xd1a4u && number!=0){
                        {std::lock_guard lock(mutex);failure_status=(number&(1u<<8))?L"電池不足で開始できません。充電済み電池を確認してください":
                            (number&(1u<<17))?L"カメラが温度上昇で開始を禁止しています":L"カメラ本体がライブビュー開始を禁止しています";}
                        throw std::runtime_error("camera reports Live View prohibition");
                    }
                    if(property==0xd1a2u && number!=0)throw std::runtime_error("camera already in Live View; no session takeover");
                }
                ++ready_count;
                const auto ready_deadline=Clock::now()+std::chrono::seconds(10);
                while(ready_count<2 && !stopping && Clock::now()<ready_deadline)std::this_thread::sleep_for(std::chrono::milliseconds(10));
                if(stopping || ready_count!=2)throw std::runtime_error("both camera preflights must pass before either start");
                start_attempted=true;Control(WpdLiveViewOperation::Start);started=true;
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                ComPtr<IWICImagingFactory> factory;Check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"WIC factory");
                while(!stopping){
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
                    HoldAtFrameBoundary(); // a hold request is answered here, between two frames, before any command of the turn
#endif
                    if(const auto action=focus_mailbox.Take())ApplyFocus(*action);
                    else if(const auto point=focus_mailbox.TakeAfPoint())ApplyAfPoint(*point);
                    if(stopping)break;
                    const auto deadline=Clock::now()+std::chrono::seconds(10);
                    send_deadline=deadline;
                    admission_cancelled=false;frame_dispatched=false;
                    WpdLiveViewTransferOptions options;
                    options.may_continue=[&]{return ContinuePreviewFrame(stopping,frame_dispatched,Clock::now()>=deadline);};
                    options.may_cleanup=[&]{return opened && !closed;};
                    auto result=ReadWpdLiveViewPayload(*this,options);
                    if(!result.Ok()){
                        const bool frame_cancelled=result.error==WpdLiveViewTransferError::Interrupted || result.error==WpdLiveViewTransferError::NotAdmitted || admission_cancelled;
                        if(stopping && frame_cancelled && (!frame_dispatched || result.end_confirmed))break;
                        std::ostringstream s;s<<alias<<" transfer_error="<<static_cast<int>(result.error)<<" received="<<result.received_bytes;
                        if(result.command_failure)s<<" status_error="<<static_cast<int>(result.command_failure->error)<<" dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.command_failure->dispatch_status)<<" command=0x"<<static_cast<unsigned long>(result.command_failure->command_status)<<" mtp=0x"<<result.command_failure->mtp_response;
                        s<<" end_attempted="<<result.end_attempted<<" end_confirmed="<<result.end_confirmed;
                        if(result.end_result)s<<" end_dispatch=0x"<<std::hex<<static_cast<unsigned long>(result.end_result->dispatch_status)<<" end_command=0x"<<static_cast<unsigned long>(result.end_result->command_status)<<" end_mtp=0x"<<result.end_result->mtp_response;
                        Log(s.str());
                        if(PreviewDeviceUnavailable(result)){
                            {std::lock_guard lock(mutex);failure_status=L"Windowsがカメラを利用できないと報告しました（デバイスなし）。接続状態を確認してください";}
                            Log(alias+" communication_device_unavailable=1 cause_confirmed=0");
                        }else if(PreviewSessionUnavailable(result)){
                            {std::lock_guard lock(mutex);failure_status=L"カメラとの通信セッションが切れました。電源・USB接続・電池を確認してください";}
                            Log(alias+" communication_session_unavailable=1 cause_confirmed=0");
                        }else if(PreviewCameraEnded(result)){
                            camera_ended=true;camera_end_observed=true;
                            {std::lock_guard lock(mutex);failure_status=L"カメラ側でライブビューが終了しました。自動終了設定・電池・温度を確認してください";}
                            Log(alias+" camera_live_view_ended=1 cause_confirmed=0 elapsed_seconds="+std::to_string(std::chrono::duration<double>(Clock::now()-first).count()));
                        }
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
                        if(probe_frame_state==1){probe_frame_mtp=result.command_failure?static_cast<unsigned>(result.command_failure->mtp_response):0u;probe_frame_state=PreviewCameraEnded(result)?3:4;}
#endif
                        throw std::runtime_error("frame transfer failed");
                    }
                    if(stopping)break; // Transfer was drained, do not publish a stopped frame.
                    auto next=Decode(factory.Get(),D810PreviewJpeg(result.payload));
                    const auto next_level=D810PreviewLevel(result.payload);
                    UpdateAfFrame(result.payload,next.width,next.height);
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
                    {int expected=1;if(probe_frame_state.compare_exchange_strong(expected,2))owner.RequestHold();} // the one frame after the probe: hold again at the next boundary
#endif
                    if(!frames){
                        // Diagnostic numeric words only, never image/header dumps.
                        std::ostringstream words;words<<alias<<" level_header_words="<<std::hex;
                        for(size_t offset:{52u,54u,56u,58u})words<<((static_cast<unsigned>(result.payload[offset])<<8)|result.payload[offset+1])<<',';
                        Log(words.str());
                    }
                    std::uint64_t hash=1469598103934665603ull;for(auto byte:next.bytes){hash^=byte;hash*=1099511628211ull;}
                    {std::lock_guard lock(mutex);auto now=Clock::now();if(!frames){first=now;
                        focus_status=(focus_mode==3 || focus_mode==4)?L"本体・レンズのAF/MスイッチをAF側にしてください":
                            focus_mode==2?L"AF可 / 微調整にはAF-S設定が必要です":L"AF / 微調整: 操作できます";
                    }last=now;++frames;if(frames>1 && hash!=last_hash)++changed;last_hash=hash;pixels=std::move(next);
                        level=next_level;if(level)level_history.Add(now,*level);else level_history.Clear();
                        if(level && D810LevelPoseOf(*level)!=D810LevelPose::none)++level_frames;else ++level_missing;}
                    MatTiltNoteBodyLevel(alias,next_level);
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
                }
            }catch(const PreviewStartInterrupted&){Log(alias+" start_interrupted_by_stop=1");stopping=true;}
            catch(const std::exception& e){Log(alias+" failure: "+e.what());failed=true;stopping=true;}
        }catch(const std::exception& e){failed=true;stopping=true;Log(alias+" thread failure: "+e.what());}
        focus_mailbox.Disable();
        shutdown_stages.TransfersDrained();
        Log(alias+" shutdown_transfers_drained=1");
        // Exactly one Stop attempt, including ambiguous Start failure, after
        // BOTH workers have ended their current transfer/focus operations.
        if(opened && start_attempted)try{
            const bool await_peer=AwaitPreviewPeerEnd(camera_end_observed.load(),started,camera_ended,failed.load(),Retired());
            Control(WpdLiveViewOperation::Stop,await_peer);stopped=true;}
            catch(const std::exception& e){Log(alias+" stop failure: "+e.what());failed=true;stopping=true;}
        shutdown_stages.StopsAttempted();
        Log(alias+" shutdown_both_stops_attempted=1");
        try{
            if(opened){
                ComPtr<IPortableDevice> local;{std::lock_guard lock(mutex);local=device;busy=true;busy_since=Clock::now();cancelled=false;}
                Log(alias+" transport_close_begin=1");
                HRESULT hr{};{std::lock_guard io_lock(wpd_io_mutex);hr=local->Close();}
                {std::ostringstream event;event<<alias<<" transport_close_complete=1 hr=0x"<<std::hex<<static_cast<unsigned long>(hr);Log(event.str());}
                {std::lock_guard lock(mutex);busy=false;closed=hr==S_OK;device.Reset();}
                if(hr!=S_OK){failed=true;stopping=true;Log(alias+" close failed");}
            }
        }catch(const std::exception& e){failed=true;stopping=true;Log(alias+" close failure: "+e.what());}
        if(SUCCEEDED(com_status))CoUninitialize();
#if defined(A0_ENABLE_WPD_LIVE_CAPTURE_PROBE)
        owner.Retire();
#endif
        done=true;
    }
    void CancelStalled(){
        ComPtr<IPortableDevice> current;
        {std::lock_guard lock(mutex);if(busy && !cancelled && Clock::now()-busy_since>std::chrono::seconds(12)){cancelled=true;current=device;}}
        if(current){failed=true;stopping=true;Log(alias+" watchdog cancelling stalled call; lease retained until worker closes");
            Log(alias+" transport_cancel_begin=1");const auto hr=current->Cancel();
            std::ostringstream event;event<<alias<<" transport_cancel_complete=1 hr=0x"<<std::hex<<static_cast<unsigned long>(hr);Log(event.str());}
    }
};
