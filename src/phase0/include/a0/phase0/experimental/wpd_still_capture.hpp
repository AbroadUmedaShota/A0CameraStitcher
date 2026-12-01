#pragma once
#include "a0/phase0/experimental/wpd_still_core.hpp"
#include <PortableDevice.h>
#include <WpdMtpExtensions.h>

namespace a0::phase0::experimental {
inline WpdValues BuildWpdStillRequest(WpdStillOperation operation,DWORD handle=0){
    DWORD code{};bool read=true;std::vector<DWORD> arguments;
    switch(operation){
    case WpdStillOperation::Ready:code=0x90c8;read=false;break;
    case WpdStillOperation::LiveStatus:code=0x1015;arguments={0xd1a2};break;
    case WpdStillOperation::ImageQuality:code=0x1015;arguments={0x5004};break;
    case WpdStillOperation::ImageSize:code=0x1015;arguments={0x5003};break;
    case WpdStillOperation::RecordingMedia:code=0x1015;arguments={0xd10b};break;
    case WpdStillOperation::Events:code=0x90c7;break;
    case WpdStillOperation::CaptureNoAf:code=0x90c0;read=false;arguments={0xffffffff};break;
    case WpdStillOperation::ObjectInfo:code=0x1008;arguments={handle};break;
    case WpdStillOperation::Object:code=0x1009;arguments={handle};break;
    default:throw std::invalid_argument("unsupported still operation");
    }
    if((code==0x1008 || code==0x1009) && !ValidStillHandle(handle))throw std::invalid_argument("invalid still handle");
    auto request=BuildWpdLiveViewOperation(read?WpdLiveViewOperation::Frame:WpdLiveViewOperation::Start);
    if(request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,code)!=S_OK)throw std::runtime_error("still opcode");
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    if(request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&parameters)!=S_OK)throw std::runtime_error("still params");
    for(auto argument:arguments){PROPVARIANT v{};v.vt=VT_UI4;v.ulVal=argument;if(parameters->Add(&v)!=S_OK)throw std::runtime_error("still parameter");}
    return request;
}
inline bool AllowedWpdStillRequest(IPortableDeviceValues* request,bool capture_armed,std::optional<DWORD> attributable_handle){
    if(!request)return false;
    GUID category{};DWORD id{},code{};
    if(request->GetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY,&category)!=S_OK || request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,&id)!=S_OK)return false;
    PROPERTYKEY command{category,id};
    if(IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_READ_DATA) || IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER))return true;
    if(request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&code)!=S_OK)return false;
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;DWORD count{};
    if(request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args)!=S_OK || !args || args->GetCount(&count)!=S_OK || count>1)return false;
    DWORD argument{};
    if(count){PROPVARIANT v{};const auto hr=args->GetAt(0,&v);const bool typed=hr==S_OK && v.vt==VT_UI4;argument=v.ulVal;PropVariantClear(&v);if(!typed)return false;}
    if(IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE))
        return (code==0x90c8 && count==0) || (code==0x90c0 && count==1 && argument==0xffffffff && capture_armed);
    if(!IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ))return false;
    return (code==0x90c7 && count==0) ||
        (code==0x1015 && count==1 && (argument==0xd1a2 || argument==0x5004 || argument==0x5003 || argument==0xd10b)) ||
        ((code==0x1008 || code==0x1009) && count==1 && attributable_handle && ValidStillHandle(*attributable_handle) && argument==*attributable_handle);
}
// Separate last-boundary gate for event diagnostics: no Ready, property,
// object, shutter, Live or lens operation can pass this channel.
inline bool AllowedWpdStillEventDiagnosticRequest(IPortableDeviceValues* request){
    if(!AllowedWpdStillRequest(request,false,{}))return false;
    GUID category{};DWORD id{},code{};
    if(request->GetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY,&category)!=S_OK ||
        request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,&id)!=S_OK)return false;
    const PROPERTYKEY command{category,id};
    if(IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_READ_DATA) || IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER))return true;
    return request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&code)==S_OK && code==0x90c7;
}
// The owner opens/closes a correctly bound device only after BOTH Live View
// sessions close. This channel cannot reopen, retry a shutter, or delete data.
class WpdStillCaptureChannel:public WpdLiveViewCommandChannel {
public:
    WpdStillCaptureChannel(std::function<bool()> may_continue,std::function<bool()> may_cleanup):
        may_continue_(std::move(may_continue)),may_cleanup_(std::move(may_cleanup)){
        if(!may_continue_ || !may_cleanup_)throw std::invalid_argument("missing still ownership admission");
    }
    bool CaptureAttempted()const{return capture_attempted_;}
    bool CaptureConfirmed()const{return capture_confirmed_;}
    // When the single shutter command was handed to the transport (#389). Unset
    // until then. It only feeds the A/B gap log, never an ordering decision.
    std::optional<std::chrono::steady_clock::time_point> ShutterDispatchedAt()const{return shutter_dispatched_at_;}
    WpdLiveViewCommandResult Ready(){
        auto request=BuildWpdStillRequest(WpdStillOperation::Ready);auto r=Dispatch(request.Get());
        return InspectWpdLiveViewCommand(r.status,r.results.Get(),true);
    }
    void ShutterOnce(){
        if(std::exchange(shutter_requested_,true))throw std::runtime_error("shutter is single-use");
        auto request=BuildWpdStillRequest(WpdStillOperation::CaptureNoAf);
        capture_armed_=true;
        auto r=Dispatch(request.Get());
        auto result=InspectWpdLiveViewCommand(r.status,r.results.Get(),true);
        capture_confirmed_=result.Ok();
        if(!capture_confirmed_)throw std::runtime_error("still shutter completion unconfirmed; not retried");
    }
    void AuthorizeObject(const WpdStillEventLedger& ledger){
        if(!capture_attempted_ || !ledger.Handle() || attributable_handle_)throw std::runtime_error("still object attribution not established");
        attributable_handle_=ledger.Handle();
    }
    std::vector<unsigned char> Read(WpdStillOperation operation,std::uint64_t cap,
        const std::function<void(std::span<const unsigned char>)>& partial_sink={}){
        if(operation==WpdStillOperation::CaptureNoAf || operation==WpdStillOperation::Ready)throw std::invalid_argument("not a read operation");
        WpdLiveViewTransferOptions options;options.may_continue=may_continue_;options.may_cleanup=may_cleanup_;
        options.purpose=WpdPayloadPurpose::StillImage;options.max_payload_bytes=cap;options.on_chunk=partial_sink;
        options.begin_request=[&]{return BuildWpdStillRequest(operation,attributable_handle_.value_or(0));};
        auto result=ReadWpdLiveViewPayload(*this,options);
        if(!result.Ok())throw std::runtime_error("still data transfer failed: "+std::to_string(static_cast<int>(result.error)));
        return std::move(result.payload);
    }
protected:
    virtual WpdLiveViewExchange Exchange(IPortableDeviceValues*)=0;
private:
    WpdLiveViewExchange Dispatch(IPortableDeviceValues* request) final {
        const bool armed=std::exchange(capture_armed_,false);
        GUID category{};DWORD id{},code{};
        request->GetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY,&category);request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,&id);
        request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&code);
        const PROPERTYKEY command{category,id};const bool cleanup=IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER);
        if(!may_cleanup_() || (!cleanup && !may_continue_()) || !AllowedWpdStillRequest(request,armed,attributable_handle_))throw std::runtime_error("still command not admitted");
        if(code==0x90c0){capture_attempted_=true;shutter_dispatched_at_=std::chrono::steady_clock::now();}
        return Exchange(request);
    }
    std::function<bool()> may_continue_,may_cleanup_;
    bool capture_armed_{},shutter_requested_{},capture_attempted_{},capture_confirmed_{};
    std::optional<DWORD> attributable_handle_;
    std::optional<std::chrono::steady_clock::time_point> shutter_dispatched_at_;
};
using WpdStillCaptureRun = WpdStillCaptureRunCore<WpdStillCaptureChannel>;

// Single-camera capture: preflight, one shutter, collect. Pair transactions use
// WpdStillCaptureRun directly to put both shutters before either import.
inline WpdStillPayload AcquireWpdStillPayload(WpdStillCaptureChannel& channel,
    const std::function<bool()>& may_continue,
    const std::function<void(std::span<const unsigned char>)>& partial_sink,
    WpdStillCaptureObservation* observation=nullptr,WpdStillCompletionWait wait={}){
    WpdStillCaptureRun run(channel,may_continue,partial_sink,observation,wait);
    run.Preflight();
    try{run.Shutter();}
    catch(...){
        const auto shutter_error=std::current_exception();
        run.RetainUncertainShutterCandidate();
        std::rethrow_exception(shutter_error);
    }
    return run.Collect();
}
}
