#include "a0/phase0/experimental/d810_preview.hpp"
#include "a0/phase0/experimental/preview_end_restart_probe.hpp"
#include "a0/phase0/experimental/preview_focus.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include <iostream>
#include <chrono>
using namespace a0::phase0::experimental;
int main() {
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return 2;
    int failures=0,checks=0;
    auto check=[&](bool value){++checks; if(!value)++failures;};
    check(ContinuePreviewFrame(false,false,false));
    check(!ContinuePreviewFrame(true,false,false));
    check(ContinuePreviewFrame(true,true,false));
    check(!ContinuePreviewFrame(true,true,true));
    check(!ContinuePreviewFrame(false,true,true));
    for(auto op:{WpdLiveViewOperation::Start,WpdLiveViewOperation::Frame,WpdLiveViewOperation::Stop}) {
        auto request=BuildWpdLiveViewOperation(op); check(AllowedD810PreviewRequest(request.Get()));
        request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x9207);
        check(!AllowedD810PreviewRequest(request.Get()));
    }
    check(AllowedD810PreviewRequest(BuildWpdLiveViewRead(L"test",16).Get()));
    check(AllowedD810PreviewRequest(BuildWpdLiveViewEndTransfer(L"test").Get()));
    auto wrong=BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
    wrong->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_WRITE.pid);
    check(!AllowedD810PreviewRequest(wrong.Get()));
    check(!AllowedD810PreviewRequest(nullptr));
    // #416 stage A adds a separate read-only gate and leaves this one as it was: WRITE_DATA, and
    // SetDevicePropValue in either execute form, stay refused here.
    {
        auto write_data=BuildWpdLiveViewRead(L"test",16);
        write_data->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,WPD_COMMAND_MTP_EXT_WRITE_DATA.pid);
        check(!AllowedD810PreviewRequest(write_data.Get()));
        check(!AdmitD810PreviewDispatch(write_data.Get(),true,false,false));
        for(auto form:{WpdLiveViewOperation::Start,WpdLiveViewOperation::Frame}){
            auto set_value=BuildWpdLiveViewOperation(form);
            set_value->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x1016);
            check(!AllowedD810PreviewRequest(set_value.Get()));
            check(!AdmitD810PreviewDispatch(set_value.Get(),true,false,false));
            Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
            set_value->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args);
            PROPVARIANT value{};value.vt=VT_UI4;value.ulVal=0x500d;args->Add(&value);
            check(!AllowedD810PreviewRequest(set_value.Get()));
            set_value->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_WRITE.pid);
            check(!AllowedD810PreviewRequest(set_value.Get()));
        }
    }
    for(DWORD mode:{0u,1u}){
        auto request=BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
        request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x90c2);
        Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args);
        PROPVARIANT value{};value.vt=VT_UI4;value.ulVal=mode;args->Add(&value);
        check(!AllowedD810PreviewRequest(request.Get()));
        check(!AdmitD810PreviewDispatch(request.Get(),true,false,false));
    }
    for(auto action:{PreviewFocusAction::AutoFocus,PreviewFocusAction::Near,PreviewFocusAction::Far}){
        auto request=BuildPreviewFocusRequest(action);check(AllowedD810PreviewRequest(request.Get()));
        DWORD code{};request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&code);
        check(code==(action==PreviewFocusAction::AutoFocus?0x90c1u:0x9204u));
        Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args);
        DWORD count{};args->GetCount(&count);check(count==(action==PreviewFocusAction::AutoFocus?0u:2u));
        if(count==2){
            PROPVARIANT v{};args->GetAt(0,&v);check(v.vt==VT_UI4 && v.ulVal==(action==PreviewFocusAction::Near?1u:2u));PropVariantClear(&v);
            args->GetAt(1,&v);check(v.vt==VT_UI4 && v.ulVal==10);PropVariantClear(&v);
            args->Clear();v.vt=VT_UI4;v.ulVal=1;args->Add(&v);v.ulVal=500;args->Add(&v);
            check(!AllowedD810PreviewRequest(request.Get()));
        }
    }
    check(AllowedD810PreviewRequest(BuildPreviewDeviceReadyRequest().Get()));
    for(DWORD forbidden:{0x100eu,0x90c0u,0x90c2u,0x90c7u,0x90cbu,0x9205u,0x9207u}){
        auto request=BuildPreviewFocusRequest(PreviewFocusAction::AutoFocus);
        request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,forbidden);
        check(!AllowedD810PreviewRequest(request.Get()));
    }
    // #426: 0x9205 stays refused with arguments too, among them the shape of the fine drive it sits next to.
    for(auto action:{PreviewFocusAction::Near,PreviewFocusAction::Far}){
        auto request=BuildPreviewFocusRequest(action); // two arguments: direction and the fixed step
        request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x9205);
        check(!AllowedD810PreviewRequest(request.Get()));
        check(!AdmitD810PreviewDispatch(request.Get(),true,false,false));
    }
    for(auto values:{std::pair<DWORD,DWORD>{5,6},{0,0},{1,1},{640,426},{1,10}}){
        auto request=BuildPreviewFocusRequest(PreviewFocusAction::Near);
        request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x9205);
        Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args);args->Clear();
        PROPVARIANT v{};v.vt=VT_UI4;v.ulVal=values.first;args->Add(&v);v.ulVal=values.second;args->Add(&v);
        check(!AllowedD810PreviewRequest(request.Get()));
        check(!AdmitD810PreviewDispatch(request.Get(),true,false,false));
    }
    for(DWORD bad_direction:{0u,3u}){
        auto request=BuildPreviewFocusRequest(PreviewFocusAction::Near);
        Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args);args->Clear();
        PROPVARIANT v{};v.vt=VT_UI4;v.ulVal=bad_direction;args->Add(&v);v.ulVal=10;args->Add(&v);
        check(!AllowedD810PreviewRequest(request.Get()));
    }
    bool invalid_action=false;try{BuildPreviewFocusRequest(static_cast<PreviewFocusAction>(10));}catch(...){invalid_action=true;}check(invalid_action);
    // Feature gap: AF-only and bounded focus drive are separate from capture.
    {
        auto af=BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
        af->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x90c1);
        check(AllowedD810PreviewRequest(af.Get()));
        for(DWORD direction:{1u,2u}) {
            auto mf=BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
            mf->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x9204);
            Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
            mf->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args);
            PROPVARIANT v{};v.vt=VT_UI4;v.ulVal=direction;args->Add(&v);v.ulVal=10;args->Add(&v);
            check(AllowedD810PreviewRequest(mf.Get()));
        }
    }
    for(auto property:{0xd1a2u,0xd1a4u,0xd061u})check(AllowedD810PreviewRequest(D810PreviewStatusRequest(property).Get()));
    check(D810PreviewPropertyBytes(0x5001)==1);
    check(D810PreviewPropertyBytes(0x500a)==2);
    check(D810PreviewPropertyBytes(0x500d)==4);
    check(D810PreviewPropertyBytes(0x5010)==0);
    for(auto property:{0x5001u,0x500au,0x500du})check(AllowedD810PreviewRequest(D810PreviewStatusRequest(property).Get()));
    // Extended fault diagnostics read established scalar properties only;
    // their identifiers must never admit a property write.
    for(auto property:{0xd1b2u,0xd1f0u,0xd1a6u,0xd10bu}){
        check(D810PreviewPropertyBytes(property)==1);
        try{
            auto request=D810PreviewStatusRequest(property);check(AllowedD810PreviewRequest(request.Get()));
            request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x1016);
            check(!AllowedD810PreviewRequest(request.Get()));
        }catch(...){check(false);}
    }
    check(D810PreviewPropertyBytes(0x500e)==2);
    check(AllowedD810PreviewRequest(D810PreviewStatusRequest(0x500e).Get()));
    for(auto action:{PreviewFocusAction::AutoFocus,PreviewFocusAction::Near,PreviewFocusAction::Far}){
        auto request=BuildPreviewFocusRequest(action);
        check(AdmitD810PreviewDispatch(request.Get(),true,false,false));
        check(!AdmitD810PreviewDispatch(request.Get(),true,true,false));
        check(!AdmitD810PreviewDispatch(request.Get(),true,false,true));
        check(!AdmitD810PreviewDispatch(request.Get(),false,false,false));
    }
    for(auto request:{BuildWpdLiveViewOperation(WpdLiveViewOperation::Stop),BuildWpdLiveViewEndTransfer(L"test")}){
        check(AdmitD810PreviewDispatch(request.Get(),true,true,true));
        check(!AdmitD810PreviewDispatch(request.Get(),false,true,true));
    }
    check(!AdmitD810PreviewDispatch(BuildWpdLiveViewOperation(WpdLiveViewOperation::Frame).Get(),true,true,false));
    check(!AdmitD810PreviewDispatch(BuildWpdLiveViewRead(L"test",16).Get(),true,false,true));
    auto altered=D810PreviewStatusRequest(0xd1a4);
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    altered->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&parameters);
    parameters->Clear();PROPVARIANT property{};property.vt=VT_UI4;property.ulVal=0x5010;parameters->Add(&property);
    check(!AllowedD810PreviewRequest(altered.Get()));
    property.ulVal=0xd1a4;parameters->Add(&property);check(!AllowedD810PreviewRequest(altered.Get()));
    parameters.Reset();altered.Reset();
    bool bad_property=false;try{D810PreviewStatusRequest(0x5010);}catch(...){bad_property=true;}check(bad_property);
    std::vector<unsigned char> data(390,0); data[384]=0xff; data[385]=0xd8;data[388]=0xff;data[389]=0xd9;
    check(D810PreviewJpeg(data).size()==6);
    // #440: the three level angles at 52, 56 and 60 are four bytes each, big endian, unsigned
    // 16.16 degrees. A whole part of 0 to 359 is an angle; all ones and anything else is unmeasured.
    // The values are made up for the test.
    const auto put=[](std::vector<unsigned char>& bytes,size_t offset,std::uint32_t word){
        for(int i=0;i<4;++i)bytes[offset+i]=static_cast<unsigned char>(word>>(24-8*i));
    };
    const auto close_to=[](double a,double b){return std::fabs(a-b)<1e-9;};
    put(data,52,0x002d8000u);put(data,56,0x01674000u);put(data,60,0x000a0000u);
    auto level=D810PreviewLevel(data);
    check(level && level->roll.measured && close_to(level->roll.degrees,45.5) && level->roll.word==0x002d8000u);
    check(level && level->pitch.measured && close_to(level->pitch.degrees,359.25) && close_to(D810SignedDegrees(level->pitch.degrees),-0.75));
    check(level && level->yaw.measured && close_to(level->yaw.degrees,10.));
    check(level && D810LevelPoseOf(*level)==D810LevelPose::near_horizontal);
    // Little endian would give another number: the first byte is the high one.
    {auto swapped=data;put(swapped,52,0x00802d00u);auto s=D810PreviewLevel(swapped);check(s && s->roll.measured && close_to(s->roll.degrees,128.17578125));}
    // The fraction is the low two bytes over 65536, not decimal digits.
    {auto fine=data;put(fine,52,0x00000001u);auto s=D810PreviewLevel(fine);check(s && s->roll.measured && close_to(s->roll.degrees,1./65536.));
     put(fine,52,0x0167ffffu);s=D810PreviewLevel(fine);check(s && s->roll.measured && s->roll.degrees<360. && s->roll.degrees>359.99);
     put(fine,52,0x00000000u);s=D810PreviewLevel(fine);check(s && s->roll.measured && s->roll.degrees==0.);}
    // The unmeasured mark and every whole part outside 0..359 are unmeasured, on each of the three.
    for(size_t offset:{52u,56u,60u})for(auto word:{0xffffffffu,0xffff0000u,0x01680000u,0x0168ffffu,0x7fff0000u,0x80000000u,0xfffe1234u}){
        auto bad=data;put(bad,offset,word);auto s=D810PreviewLevel(bad);
        check(s.has_value()); // the payload still carries a level; only that angle is unmeasured
        const auto& angle=offset==52?s->roll:offset==56?s->pitch:s->yaw;
        check(!angle.measured && angle.degrees==0. && angle.word==word);
        const auto& other=offset==52?s->pitch:s->roll;check(other.measured);
    }
    for(auto word:{0x00000000u,0x00b40000u,0x01670000u})check(D810LevelAngleOf(word).measured);
    // Pose: a measured pitch is near horizontal; an unmeasured pitch with a measured roll is the
    // lens pointing down; neither is no value. The yaw never decides the pose.
    {auto down=data;put(down,56,0xffffffffu);put(down,60,0xffffffffu);auto s=D810PreviewLevel(down);
     check(s && D810LevelPoseOf(*s)==D810LevelPose::downward && s->roll.measured && !s->pitch.measured && !s->yaw.measured);
     put(down,52,0xffffffffu);s=D810PreviewLevel(down);check(s && D810LevelPoseOf(*s)==D810LevelPose::none);
     put(down,60,0x000a0000u);s=D810PreviewLevel(down);check(s && D810LevelPoseOf(*s)==D810LevelPose::none);
     auto pitch_only=data;put(pitch_only,52,0xffffffffu);s=D810PreviewLevel(pitch_only);
     check(s && D810LevelPoseOf(*s)==D810LevelPose::near_horizontal && !s->roll.measured);}
    // Signed form and the earlier whole-degree log form.
    check(close_to(D810SignedDegrees(0.),0.) && close_to(D810SignedDegrees(180.),180.) && close_to(D810SignedDegrees(180.5),-179.5));
    check(close_to(D810SignedDegrees(359.75),-0.25) && close_to(D810SignedDegrees(360.),0.) && close_to(D810SignedDegrees(-90.),-90.) && close_to(D810SignedDegrees(720.25),0.25));
    check(D810LegacyWholeDegrees(D810LevelAngleOf(0x01674000u))==-1 && D810LegacyWholeDegrees(D810LevelAngleOf(0x002d8000u))==45);
    check(D810LegacyWholeDegrees(D810LevelAngleOf(0x00b40000u))==180 && D810LegacyWholeDegrees(D810LevelAngleOf(0x00b50000u))==-179);
    // The log keeps roll_degrees=/pitch_degrees= and adds the fraction, the measured marks and the raw words.
    check(D810LevelLogFields(*level)==" roll_degrees=45 pitch_degrees=-1 roll=45.500 roll_measured=1 pitch=359.250 pitch_measured=1"
        " yaw_measured=1 level_raw_words=002d8000,01674000,000a0000 level_pose=near_horizontal");
    {auto down=data;put(down,56,0xffffffffu);put(down,60,0xffffffffu);
     check(D810LevelLogFields(*D810PreviewLevel(down))==" roll_degrees=45 pitch_degrees=none roll=45.500 roll_measured=1 pitch=none pitch_measured=0"
        " yaw_measured=0 level_raw_words=002d8000,ffffffff,ffffffff level_pose=downward");
     put(down,52,0x01680000u);
     check(D810LevelLogFields(*D810PreviewLevel(down))==" roll_degrees=none pitch_degrees=none roll=none roll_measured=0 pitch=none pitch_measured=0"
        " yaw_measured=0 level_raw_words=01680000,ffffffff,ffffffff level_pose=none");}
    // A payload that is not a D810 preview carries no level: too short, or no JPEG at 384.
    check(!D810PreviewLevel(std::span<const unsigned char>(data.data(),64)));
    check(!D810PreviewLevel(std::span<const unsigned char>{}));
    auto bad_level_envelope=data;bad_level_envelope[384]=0;
    check(!D810PreviewLevel(bad_level_envelope));
    bad_level_envelope=data;bad_level_envelope.back()=0;
    check(!D810PreviewLevel(bad_level_envelope));
    using LevelClock=std::chrono::steady_clock;
    const auto timestamp=LevelClock::time_point{}+std::chrono::seconds(10);
    check(D810LevelVisible(level,true,timestamp,timestamp));
    check(D810LevelVisible(level,true,timestamp,timestamp+std::chrono::milliseconds(1999)));
    check(!D810LevelVisible(level,true,timestamp,timestamp+std::chrono::seconds(2)));
    check(!D810LevelVisible(level,true,timestamp,timestamp-std::chrono::milliseconds(1)));
    check(!D810LevelVisible(level,false,timestamp,timestamp));
    check(!D810LevelVisible({},true,timestamp,timestamp));
    WpdLiveViewTransferResult ended;
    ended.error=WpdLiveViewTransferError::BeginRejected;ended.end_attempted=true;
    ended.end_result=WpdLiveViewCommandResult{WpdLiveViewResultError::MtpRejected,S_OK,S_OK,0xa00b};
    check(PreviewCameraEnded(ended));
    ended.end_attempted=false;check(!PreviewCameraEnded(ended));ended.end_attempted=true;
    ended.error=WpdLiveViewTransferError::None;check(!PreviewCameraEnded(ended));ended.error=WpdLiveViewTransferError::BeginRejected;
    ended.end_result->dispatch_status=E_FAIL;check(!PreviewCameraEnded(ended));
    ended.end_result->dispatch_status=S_OK;ended.end_result->command_status=E_FAIL;check(!PreviewCameraEnded(ended));
    ended.end_result->command_status=S_OK;ended.end_result->error=WpdLiveViewResultError::InvalidTransferSize;check(!PreviewCameraEnded(ended));
    ended.end_result.reset();ended.command_failure=WpdLiveViewCommandResult{WpdLiveViewResultError::MtpRejected,S_OK,S_OK,0xa00b};
    check(PreviewCameraEnded(ended));ended.command_failure->mtp_response=0x2019;check(!PreviewCameraEnded(ended));
    WpdLiveViewTransferResult lost;lost.error=WpdLiveViewTransferError::BeginRejected;
    lost.command_failure=WpdLiveViewCommandResult{WpdLiveViewResultError::DispatchFailed,E_WPD_DEVICE_NOT_OPEN,E_PENDING,0};
    check(PreviewSessionUnavailable(lost));lost.command_failure->dispatch_status=E_FAIL;check(!PreviewSessionUnavailable(lost));
    lost.command_failure=WpdLiveViewCommandResult{WpdLiveViewResultError::CommandFailed,S_OK,E_WPD_DEVICE_NOT_OPEN,0};
    check(PreviewSessionUnavailable(lost));lost.error=WpdLiveViewTransferError::None;check(!PreviewSessionUnavailable(lost));
    lost.error=WpdLiveViewTransferError::BeginRejected;lost.end_result=lost.command_failure;lost.command_failure.reset();
    check(!PreviewSessionUnavailable(lost));lost.end_attempted=true;check(PreviewSessionUnavailable(lost));
    lost.end_result->error=WpdLiveViewResultError::MtpRejected;check(!PreviewSessionUnavailable(lost));
    // Observed WPD command HRESULT: Windows reports the device unavailable,
    // without proving physical USB removal, battery loss, or camera timeout.
    WpdLiveViewTransferResult missing;missing.error=WpdLiveViewTransferError::BeginRejected;
    const auto no_device=HRESULT_FROM_WIN32(ERROR_NO_SUCH_DEVICE);
    missing.command_failure=WpdLiveViewCommandResult{WpdLiveViewResultError::CommandFailed,S_OK,no_device,0};
    check(PreviewDeviceUnavailable(missing));check(!PreviewCameraEnded(missing));check(!PreviewSessionUnavailable(missing));
    missing.command_failure->command_status=E_FAIL;check(!PreviewDeviceUnavailable(missing));
    missing.command_failure=WpdLiveViewCommandResult{WpdLiveViewResultError::DispatchFailed,no_device,E_PENDING,0};
    check(PreviewDeviceUnavailable(missing));
    missing.command_failure->error=WpdLiveViewResultError::MtpRejected;check(!PreviewDeviceUnavailable(missing));
    missing.command_failure=WpdLiveViewCommandResult{WpdLiveViewResultError::CommandFailed,E_FAIL,no_device,0};
    check(!PreviewDeviceUnavailable(missing));
    missing.command_failure->dispatch_status=S_OK;missing.error=WpdLiveViewTransferError::None;
    check(!PreviewDeviceUnavailable(missing));missing.error=WpdLiveViewTransferError::BeginRejected;
    missing.end_result=missing.command_failure;missing.command_failure.reset();
    check(!PreviewDeviceUnavailable(missing));missing.end_attempted=true;check(PreviewDeviceUnavailable(missing));
    missing.end_result->command_status=E_WPD_DEVICE_NOT_OPEN;check(!PreviewDeviceUnavailable(missing));
    check(PreviewControlReady(WpdLiveViewOperation::Start,0x2001));check(PreviewControlReady(WpdLiveViewOperation::Stop,0x2001));
    check(!PreviewControlReady(WpdLiveViewOperation::Start,0xa002));check(PreviewControlReady(WpdLiveViewOperation::Stop,0xa002));
    for(auto response:{0x2019u,0xa00bu,0u}){check(!PreviewControlReady(WpdLiveViewOperation::Start,response));check(!PreviewControlReady(WpdLiveViewOperation::Stop,response));}
    check(!PreviewControlReady(WpdLiveViewOperation::Frame,0x2001));
    std::array<PreviewClosedState,2> closed{{{true,true,true,true},{true,true,true,true}}};
    check(PreviewRestartAllowed(true,false,false,false,closed));
    check(!PreviewRestartAllowed(false,false,false,false,closed));
    check(!PreviewRestartAllowed(true,true,false,false,closed));
    check(!PreviewRestartAllowed(true,false,true,false,closed));
    check(!PreviewRestartAllowed(true,false,false,true,closed));
    for(int index:{0,1}){
        auto unsafe=closed;unsafe[index].closed=false;check(!PreviewRestartAllowed(true,false,false,false,unsafe));
        unsafe=closed;unsafe[index].stopped=false;check(!PreviewRestartAllowed(true,false,false,false,unsafe));
        // Preflight refused before any Start still requires closing its Open.
        unsafe=closed;unsafe[index]={true,false,false,true};check(PreviewRestartAllowed(true,false,false,false,unsafe));
        unsafe[index]={false,false,false,false};check(PreviewRestartAllowed(true,false,false,false,unsafe));
        unsafe[index]={false,true,false,false};check(!PreviewRestartAllowed(true,false,false,false,unsafe));
    }
    for(auto index:{0u,384u,385u,388u,389u}) {
        auto bad=data; bad[index]=0;
        bool rejected=false;try{D810PreviewJpeg(bad);}catch(...){rejected=true;}
        check(index==0 ? !rejected : rejected);
    }
    bool rejected=false;try{D810PreviewJpeg(std::span<const unsigned char>{});}catch(...){rejected=true;}
    check(rejected);
    PreviewEndRestartProbe end_probe;
    PreviewEndRestartObservation end_view{};end_view.sessions=1;
    check(end_probe.Next(end_view)==PreviewEndRestartAction::Wait); // Elapsed time alone never restarts.
    end_view.camera_ended=true;check(end_probe.Next(end_view)==PreviewEndRestartAction::Wait);
    end_view.joined=true;check(end_probe.Next(end_view)==PreviewEndRestartAction::Wait);
    end_view.restart_allowed=true;end_view.merge_paints=20;
    check(end_probe.Next(end_view)==PreviewEndRestartAction::Restart);
    check(end_probe.Next(end_view)==PreviewEndRestartAction::Wait); // No duplicate Start.
    end_view.sessions=2;end_view.camera_ended=false;end_view.joined=false;end_view.restart_allowed=false;
    end_view.live_fresh=true;end_view.merge_fresh=true;check(end_probe.Next(end_view)==PreviewEndRestartAction::Wait);
    end_view.merge_paints=25;check(end_probe.Next(end_view)==PreviewEndRestartAction::Complete);
    check(end_probe.Completed() && end_probe.Next(end_view)==PreviewEndRestartAction::Complete);
    for(int stage:{0,1}){PreviewEndRestartProbe failed;PreviewEndRestartObservation state{};state.sessions=1;
        if(stage){state.camera_ended=true;state.joined=true;state.restart_allowed=true;check(failed.Next(state)==PreviewEndRestartAction::Restart);state.sessions=2;}
        state.unexpected_failure=true;check(failed.Next(state)==PreviewEndRestartAction::Fail);
        state.unexpected_failure=false;check(failed.Next(state)==PreviewEndRestartAction::Fail);}
    wrong.Reset();
    CoUninitialize(); std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
