#pragma once
// The common core of the Live worker of one camera body, shared by the camera of the development preview and by the camera of the product
// camera agent. It opens the body, checks the registered identity, reads the three preparation properties, waits for every body of the
// pair, starts the Live View, reads and decodes the frames, stops it once, closes the body and cancels a call that stalls.
//
// The core has no send port of its own. Dispatch is final and hands the request to Derived::Send, and the derived camera writes that
// one function with its own checks. The core has no default for anything the derived camera decides: Send, IdentityMapPath,
// RunCleanupOnly, BetweenFrames, OnTransferFailed, OnTransferEnded, OnFrame, OnFirstFrameLocked, OnFrameStored, OnLoopEnd and OnWorkerEnd are called on
// the derived type, so a camera that does not write one of them does not compile. The core names no environment variable and no
// identity map location: the camera gives it through IdentityMapPath, and DiscoverRegistered takes it as an argument.
//
// Read once per translation unit, inside the anonymous namespace of the host's main file (the header holds functions and types with
// internal linkage, so reading it again in the same unit would define them twice). It is included after the host defined Log(const std::string&) (a host that does not
// define it does not link), and after the host wrote `using Microsoft::WRL::ComPtr;` and included, at file scope: <wincodec.h>, <atomic>, <chrono>, <mutex>, <optional>,
// <span>, <sstream>, <thread>, <filesystem>, <string>, <utility>, <vector>, the WPD headers, and these project headers: d810_level_average.hpp, d810_live_frame.hpp,
// wpd_live_view_transfer.hpp, preview_shutdown.hpp, preview_lifecycle.hpp, hardware_process_lease.hpp and wpd_identity.hpp. The core uses only IdentityMap and DeriveWpdStableIdentity from the identity header: the
// development window includes wpd_transport.hpp (which includes wpd_identity.hpp), the product Agent includes wpd_identity.hpp alone and neither
// wpd_transport.hpp nor phase0.hpp.
using Clock=std::chrono::steady_clock;
void Check(HRESULT hr,const char* step){if(hr!=S_OK){std::ostringstream s;s<<step<<" hr=0x"<<std::hex<<static_cast<unsigned long>(hr);throw std::runtime_error(s.str());}}
WpdValues Values(){WpdValues v;Check(CoCreateInstance(CLSID_PortableDeviceValues,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&v)),"values");return v;}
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
// A registered body that was found on the bus: its alias and the WPD id it answers under.
struct RegisteredCamera {std::string alias;std::wstring id;};
// A D810 found on the bus: its WPD id and the identity read from the opened body.
struct FoundCamera {std::wstring id;std::string identity;};
// Why the look for the bodies of a Live ended with no body to start with. The cause is one of these fixed words and nothing else: the
// camera agent writes the word into its log, so no text of an exception, no code of the system, no identity and no path ever reaches it.
//   NoneFound     the bus was read and no registered body is on it
//   Duplicate     two bodies answer under one registered identity
//   Registration  the registered identities cannot be used: none registered, an empty one, two aliases with one identity, or the map cannot be read
//   Bus           the list of devices of the system could not be read, or it is too long
//   Placement     what was found does not fit the registered aliases (the session's own check, after the look)
//   Other         anything else
enum class LiveLookRefusal {NoneFound,Duplicate,Registration,Bus,Placement,Other};
constexpr const char* LiveLookRefusalWord(LiveLookRefusal refusal){
    switch(refusal){
    case LiveLookRefusal::NoneFound:return "none-found";
    case LiveLookRefusal::Duplicate:return "duplicate";
    case LiveLookRefusal::Registration:return "registration";
    case LiveLookRefusal::Bus:return "bus";
    case LiveLookRefusal::Placement:return "placement";
    case LiveLookRefusal::Other:return "other";
    }
    return "other";
}
// The refusal of a look for the Live. Its text is the fixed word of its cause, so even a caller that prints it prints nothing else.
struct LiveLookRefused:std::runtime_error {
    LiveLookRefusal reason;
    explicit LiveLookRefused(LiveLookRefusal cause):std::runtime_error(LiveLookRefusalWord(cause)),reason(cause){}
};
// Pairs every registered alias (alias and identity from the map, in map order) with the one body found for it, and refuses anything else:
// no registered alias, two aliases with one identity, an alias without a body, two bodies with one identity, or a body that no alias
// names. Opens nothing.
std::vector<RegisteredCamera> MatchRegisteredCameras(const std::vector<std::pair<std::string,std::string>>& registered,const std::vector<FoundCamera>& found){
    if(registered.empty())throw std::runtime_error("no registered camera");
    for(size_t i=0;i<registered.size();++i){
        if(registered[i].second.empty())throw std::runtime_error("registered identity is empty");
        for(size_t j=i+1;j<registered.size();++j)if(registered[i].second==registered[j].second)throw std::runtime_error("registered identities are not distinct");
    }
    std::vector<RegisteredCamera> result;
    for(const auto& [alias,identity]:registered){
        const FoundCamera* match=nullptr;
        for(const auto& body:found)if(body.identity==identity){
            if(match)throw std::runtime_error("duplicate binding");
            match=&body;
        }
        if(!match)throw std::runtime_error("registered camera not found");
        result.push_back({alias,match->id});
    }
    for(const auto& body:found){
        bool named=false;
        for(const auto& entry:registered)if(entry.second==body.identity)named=true;
        if(!named)throw std::runtime_error("unbound D810");
    }
    return result;
}
// The registered bodies on the bus. The location of the identity map is the caller's argument; the core has no default for it.
// This opens every D810 once, for reading, to read its identity, so the caller runs it only inside the press that starts the Live View
// and never at start-up or when a state is asked for.
std::vector<RegisteredCamera> DiscoverRegistered(const std::filesystem::path& map_path){
    IdentityMap map(map_path);
    std::vector<std::pair<std::string,std::string>> registered;
    for(const char* alias:{"CAM-A","CAM-B"})if(const auto identity=map.FindIdentity(alias))registered.emplace_back(alias,*identity);
    if(registered.empty())throw std::runtime_error("no registered camera");
    ComPtr<IPortableDeviceManager> manager;Check(CoCreateInstance(CLSID_PortableDeviceManager,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&manager)),"manager");
    Check(manager->RefreshDeviceList(),"refresh");DWORD count{};Check(manager->GetDevices(nullptr,&count),"device count");
    if(count>32)throw std::runtime_error("device count limit");
    std::vector<PWSTR> ids(count,nullptr);
    struct Free {std::vector<PWSTR>& ids;~Free(){for(auto id:ids)CoTaskMemFree(id);}} free{ids};
    Check(manager->GetDevices(ids.data(),&count),"devices");
    std::vector<FoundCamera> found;
    for(DWORD i=0;i<count;++i){
        DWORD n{};if(manager->GetDeviceFriendlyName(ids[i],nullptr,&n)!=S_OK || n==0 || n>4096)continue;
        std::wstring name(n,L'\0');Check(manager->GetDeviceFriendlyName(ids[i],name.data(),&n),"friendly name");
        if(name.find(L"D810")==std::wstring::npos)continue;
        auto device=Open(ids[i],GENERIC_READ);std::string identity;
        try{identity=Identity(device.Get());}catch(...){device->Close();throw;}
        Check(device->Close(),"discovery close");
        found.push_back({ids[i],std::move(identity)});
    }
    auto result=MatchRegisteredCameras(registered,found);
    Log("inventory registered="+std::to_string(registered.size())+" bound="+std::to_string(result.size())+" SDK=0");
    return result;
}
// The same pairing for a Live in which a registered body that is not on the bus is left out, and so is a D810 that no registered alias
// names (one that another program uses, for instance): only a body whose identity is a registered one is paired, and a body with any other
// identity, an empty one included, is not in the result and is never opened, sent to or named again. The result holds the aliases that
// have a body, in map order (a part of the registered aliases, in their order), and at least one. These stay refusals, each with its
// fixed word (LiveLookRefused): no registered alias, an empty registered identity, two aliases with one identity (Registration), two
// bodies with one registered identity (Duplicate) and no registered body at all (NoneFound). Opens nothing. MatchRegisteredCameras is
// not changed: it still refuses a body that no alias names.
std::vector<RegisteredCamera> MatchRegisteredCamerasPresent(const std::vector<std::pair<std::string,std::string>>& registered,const std::vector<FoundCamera>& found){
    if(registered.empty())throw LiveLookRefused(LiveLookRefusal::Registration);
    for(size_t i=0;i<registered.size();++i){
        if(registered[i].second.empty())throw LiveLookRefused(LiveLookRefusal::Registration);
        for(size_t j=i+1;j<registered.size();++j)if(registered[i].second==registered[j].second)throw LiveLookRefused(LiveLookRefusal::Registration);
    }
    std::vector<RegisteredCamera> result;
    for(const auto& [alias,identity]:registered){
        const FoundCamera* match=nullptr;
        for(const auto& body:found)if(body.identity==identity){
            if(match)throw LiveLookRefused(LiveLookRefusal::Duplicate);
            match=&body;
        }
        if(match)result.push_back({alias,match->id});
    }
    if(result.empty())throw LiveLookRefused(LiveLookRefusal::NoneFound);
    return result;
}
// The identity of one D810 for the look of a Live, or nothing when this body cannot be read. A body that cannot be opened, whose identity
// cannot be read or comes back empty, or whose handle does not close cleanly is left out of the look (it is "not found") and does not stop
// the look for the others, for instance because another program holds it. The handle that was opened is closed on every path, the one of a
// failed read included. `open` returns the handle, `identity_of` the identity read from it, `close` closes it; each may throw.
template<class Device,class OpenFn,class IdentityFn,class CloseFn>
std::optional<std::string> ReadLiveBodyIdentity(OpenFn&& open,IdentityFn&& identity_of,CloseFn&& close){
    Device device{};
    try{device=open();}catch(...){return std::nullopt;}
    std::optional<std::string> identity;
    try{auto value=identity_of(device);if(!value.empty())identity=std::move(value);}catch(...){}
    try{close(device);}catch(...){return std::nullopt;}
    return identity;
}
// The registered bodies on the bus, for a Live that goes on with the bodies that are found (MatchRegisteredCamerasPresent). It reads the
// bus the way DiscoverRegistered does, and the same rules hold for when it may run: it opens every D810 once, for reading, so the caller
// runs it only inside the press that starts the Live View. A D810 that cannot be read is left out and counted (unreadable); one that no
// alias names is left out of the result and counted (ignored). The list of devices of the system failing is still a failure of the whole
// look. Every refusal is a LiveLookRefused with its fixed word. The strict DiscoverRegistered stays for the callers that need every
// registered body.
std::vector<RegisteredCamera> DiscoverRegisteredPresent(const std::filesystem::path& map_path){
    std::vector<std::pair<std::string,std::string>> registered;
    try{
        IdentityMap map(map_path);
        for(const char* alias:{"CAM-A","CAM-B"})if(const auto identity=map.FindIdentity(alias))registered.emplace_back(alias,*identity);
    }catch(...){throw LiveLookRefused(LiveLookRefusal::Registration);}
    if(registered.empty())throw LiveLookRefused(LiveLookRefusal::Registration);
    std::vector<FoundCamera> found;
    std::size_t unreadable=0;
    try{
        ComPtr<IPortableDeviceManager> manager;Check(CoCreateInstance(CLSID_PortableDeviceManager,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&manager)),"manager");
        Check(manager->RefreshDeviceList(),"refresh");DWORD count{};Check(manager->GetDevices(nullptr,&count),"device count");
        if(count>32)throw std::runtime_error("device count limit");
        std::vector<PWSTR> ids(count,nullptr);
        struct Free {std::vector<PWSTR>& ids;~Free(){for(auto id:ids)CoTaskMemFree(id);}} free{ids};
        Check(manager->GetDevices(ids.data(),&count),"devices");
        for(DWORD i=0;i<count;++i){
            DWORD n{};if(manager->GetDeviceFriendlyName(ids[i],nullptr,&n)!=S_OK || n==0 || n>4096)continue;
            std::wstring name(n,L'\0');Check(manager->GetDeviceFriendlyName(ids[i],name.data(),&n),"friendly name");
            if(name.find(L"D810")==std::wstring::npos)continue;
            const auto identity=ReadLiveBodyIdentity<ComPtr<IPortableDevice>>(
                [&]{return Open(ids[i],GENERIC_READ);},
                [](ComPtr<IPortableDevice>& device){return Identity(device.Get());},
                [](ComPtr<IPortableDevice>& device){Check(device->Close(),"discovery close");});
            if(!identity){++unreadable;continue;}
            found.push_back({ids[i],*identity});
        }
    }catch(...){throw LiveLookRefused(LiveLookRefusal::Bus);}
    try{
        auto result=MatchRegisteredCamerasPresent(registered,found);
        Log("inventory registered="+std::to_string(registered.size())+" bound="+std::to_string(result.size())+" SDK=0 ignored="+
            std::to_string(found.size()-result.size())+" unreadable="+std::to_string(unreadable));
        return result;
    }catch(const LiveLookRefused&){
        Log("inventory_refused registered="+std::to_string(registered.size())+" d810="+std::to_string(found.size())+" unreadable="+std::to_string(unreadable)+" SDK=0");
        throw;
    }
}
// A read of one property that the body itself answered with a response code other than "OK", with nothing else wrong on the way (the
// command was dispatched and the driver reported no failure of its own). It is a std::runtime_error with the same text as every other
// failed read, so a caller that does not name this type sees no difference. #426 stage 4: the hold for a still capture takes it as
// "Live View is not on" and not as a failure of the camera.
struct PreviewPropertyRejected final:std::runtime_error {using std::runtime_error::runtime_error;};
// What the bodies of one pair share. The host builds it from its own variables, so every camera of the pair reads the same stop flags.
struct LivePairShared {
    std::atomic<bool>& stopping;
    std::atomic<bool>& camera_end_observed;
    std::atomic<unsigned>& ready_count;
    std::size_t camera_count;
    std::mutex& wpd_io;
    PreviewShutdownStages& shutdown;
};
template<class Derived>
struct LiveCameraCore:WpdLiveViewCommandChannel {
    std::atomic<bool>& stopping;std::atomic<bool>& camera_end_observed;std::atomic<unsigned>& ready_count;
    std::mutex& wpd_io_mutex;PreviewShutdownStages& shutdown_stages;const std::size_t camera_count;
    std::string alias;std::wstring id;std::mutex mutex;ComPtr<IPortableDevice> device;
    Pixels pixels;std::uint64_t frames{},changed{},last_hash{};
    std::optional<D810LevelSample> level;
    D810LevelHistory level_history; // about the last two seconds of `level`, for the one-second mean (#440)
    std::uint64_t level_frames{},level_missing{};
    std::wstring failure_status{L"映像取得・制御に失敗しました"};
    DWORD focus_mode{0xffffffff}; // the focus mode word read before the start (read only); guarded by `mutex`
    // The identity that was read from this session when it was opened, kept once it matched the registered alias; guarded by `mutex`.
    // It is compared with the registered identity only and is never written to a log. The development preview does not read it.
    std::string opened_identity;
    Clock::time_point first{},last{},busy_since{};std::atomic<bool> done{},failed{};
    Clock::time_point send_deadline{Clock::time_point::max()};
    bool admission_cancelled{},frame_dispatched{};
    std::optional<WpdLiveViewCommandResult> start_result;
    bool busy{},cancelled{},opened{},start_attempted{},started{},stopped{},closed{},live_off_confirmed{},camera_ended{};
    // The only way a request leaves the core: to the derived camera's Send.
    WpdLiveViewExchange Dispatch(IPortableDeviceValues* request) final {return Self().Send(request);}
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
            // The body's own "no": the begin or the END carries a response code that is not "OK" (as PreviewCameraEnded reads the end of
            // Live View from a frame), and no command of the transfer failed on the way to the body (a dispatch that failed, a reply
            // without a status, a failure that the driver reports) or was cut short (a stop, a limit, an END that was not let through).
            const auto answered=[](const std::optional<WpdLiveViewCommandResult>& part){
                return part && part->error==WpdLiveViewResultError::MtpRejected && part->dispatch_status==S_OK && part->command_status==S_OK;};
            const auto carried=[](const std::optional<WpdLiveViewCommandResult>& part){
                return !part || (part->error!=WpdLiveViewResultError::DispatchFailed && part->error!=WpdLiveViewResultError::MissingResults &&
                    part->error!=WpdLiveViewResultError::MissingCommandStatus && part->error!=WpdLiveViewResultError::CommandFailed);};
            const bool by_body=(result.error==WpdLiveViewTransferError::BeginRejected || result.error==WpdLiveViewTransferError::EmptyPayload ||
                    result.error==WpdLiveViewTransferError::EndRejected) &&
                (result.end_error==WpdLiveViewTransferError::None || result.end_error==WpdLiveViewTransferError::EndRejected) &&
                carried(result.command_failure) && carried(result.end_result) &&
                (answered(result.command_failure) || (result.end_attempted && answered(result.end_result)));
            if(by_body)throw PreviewPropertyRejected(detail.str());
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
                IdentityMap map(Self().IdentityMapPath());
                auto identity=Identity(local.Get());
                const auto actual_alias=map.FindAlias(identity);
                if(!actual_alias || *actual_alias!=alias)throw std::runtime_error("current camera identity does not match registered alias");
                {std::lock_guard lock(mutex);opened_identity=std::move(identity);}
                }
                if(stopping)throw std::runtime_error("stopped before start");
                if(!Self().RunCleanupOnly()){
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
                while(ready_count<camera_count && !stopping && Clock::now()<ready_deadline)std::this_thread::sleep_for(std::chrono::milliseconds(10));
                if(stopping || ready_count!=camera_count)throw std::runtime_error("both camera preflights must pass before either start");
                start_attempted=true;Control(WpdLiveViewOperation::Start);started=true;
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                ComPtr<IWICImagingFactory> factory;Check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"WIC factory");
                while(!stopping){
                    Self().BetweenFrames(); // the host's work between two frames, before any command of the turn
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
                        Self().OnTransferFailed(result);
                        throw std::runtime_error("frame transfer failed");
                    }
                    Self().OnTransferEnded(); // the END of this frame was confirmed; the decode below sends nothing
                    if(stopping)break; // Transfer was drained, do not publish a stopped frame.
                    auto next=Decode(factory.Get(),D810PreviewJpeg(result.payload));
                    const auto next_level=D810PreviewLevel(result.payload);
                    Self().OnFrame(result.payload,next);
                    if(!frames){
                        // Diagnostic numeric words only, never image/header dumps.
                        std::ostringstream words;words<<alias<<" level_header_words="<<std::hex;
                        for(size_t offset:{52u,54u,56u,58u})words<<((static_cast<unsigned>(result.payload[offset])<<8)|result.payload[offset+1])<<',';
                        Log(words.str());
                    }
                    std::uint64_t hash=1469598103934665603ull;for(auto byte:next.bytes){hash^=byte;hash*=1099511628211ull;}
                    {std::lock_guard lock(mutex);auto now=Clock::now();if(!frames){first=now;
                        Self().OnFirstFrameLocked();
                    }last=now;++frames;if(frames>1 && hash!=last_hash)++changed;last_hash=hash;pixels=std::move(next);
                        level=next_level;if(level)level_history.Add(now,*level);else level_history.Clear();
                        if(level && D810LevelPoseOf(*level)!=D810LevelPose::none)++level_frames;else ++level_missing;}
                    Self().OnFrameStored(next_level);
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
                }
            }catch(const PreviewStartInterrupted&){Log(alias+" start_interrupted_by_stop=1");stopping=true;}
            catch(const std::exception& e){Log(alias+" failure: "+e.what());failed=true;stopping=true;}
        }catch(const std::exception& e){failed=true;stopping=true;Log(alias+" thread failure: "+e.what());}
        Self().OnLoopEnd();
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
        Self().OnWorkerEnd();
        done=true;
    }
    void CancelStalled(){
        ComPtr<IPortableDevice> current;
        {std::lock_guard lock(mutex);if(busy && !cancelled && Clock::now()-busy_since>std::chrono::seconds(12)){cancelled=true;current=device;}}
        if(current){failed=true;stopping=true;Log(alias+" watchdog cancelling stalled call; lease retained until worker closes");
            Log(alias+" transport_cancel_begin=1");const auto hr=current->Cancel();
            std::ostringstream event;event<<alias<<" transport_cancel_complete=1 hr=0x"<<std::hex<<static_cast<unsigned long>(hr);Log(event.str());}
    }
protected:
    explicit LiveCameraCore(LivePairShared& shared,std::string camera_alias={},std::wstring camera_id={}):
        stopping(shared.stopping),camera_end_observed(shared.camera_end_observed),ready_count(shared.ready_count),
        wpd_io_mutex(shared.wpd_io),shutdown_stages(shared.shutdown),camera_count(shared.camera_count),
        alias(std::move(camera_alias)),id(std::move(camera_id)){}
private:
    Derived& Self(){return static_cast<Derived&>(*this);}
};
