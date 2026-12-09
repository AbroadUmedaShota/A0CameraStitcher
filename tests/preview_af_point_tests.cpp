// AF frame of the development preview (#426). Synthetic bytes and a fake body only: no camera, no device.
#include "a0/phase0/experimental/preview_af_point.hpp"
#include <climits>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
using namespace a0::phase0::experimental;
namespace {
int checks=0,failures=0;
void check(bool value,const char* what){++checks;if(!value){++failures;std::cout<<"FAILED "<<what<<"\n";}}
#define CHECK(...) check((__VA_ARGS__),#__VA_ARGS__)
void PutWord(std::vector<unsigned char>& data,size_t offset,int value){
    data[offset]=static_cast<unsigned char>((value>>8)&0xff);data[offset+1]=static_cast<unsigned char>(value&0xff);
}
// A frame with the 384-byte prefix and a six byte JPEG-shaped body, and a header that fits a 640x426 picture.
std::vector<unsigned char> Payload(){
    std::vector<unsigned char> data(390,0);
    data[384]=0xff;data[385]=0xd8;data[388]=0xff;data[389]=0xd9;
    PutWord(data,8,640);PutWord(data,10,426);
    PutWord(data,12,1280);PutWord(data,14,852);
    PutWord(data,24,160);PutWord(data,26,120);
    PutWord(data,28,500);PutWord(data,30,300);
    data[48]=2;data[37]=0;
    return data;
}
void HeaderWords(){
    auto data=Payload();
    const auto words=D810PreviewAfWords(data);
    CHECK(words.has_value());
    CHECK(words->live_width==640 && words->live_height==426);
    CHECK(words->image_width==1280 && words->image_height==852);
    CHECK(words->frame_width==160 && words->frame_height==120);
    CHECK(words->center_x==500 && words->center_y==300);
    CHECK(words->focus_mark==2 && words->FocusReported());
    // Big-endian, not little-endian: a swapped word reads as another number.
    data[12]=0x00;data[13]=0x05;CHECK(D810PreviewAfWords(data)->image_width==5);
    data[12]=0x05;data[13]=0x00;CHECK(D810PreviewAfWords(data)->image_width==1280);
    // Signed: 0xFFFF is -1, 0x8000 is -32768, 0x7FFF is 32767.
    PutWord(data,28,0xffff);CHECK(D810PreviewAfWords(data)->center_x==-1);
    PutWord(data,28,0x8000);CHECK(D810PreviewAfWords(data)->center_x==-32768);
    PutWord(data,28,0x7fff);CHECK(D810PreviewAfWords(data)->center_x==32767);
    // The mark byte: the public driver reads "!= 1" as focused. Reported only, never an optical decision.
    data=Payload();data[48]=1;CHECK(!D810PreviewAfWords(data)->FocusReported());
    data[48]=0;CHECK(D810PreviewAfWords(data)->FocusReported());
    data[37]=2;CHECK(D810PreviewAfWords(data)->orientation_byte==2);
    // Without the D810 envelope there are no words at all.
    data=Payload();data[384]=0;CHECK(!D810PreviewAfWords(data));
    data=Payload();CHECK(!D810PreviewAfWords(std::span<const unsigned char>(data.data(),100)));
    CHECK(!D810PreviewAfWords(std::span<const unsigned char>{}));
}
void Validation(){
    const auto reject=[](std::vector<unsigned char> data,unsigned jw=640,unsigned jh=426){
        D810AfReject reason{};const auto frame=D810PreviewAfFrame(data,jw,jh,&reason);
        return std::pair<bool,D810AfReject>{frame.has_value(),reason};
    };
    auto good=reject(Payload());CHECK(good.first && good.second==D810AfReject::None);
    // Image size: zero, negative and 16 bit overflow are unknown.
    for(int bad:{0,-1,-32768}){
        auto data=Payload();PutWord(data,12,bad);CHECK(reject(data).second==D810AfReject::ImageSize);
        data=Payload();PutWord(data,14,bad);CHECK(reject(data).second==D810AfReject::ImageSize);
    }
    CHECK(reject(Payload(),0,426).second==D810AfReject::ImageSize);
    CHECK(reject(Payload(),640,0).second==D810AfReject::ImageSize);
    // The ratio of the header's image size to the JPEG's: 2 percent is the limit.
    {
        auto data=Payload();PutWord(data,12,1280);PutWord(data,14,852);
        CHECK(reject(data,640,426).first);CHECK(reject(data,639,426).first);CHECK(reject(data,640,430).first);
        CHECK(reject(data,640,426*2).second==D810AfReject::AspectMismatch);
        CHECK(reject(data,426,640).second==D810AfReject::AspectMismatch);
        CHECK(reject(data,640,480).second==D810AfReject::AspectMismatch); // 4:3 against 3:2
        // Just inside / just outside 2 percent of 1280/852.
        PutWord(data,12,1000);PutWord(data,14,1000);
        CHECK(reject(data,1020,1000).first);CHECK(reject(data,1021,1000).second==D810AfReject::AspectMismatch);
        CHECK(reject(data,985,1000).first);CHECK(reject(data,975,1000).second==D810AfReject::AspectMismatch);
    }
    // Frame size: zero, larger than the image.
    for(int bad:{0,-5,1281}){
        auto data=Payload();PutWord(data,24,bad);CHECK(reject(data).second==D810AfReject::FrameSize);
    }
    for(int bad:{0,-5,853}){
        auto data=Payload();PutWord(data,26,bad);CHECK(reject(data).second==D810AfReject::FrameSize);
    }
    {auto data=Payload();PutWord(data,24,1280);PutWord(data,26,852);CHECK(reject(data).first);}
    // Centre: inside [0, size).
    for(int bad:{-1,1280,32767}){auto data=Payload();PutWord(data,28,bad);CHECK(reject(data).second==D810AfReject::Center);}
    for(int bad:{-1,852,32767}){auto data=Payload();PutWord(data,30,bad);CHECK(reject(data).second==D810AfReject::Center);}
    {auto data=Payload();PutWord(data,28,0);PutWord(data,30,0);CHECK(reject(data).first);}
    {auto data=Payload();PutWord(data,28,1279);PutWord(data,30,851);CHECK(reject(data).first);}
    // The live size words are not geometry: an odd value there does not make the frame unknown.
    {auto data=Payload();PutWord(data,8,0);PutWord(data,10,-3);CHECK(reject(data).first);}
    // No envelope: unknown.
    {auto data=Payload();data[385]=0;D810AfReject reason{};CHECK(!D810PreviewAfFrame(data,640,426,&reason) && reason!=D810AfReject::None);}
    // All-zero header, as a body that does not fill the words would send.
    {auto data=Payload();for(size_t i=0;i<384;++i)data[i]=0;CHECK(!reject(data).first);}
}
void Display(){
    D810AfHeader h;h.image_width=1280;h.image_height=852;h.frame_width=160;h.frame_height=120;h.center_x=640;h.center_y=426;
    const PreviewAfRect picture{100,200,640,426};
    const auto rect=PreviewAfFrameOnDisplay(h,picture);
    CHECK(rect && rect->left==100+280 && rect->top==200+183 && rect->width==80 && rect->height==60);
    // The whole-picture frame maps to the whole picture, in any picture size.
    h.frame_width=1280;h.frame_height=852;
    const auto whole=PreviewAfFrameOnDisplay(h,picture);
    CHECK(whole && whole->left==100 && whole->top==200 && whole->width==640 && whole->height==426);
    CHECK(!PreviewAfFrameOnDisplay(h,PreviewAfRect{0,0,0,10}));
    CHECK(!PreviewAfFrameOnDisplay(h,PreviewAfRect{0,0,10,0}));
    D810AfHeader empty;CHECK(!PreviewAfFrameOnDisplay(empty,picture));
}
void LogThrottle(){
    using Clock=std::chrono::steady_clock;
    const auto t0=Clock::time_point{}+std::chrono::seconds(100);
    PreviewAfLogThrottle throttle;
    auto a=D810PreviewAfWords(Payload());auto b=a;b->center_x+=10;
    CHECK(throttle.ShouldLog(a,D810AfReject::None,t0));                                 // the first frame
    CHECK(!throttle.ShouldLog(a,D810AfReject::None,t0+std::chrono::milliseconds(20)));   // unchanged
    CHECK(!throttle.ShouldLog(b,D810AfReject::None,t0+std::chrono::milliseconds(500)));  // changed, but within a second
    CHECK(throttle.ShouldLog(b,D810AfReject::None,t0+std::chrono::milliseconds(1100)));  // changed, a second later
    CHECK(!throttle.ShouldLog(b,D810AfReject::None,t0+std::chrono::seconds(4)));         // unchanged: heartbeat not due
    CHECK(throttle.ShouldLog(b,D810AfReject::None,t0+std::chrono::milliseconds(6200)));  // heartbeat after five seconds
    // A frame that becomes unusable is a change too.
    CHECK(throttle.ShouldLog(b,D810AfReject::Center,t0+std::chrono::seconds(8)));
    // A thousand frames at 50 per second produce a handful of lines, not a thousand.
    PreviewAfLogThrottle busy;unsigned lines{};auto words=a;
    for(int i=0;i<1000;++i){words->center_x=500+(i%7);if(busy.ShouldLog(words,D810AfReject::None,t0+std::chrono::milliseconds(20*i)))++lines;}
    CHECK(lines<=21);
    const auto text=DescribeD810AfWords(a,D810AfReject::None);
    CHECK(text.find("usable=1")!=std::string::npos && text.find("commands_sent=0")!=std::string::npos);
    CHECK(DescribeD810AfWords({},D810AfReject::ImageSize)=="af_header_words=unavailable");
}
// ---- stage 2 ------------------------------------------------------------------------------------
using Clock=PreviewAfClock;
const Clock::time_point kT0=Clock::time_point{}+std::chrono::seconds(1000);
WpdValues Reply(bool final_reply=false,DWORD mtp=0x2001){
    WpdValues result;
    CoCreateInstance(CLSID_PortableDeviceValues,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&result));
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT,S_OK);
    if(final_reply)result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE,mtp);
    return result;
}
WpdLiveViewExchange FinalReply(DWORD mtp=0x2001){return {S_OK,Reply(true,mtp)};}
WpdLiveViewExchange CommandFailedReply(){auto result=Reply();result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT,E_FAIL);return {S_OK,result};}
// A request of the without-data-phase form with an operation and typed 32 bit arguments.
WpdValues Request(DWORD opcode,std::initializer_list<std::pair<VARTYPE,DWORD>> arguments){
    auto request=BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
    request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,opcode);
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
    request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args);
    args->Clear();
    for(const auto& [type,number]:arguments){PROPVARIANT value{};value.vt=type;value.ulVal=number;args->Add(&value);}
    return request;
}
WpdValues WithCommand(WpdValues request,const PROPERTYKEY& command){
    request->SetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY,command.fmtid);
    request->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,command.pid);
    return request;
}
void Gate(){
    const PreviewAfBounds bounds{1280,852,kT0};
    const auto now=kT0+std::chrono::milliseconds(100);
    const auto allowed=[&](const WpdValues& request){return AllowedPreviewAfPointRequest(request.Get(),bounds,now);};
    // What is admitted: 0x9205, two UINT32 values, inside the bounds.
    CHECK(allowed(BuildPreviewAfPointRequest(0,0)));
    CHECK(allowed(BuildPreviewAfPointRequest(640,426)));
    CHECK(allowed(BuildPreviewAfPointRequest(1279,851)));
    CHECK(allowed(BuildPreviewAfPointRequest(1279,0)));
    CHECK(allowed(BuildPreviewAfPointRequest(0,851)));
    // The range is exclusive at the size, on each axis, and 32 bit values do not wrap.
    CHECK(!allowed(BuildPreviewAfPointRequest(1280,0)));
    CHECK(!allowed(BuildPreviewAfPointRequest(0,852)));
    CHECK(!allowed(BuildPreviewAfPointRequest(1280,852)));
    CHECK(!allowed(BuildPreviewAfPointRequest(0xffffffffu,0)));
    CHECK(!allowed(BuildPreviewAfPointRequest(0,0xffffffffu)));
    CHECK(!allowed(BuildPreviewAfPointRequest(0x10000,0)));
    // Type and count: exactly two UINT32.
    CHECK(allowed(Request(0x9205,{{VT_UI4,5},{VT_UI4,6}})));
    CHECK(!allowed(Request(0x9205,{{VT_I4,5},{VT_UI4,6}})));
    // (The WPD collection keeps one type for all its items, so the type of the first value is the type of both.)
    CHECK(!allowed(Request(0x9205,{{VT_I4,5},{VT_I4,6}})));
    CHECK(!allowed(Request(0x9205,{{VT_UI2,5},{VT_UI2,6}})));
    CHECK(!allowed(Request(0x9205,{{VT_UI1,5},{VT_UI1,6}})));
    CHECK(!allowed(Request(0x9205,{})));
    CHECK(!allowed(Request(0x9205,{{VT_UI4,5}})));
    CHECK(!allowed(Request(0x9205,{{VT_UI4,5},{VT_UI4,6},{VT_UI4,0}})));
    // Every other operation is refused with otherwise acceptable arguments: the neighbours of the
    // AF point operation, the Live View and focus operations, capture and property writes.
    for(DWORD opcode:{0x9206u,0x9207u,0x90c2u,0x90c0u,0x90c1u,0x90c7u,0x90c8u,0x9204u,0x9201u,0x9202u,0x9203u,0x1015u,0x1016u,0x1014u,0x100eu,0x0000u,0x9a05u,0x92050u}){
        CHECK(!allowed(Request(opcode,{{VT_UI4,5},{VT_UI4,6}})));
        CHECK(!allowed(Request(opcode,{})));
    }
    // Other command forms are refused even with 0x9205 and good arguments.
    CHECK(!allowed(WithCommand(Request(0x9205,{{VT_UI4,5},{VT_UI4,6}}),WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ)));
    CHECK(!allowed(WithCommand(Request(0x9205,{{VT_UI4,5},{VT_UI4,6}}),WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_WRITE)));
    CHECK(!allowed(WithCommand(Request(0x9205,{{VT_UI4,5},{VT_UI4,6}}),WPD_COMMAND_MTP_EXT_READ_DATA)));
    CHECK(!allowed(WithCommand(Request(0x9205,{{VT_UI4,5},{VT_UI4,6}}),WPD_COMMAND_MTP_EXT_WRITE_DATA)));
    CHECK(!allowed(WithCommand(Request(0x9205,{{VT_UI4,5},{VT_UI4,6}}),WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER)));
    CHECK(!allowed(BuildWpdLiveViewRead(L"test",16)));
    CHECK(!allowed(BuildWpdLiveViewEndTransfer(L"test")));
    CHECK(!AllowedPreviewAfPointRequest(nullptr,bounds,now));
    // Nothing the Live View allowlist admits passes here.
    for(auto action:{PreviewFocusAction::AutoFocus,PreviewFocusAction::Near,PreviewFocusAction::Far})CHECK(!allowed(BuildPreviewFocusRequest(action)));
    CHECK(!allowed(BuildPreviewDeviceReadyRequest()));
    CHECK(!allowed(D810PreviewStatusRequest(0xd061)));
    for(auto op:{WpdLiveViewOperation::Start,WpdLiveViewOperation::Frame,WpdLiveViewOperation::Stop})CHECK(!allowed(BuildWpdLiveViewOperation(op)));
    // The bounds: missing, zero, over 16 bit, stale, from the future.
    const auto request=BuildPreviewAfPointRequest(10,10);
    CHECK(!AllowedPreviewAfPointRequest(request.Get(),std::nullopt,now));
    CHECK(AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{1280,852,kT0},kT0));
    CHECK(AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{1280,852,kT0},kT0+std::chrono::milliseconds(1999)));
    CHECK(!AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{1280,852,kT0},kT0+std::chrono::seconds(2)));
    CHECK(!AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{1280,852,kT0},kT0-std::chrono::milliseconds(1)));
    CHECK(!AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{0,852,kT0},kT0));
    CHECK(!AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{1280,0,kT0},kT0));
    CHECK(!AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{0x8000,852,kT0},kT0));
    CHECK(!AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{1280,0x8000,kT0},kT0));
    CHECK(AllowedPreviewAfPointRequest(request.Get(),PreviewAfBounds{0x7fff,0x7fff,kT0},kT0));
    CHECK(!AllowedPreviewAfPointRequest(BuildPreviewAfPointRequest(11,10).Get(),PreviewAfBounds{11,852,kT0},kT0));
    // Session ownership, a stop request and the deadline.
    CHECK(AdmitPreviewAfPointDispatch(request.Get(),bounds,now,true,false,false));
    CHECK(!AdmitPreviewAfPointDispatch(request.Get(),bounds,now,false,false,false));
    CHECK(!AdmitPreviewAfPointDispatch(request.Get(),bounds,now,true,true,false));
    CHECK(!AdmitPreviewAfPointDispatch(request.Get(),bounds,now,true,false,true));
    CHECK(!AdmitPreviewAfPointDispatch(request.Get(),bounds,kT0+std::chrono::seconds(3),true,false,false));
    // The Live View allowlist still refuses 0x9205, with good arguments, and so does its dispatch admission.
    CHECK(!AllowedD810PreviewRequest(request.Get()));
    CHECK(!AdmitD810PreviewDispatch(request.Get(),true,false,false));
    // Bounds from a header.
    D810AfHeader h;h.image_width=1280;h.image_height=852;
    const auto made=PreviewAfBoundsFrom(h,kT0);
    CHECK(made && made->width==1280 && made->height==852 && made->at==kT0);
    CHECK(!PreviewAfBoundsFrom(std::nullopt,kT0));
    CHECK(PreviewAfBoundsUsable(made,kT0) && !PreviewAfBoundsUsable(made,kT0+std::chrono::seconds(2)));
}
void Conversion(){
    D810AfHeader h;h.image_width=1280;h.image_height=852;h.frame_width=160;h.frame_height=120;
    const PreviewAfRect picture{100,200,640,426};
    const auto at=[&](int x,int y){return PreviewAfPointFromClick(picture,x,y,h);};
    auto centre=at(420,413);CHECK(centre && centre->x==641 && centre->y==427 && centre->width==1280 && centre->height==852);
    // The corners are moved inside by half the frame, so the frame lies wholly in the image.
    auto top_left=at(100,200);CHECK(top_left && top_left->x==80 && top_left->y==60);
    auto bottom_right=at(739,625);CHECK(bottom_right && bottom_right->x==1200 && bottom_right->y==792);
    auto top_right=at(739,200);CHECK(top_right && top_right->x==1200 && top_right->y==60);
    auto bottom_left=at(100,625);CHECK(bottom_left && bottom_left->x==80 && bottom_left->y==792);
    // The margin and the outside are not points.
    CHECK(!at(99,300) && !at(740,300) && !at(300,199) && !at(300,626) && !at(-5,-5) && !at(5000,5000));
    // A frame as large as the image leaves exactly one place; an odd size rounds the same way on each side.
    h.frame_width=1280;h.frame_height=852;auto whole=at(150,250);CHECK(whole && whole->x==640 && whole->y==426);
    h.frame_width=161;h.frame_height=121;auto odd=at(100,200);CHECK(odd && odd->x==80 && odd->y==60);
    auto odd_far=at(739,625);CHECK(odd_far && odd_far->x==1280-81 && odd_far->y==852-61);
    h.frame_width=160;h.frame_height=120;
    // A frame larger than the image, or a header without a space, gives nothing.
    {auto bad=h;bad.frame_width=1281;CHECK(!PreviewAfPointFromClick(picture,300,300,bad));}
    {auto bad=h;bad.image_width=0;CHECK(!PreviewAfPointFromClick(picture,300,300,bad));}
    {auto bad=h;bad.image_height=0x8000;CHECK(!PreviewAfPointFromClick(picture,300,300,bad));}
    CHECK(!PreviewAfPointFromClick(PreviewAfRect{100,200,0,426},300,300,h));
    // Every pixel of several picture sizes: the result is valid, the frame stays inside, unclamped points come
    // back to within a display pixel, and the order of the clicked pixels is kept.
    for(const PreviewAfRect& p:{PreviewAfRect{100,200,640,426},PreviewAfRect{12,174,447,298},PreviewAfRect{0,0,1280,852},PreviewAfRect{7,9,321,213}}){
        int previous_x=-1;bool monotonic=true,inside=true,valid=true,back=true;
        for(int dx=0;dx<p.width;++dx){
            const auto r=PreviewAfPointFromClick(p,p.left+dx,p.top+p.height/2,h);
            if(!r || !r->Plausible()){valid=false;continue;}
            if(r->x<previous_x)monotonic=false;previous_x=r->x;
            if(r->x-h.frame_width/2<0 || r->x-h.frame_width/2+h.frame_width>h.image_width)inside=false;
            const int shown=p.left+static_cast<int>(std::lround(static_cast<double>(r->x)*p.width/h.image_width));
            if(r->x>h.frame_width/2 && r->x<h.image_width-(h.frame_width-h.frame_width/2) && std::abs(shown-(p.left+dx))>1)back=false;
        }
        for(int dy=0;dy<p.height;++dy){
            const auto r=PreviewAfPointFromClick(p,p.left+p.width/2,p.top+dy,h);
            if(!r || !r->Plausible()){valid=false;continue;}
            if(r->y-h.frame_height/2<0 || r->y-h.frame_height/2+h.frame_height>h.image_height)inside=false;
            const int shown=p.top+static_cast<int>(std::lround(static_cast<double>(r->y)*p.height/h.image_height));
            if(r->y>h.frame_height/2 && r->y<h.image_height-(h.frame_height-h.frame_height/2) && std::abs(shown-(p.top+dy))>1)back=false;
        }
        CHECK(valid);CHECK(inside);CHECK(monotonic);CHECK(back);
    }
}
// A fake body for the flow: records what is sent, answers as configured, and puts every request through the
// same dedicated gate the camera uses.
struct FakeBody {
    DWORD mode{0};DWORD response{0x2001};bool transport_failure{},command_failure{};
    bool ready_fails{};bool stop{};
    bool completion_fails{}; // only the DeviceReady that is read for the completion after the send fails
    std::optional<PreviewAfBounds> bounds{PreviewAfBounds{1280,852,kT0}};
    Clock::time_point now{kT0+std::chrono::milliseconds(100)};
    Clock::time_point gate_now{kT0+std::chrono::milliseconds(100)};
    unsigned ready_calls{},mode_reads{};
    std::vector<DWORD> sent;std::vector<DWORD> arguments;
    PreviewAfPointHooks Hooks(){
        PreviewAfPointHooks hooks;
        hooks.wait_ready=[this](DWORD* completion){++ready_calls;if(completion)*completion=0x2001;return !ready_fails && !(completion_fails && completion);};
        hooks.read_focus_mode=[this]{++mode_reads;return mode;};
        hooks.bounds=[this]{return bounds;};
        hooks.now=[this]{return now;};
        hooks.stopping=[this]{return stop;};
        hooks.send=[this](IPortableDeviceValues* request)->WpdLiveViewExchange{
            DWORD opcode{};request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&opcode);sent.push_back(opcode);
            if(!AdmitPreviewAfPointDispatch(request,bounds,gate_now,true,stop,false))throw std::runtime_error("not admitted");
            Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
            request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args);
            DWORD count{};args->GetCount(&count);
            for(DWORD i=0;i<count;++i){PROPVARIANT v{};args->GetAt(i,&v);arguments.push_back(v.ulVal);PropVariantClear(&v);}
            if(transport_failure)return {E_FAIL,nullptr};
            if(command_failure)return CommandFailedReply();
            return FinalReply(response);
        };
        return hooks;
    }
};
void Flow(){
    const PreviewAfPointRequest point{600,400,1280,852};
    // Accepted: one 0x9205 with the two values, readiness before and after, nothing else, and no AF.
    {
        FakeBody body;const auto result=RunPreviewAfPoint(point,body.Hooks());
        CHECK(result.outcome==PreviewAfPointOutcome::Placed && result.dispatches==1 && result.command.Ok());
        CHECK(body.sent==std::vector<DWORD>{0x9205} && body.arguments==std::vector<DWORD>{600,400});
        CHECK(body.ready_calls==2 && body.mode_reads==1 && result.ready_confirmed);
    }
    // Refused by the body, each with its own code kept: shown, readiness settled, no second try, no AF.
    for(DWORD code:{0xa00bu,0xa004u,0xa002u,0x2002u,0x2019u}){
        FakeBody body;body.response=code;const auto result=RunPreviewAfPoint(point,body.Hooks());
        CHECK(result.outcome==PreviewAfPointOutcome::RefusedByBody && result.command.mtp_response==code && result.dispatches==1);
        CHECK(body.sent.size()==1 && body.sent[0]==0x9205 && body.ready_calls==2);
    }
    // Transport failure in both shapes: the result is not known, so nothing else is sent.
    {
        FakeBody body;body.transport_failure=true;const auto result=RunPreviewAfPoint(point,body.Hooks());
        CHECK(result.outcome==PreviewAfPointOutcome::Uncertain && result.dispatches==1 && body.sent.size()==1 && body.ready_calls==1);
    }
    {
        FakeBody body;body.command_failure=true;const auto result=RunPreviewAfPoint(point,body.Hooks());
        CHECK(result.outcome==PreviewAfPointOutcome::Uncertain && result.dispatches==1 && body.sent.size()==1 && body.ready_calls==1);
    }
    // A completion that cannot be established after the send leaves the result unknown, whether the body
    // accepted or refused: nothing is sent again, and the caller stops the pair (as for the AF button).
    for(DWORD code:{0x2001u,0xa00bu}){
        FakeBody body;body.completion_fails=true;body.response=code;const auto result=RunPreviewAfPoint(point,body.Hooks());
        CHECK(result.outcome==PreviewAfPointOutcome::Uncertain && result.dispatches==1 && !result.ready_confirmed);
        CHECK(body.sent.size()==1 && body.sent[0]==0x9205 && body.ready_calls==2 && result.command.mtp_response==code);
        CHECK(LiveAfResultText(result)==L"AF枠の移動の結果が不明です。再送しません");
    }
    // The focus mode: AF-S and AF-F send; manual focus and the rest do not, and say why.
    for(DWORD mode:{0u,2u}){FakeBody body;body.mode=mode;CHECK(RunPreviewAfPoint(point,body.Hooks()).outcome==PreviewAfPointOutcome::Placed && body.sent.size()==1);}
    for(DWORD mode:{3u,4u}){
        FakeBody body;body.mode=mode;const auto result=RunPreviewAfPoint(point,body.Hooks());
        CHECK(result.outcome==PreviewAfPointOutcome::Blocked && result.admission==PreviewFocusAdmission::NeedsAfSwitch && result.mode==mode);
        CHECK(body.sent.empty() && result.dispatches==0);
    }
    for(DWORD mode:{1u,5u,99u,0xffffffffu}){
        FakeBody body;body.mode=mode;const auto result=RunPreviewAfPoint(point,body.Hooks());
        CHECK(result.outcome==PreviewAfPointOutcome::Blocked && result.admission==PreviewFocusAdmission::UnsupportedMode && body.sent.empty());
    }
    // Interrupted before anything: no mode read, no send.
    {FakeBody body;body.ready_fails=true;const auto r=RunPreviewAfPoint(point,body.Hooks());
        CHECK(r.outcome==PreviewAfPointOutcome::NotSent && r.not_sent==PreviewAfPointNotSent::Interrupted && body.mode_reads==0 && body.sent.empty());}
    {FakeBody body;body.stop=true;const auto r=RunPreviewAfPoint(point,body.Hooks());
        CHECK(r.outcome==PreviewAfPointOutcome::NotSent && r.not_sent==PreviewAfPointNotSent::Interrupted && body.sent.empty());}
    // The bounds: missing, stale, from the future, a different space than the click's.
    {FakeBody body;body.bounds.reset();const auto r=RunPreviewAfPoint(point,body.Hooks());
        CHECK(r.not_sent==PreviewAfPointNotSent::BoundsUnusable && body.sent.empty());}
    {FakeBody body;body.now=kT0+std::chrono::seconds(2);const auto r=RunPreviewAfPoint(point,body.Hooks());
        CHECK(r.not_sent==PreviewAfPointNotSent::BoundsUnusable && body.sent.empty());}
    {FakeBody body;body.now=kT0-std::chrono::milliseconds(5);const auto r=RunPreviewAfPoint(point,body.Hooks());
        CHECK(r.not_sent==PreviewAfPointNotSent::BoundsUnusable && body.sent.empty());}
    {FakeBody body;body.bounds=PreviewAfBounds{1024,852,kT0};const auto r=RunPreviewAfPoint(point,body.Hooks());
        CHECK(r.not_sent==PreviewAfPointNotSent::BoundsChanged && body.sent.empty());}
    {FakeBody body;body.bounds=PreviewAfBounds{1280,768,kT0};const auto r=RunPreviewAfPoint(point,body.Hooks());
        CHECK(r.not_sent==PreviewAfPointNotSent::BoundsChanged && body.sent.empty());}
    // A position outside its own space is never built into a request.
    for(const PreviewAfPointRequest& bad:{PreviewAfPointRequest{1280,0,1280,852},PreviewAfPointRequest{0,852,1280,852},PreviewAfPointRequest{0,0,0,852},PreviewAfPointRequest{0,0,1280,0}}){
        FakeBody body;const auto r=RunPreviewAfPoint(bad,body.Hooks());CHECK(r.outcome==PreviewAfPointOutcome::NotSent && body.sent.empty() && body.ready_calls==0);
    }
    // The gate at the last boundary refuses what became stale after the flow's own check: the error
    // reaches the caller (the worker stops), and the request is not repeated.
    {FakeBody body;body.gate_now=kT0+std::chrono::seconds(3);bool thrown=false;
        try{RunPreviewAfPoint(point,body.Hooks());}catch(const std::runtime_error&){thrown=true;}
        CHECK(thrown && body.sent.size()==1);}
    // A hundred runs never send anything but one 0x9205 each.
    {
        FakeBody body;unsigned placed{};
        for(int i=0;i<100;++i)if(RunPreviewAfPoint(PreviewAfPointRequest{static_cast<std::uint16_t>(i),static_cast<std::uint16_t>(i),1280,852},body.Hooks()).outcome==PreviewAfPointOutcome::Placed)++placed;
        CHECK(placed==100 && body.sent.size()==100);
        bool only_af_point=true;for(auto opcode:body.sent)only_af_point=only_af_point && opcode==0x9205;CHECK(only_af_point);
    }
}
// The parts shared with the camera agent: the JPEG-pixel path of the operator screen and the sentences.
void Shared(){
    D810AfHeader h;h.image_width=1280;h.image_height=852;h.frame_width=160;h.frame_height=120;h.center_x=640;h.center_y=426;
    // A display pixel -> the JPEG pixel that holds its middle; the picture drawn at the JPEG's own size is the identity.
    {
        const LiveAfRect same{12,174,640,426};
        const auto first=LiveAfJpegPixelFromDisplay(same,12,174,640,426),last=LiveAfJpegPixelFromDisplay(same,651,599,640,426);
        CHECK(first && first->x==0 && first->y==0 && last && last->x==639 && last->y==425);
        CHECK(!LiveAfJpegPixelFromDisplay(same,11,300,640,426) && !LiveAfJpegPixelFromDisplay(same,652,300,640,426));
        CHECK(!LiveAfJpegPixelFromDisplay(same,300,173,640,426) && !LiveAfJpegPixelFromDisplay(same,300,600,640,426));
        CHECK(!LiveAfJpegPixelFromDisplay(LiveAfRect{0,0,0,10},0,0,640,426) && !LiveAfJpegPixelFromDisplay(same,300,300,0,426));
        // Shown at twice the size and at half the size: every display pixel lies in the JPEG.
        const LiveAfRect twice{0,0,1280,852},half{0,0,320,213};
        bool inside=true;
        for(int x=0;x<1280;x+=7)for(int y=0;y<852;y+=5){const auto p=LiveAfJpegPixelFromDisplay(twice,x,y,640,426);
            if(!p || p->x!=x/2 || p->y!=y/2)inside=false;}
        for(int x=0;x<320;++x)for(int y=0;y<213;++y){const auto p=LiveAfJpegPixelFromDisplay(half,x,y,640,426);
            if(!p || p->x<0 || p->x>=640 || p->y<0 || p->y>=426)inside=false;}
        CHECK(inside);
    }
    // A JPEG pixel -> the header's space is the click conversion on a picture of the JPEG's size.
    for(const auto& [x,y]:{std::pair{0,0},std::pair{320,213},std::pair{639,425},std::pair{10,400}}){
        const auto a=LiveAfPointFromJpegPixel(640,426,x,y,h);
        const auto b=LiveAfPointFromClick(LiveAfRect{0,0,640,426},x,y,h);
        CHECK(a && b && *a==*b && a->width==1280 && a->height==852);
    }
    CHECK(!LiveAfPointFromJpegPixel(640,426,640,10,h) && !LiveAfPointFromJpegPixel(640,426,10,-1,h) && !LiveAfPointFromJpegPixel(0,426,0,0,h));
    // The development preview takes the two steps as well (PreviewAfPointFromDisplay), so its point is the operator screen's point, equal in
    // every field. A single step on the display pixel would differ by at most one JPEG pixel (two units of the header's space here).
    {
        const LiveAfRect shown{100,200,1280,852};
        const auto step=LiveAfJpegPixelFromDisplay(shown,100+501,200+301,640,426);
        const auto two=step?LiveAfPointFromJpegPixel(640,426,step->x,step->y,h):std::nullopt;
        const auto one=LiveAfPointFromClick(shown,100+501,200+301,h);
        const auto window=PreviewAfPointFromDisplay(shown,100+501,200+301,640,426,h);
        CHECK(step && step->x==250 && step->y==150);
        CHECK(two && window && *window==*two && window->x==501 && window->y==301 && window->width==1280 && window->height==852);
        CHECK(two && one && std::abs(static_cast<int>(two->x)-static_cast<int>(one->x))<=2 && std::abs(static_cast<int>(two->y)-static_cast<int>(one->y))<=2);
    }
    // The frame in the JPEG is the frame in a picture of the JPEG's size.
    {
        const auto in_jpeg=LiveAfFrameInJpeg(h,640,426);
        const auto in_rect=LiveAfFrameInRect(h,LiveAfRect{0,0,640,426});
        CHECK(in_jpeg && in_rect && in_jpeg->left==in_rect->left && in_jpeg->top==in_rect->top && in_jpeg->width==in_rect->width && in_jpeg->height==in_rect->height);
        CHECK(in_jpeg->left==280 && in_jpeg->top==183 && in_jpeg->width==80 && in_jpeg->height==60);
        CHECK(!LiveAfFrameInJpeg(h,0,426) && !LiveAfFrameInJpeg(h,640,0));
    }
    // The line under the picture: not read, unknown with its reason, the body's report, and the request while it is shown.
    {
        const auto t=kT0;
        LiveAfState state;
        CHECK(LiveAfStatusText(state,t)==L"AF枠: 未取得");
        state.frame_at=t;state.reject=D810AfReject::AspectMismatch;
        CHECK(LiveAfStatusText(state,t)==L"AF枠: 不明（縦横比がJPEGと合わないが使えません）");
        state.frame=h;
        CHECK(LiveAfStatusText(state,t)==L"AF枠（本体の報告）: 中心 640,426 / 枠 160x120 / 合焦の印: あり（本体の報告）");
        auto words=h;words.focus_mark=1;state.frame=words;
        CHECK(LiveAfStatusText(state,t).find(L"合焦の印: なし")!=std::wstring::npos);
        state.request=LiveAfMark{300,200,1280,852,t};
        CHECK(LiveAfRequestVisible(state,t+std::chrono::seconds(9)) && !LiveAfRequestVisible(state,t+std::chrono::seconds(10)));
        CHECK(LiveAfStatusText(state,t+std::chrono::seconds(1)).find(L" / 要求 300,200")!=std::wstring::npos);
        CHECK(LiveAfStatusText(state,t+std::chrono::seconds(10)).find(L"要求")==std::wstring::npos);
        state.request=LiveAfMark{300,200,1024,852,t}; // made in another space
        CHECK(!LiveAfRequestVisible(state,t) && LiveAfStatusText(state,t).find(L"要求")==std::wstring::npos);
    }
    // The sentences of the results.
    {
        LiveAfResult result;
        result.outcome=LiveAfOutcome::Placed;CHECK(LiveAfResultText(result)==L"AF枠の移動コマンド完了（緑の枠で位置を確認。AFは押していません）");
        result.outcome=LiveAfOutcome::RefusedByBody;result.command.mtp_response=0xa00b;
        CHECK(LiveAfResultText(result)==L"カメラが枠の移動を拒否: 0xA00B（本体のAFエリア設定を確認）");
        result.outcome=LiveAfOutcome::Blocked;result.admission=LiveFocusAdmission::NeedsAfSwitch;
        CHECK(LiveAfResultText(result)==L"本体・レンズのAF/MスイッチをAF側にしてください（MFのため枠は送りません）");
        result.admission=LiveFocusAdmission::UnsupportedMode;CHECK(LiveAfResultText(result)==L"未対応のフォーカス設定です（枠は送りません）");
        result.outcome=LiveAfOutcome::NotSent;result.not_sent=LiveAfNotSent::BoundsUnusable;
        CHECK(LiveAfResultText(result)==L"AF枠の位置情報が古いため、枠は送りませんでした");
        result.not_sent=LiveAfNotSent::BoundsChanged;CHECK(!LiveAfResultText(result).empty());
        result.not_sent=LiveAfNotSent::Interrupted;CHECK(LiveAfResultText(result).empty());
        CHECK(LiveAfRunningText()==L"AF枠を移動しています…" && LiveAfAcceptedText()==L"AF枠の移動を受け付けました…" &&
            LiveAfHeaderUnknownText()==L"AF枠の位置が不明なため、枠は動かしません");
    }
    // The shared flow without a request builder is refused before anything is read or sent.
    {
        LiveAfHooks hooks;bool called=false;hooks.wait_ready=[&](DWORD*){called=true;return true;};
        bool thrown=false;try{RunLiveAfArea(LiveAfPoint{10,10,100,100},hooks);}catch(const std::invalid_argument&){thrown=true;}
        CHECK(thrown && !called);
    }
}
// The click of the development preview: the display pixel -> the JPEG pixel -> the header's space (PreviewAfPointFromDisplay). On a picture drawn
// at the size of the JPEG it is the one-step click conversion; at any other size it is the operator screen's point, and it lies within one
// JPEG pixel of the one-step point.
void DisplayConversion(){
    D810AfHeader h;h.image_width=1280;h.image_height=852;h.frame_width=160;h.frame_height=120;h.center_x=640;h.center_y=426;
    const LiveAfRect same{12,174,640,426};
    bool identity=true;
    for(int x=0;x<640;x+=11)for(int y=0;y<426;y+=7){
        const auto a=PreviewAfPointFromDisplay(same,12+x,174+y,640,426,h);
        const auto b=LiveAfPointFromClick(same,12+x,174+y,h);
        if(!a || !b || !(*a==*b))identity=false;
    }
    CHECK(identity);
    // Worked out by hand: twice the size, display pixel (500,300) of the picture -> JPEG pixel (250,150) -> (501,301); half the size,
    // display pixel (159,106) -> JPEG pixel (319,213) -> (639,427); the first pixel is moved inside by half the frame.
    const auto twice=PreviewAfPointFromDisplay(LiveAfRect{100,200,1280,852},600,500,640,426,h);
    CHECK(twice && twice->x==501 && twice->y==301 && twice->width==1280 && twice->height==852);
    const auto half=PreviewAfPointFromDisplay(LiveAfRect{12,174,320,213},171,280,640,426,h);
    CHECK(half && half->x==639 && half->y==427);
    const auto first=PreviewAfPointFromDisplay(LiveAfRect{100,200,1280,852},100,200,640,426,h);
    CHECK(first && first->x==80 && first->y==60);
    // Not a point: outside the picture, a picture or a JPEG without a size, a header that cannot be a space.
    const LiveAfRect shown{100,200,1280,852};
    CHECK(!PreviewAfPointFromDisplay(shown,99,300,640,426,h) && !PreviewAfPointFromDisplay(shown,1380,300,640,426,h));
    CHECK(!PreviewAfPointFromDisplay(shown,300,199,640,426,h) && !PreviewAfPointFromDisplay(shown,300,1052,640,426,h));
    CHECK(!PreviewAfPointFromDisplay(shown,300,300,0,426,h) && !PreviewAfPointFromDisplay(shown,300,300,640,0,h));
    CHECK(!PreviewAfPointFromDisplay(LiveAfRect{100,200,0,852},300,300,640,426,h));
    {auto bad=h;bad.image_width=0;CHECK(!PreviewAfPointFromDisplay(shown,300,300,640,426,bad));}
    {auto bad=h;bad.frame_width=1281;CHECK(!PreviewAfPointFromDisplay(shown,300,300,640,426,bad));}
    // Every pixel of several pictures: a valid point, and within one JPEG pixel (the header's units per JPEG pixel, rounded up) of the one-step point.
    const int per_pixel_x=(h.image_width+639)/640,per_pixel_y=(h.image_height+425)/426;
    for(const LiveAfRect& p:{LiveAfRect{100,200,1280,852},LiveAfRect{12,174,447,298},LiveAfRect{0,0,320,213},LiveAfRect{7,9,1000,700},LiveAfRect{-30,-20,640,426}}){
        bool valid=true,near_one_step=true;
        for(int dx=0;dx<p.width;dx+=3)for(int dy=0;dy<p.height;dy+=5){
            const auto two=PreviewAfPointFromDisplay(p,p.left+dx,p.top+dy,640,426,h);
            const auto one=LiveAfPointFromClick(p,p.left+dx,p.top+dy,h);
            if(!two || !one || !two->Plausible()){valid=false;continue;}
            if(std::abs(static_cast<int>(two->x)-static_cast<int>(one->x))>per_pixel_x || std::abs(static_cast<int>(two->y)-static_cast<int>(one->y))>per_pixel_y)near_one_step=false;
        }
        CHECK(valid);CHECK(near_one_step);
    }
}
// The shared table of the click-to-JPEG-pixel conversion (tests/fixtures/live-af-area/jpeg-pixel-from-display.json). The reader is limited to
// what the table holds (objects, arrays, strings, integers and null) and rejects anything else, so that a row it cannot read is counted.
struct Json {
    enum class Kind {Null,Number,String,Array,Object};
    Kind kind{Kind::Null};
    long long number{};
    std::string text;
    std::vector<std::string> keys; // Object: keys[i] names items[i]
    std::vector<Json> items;       // the elements of an Array, or the values of an Object
    const Json* Find(const std::string& key) const{
        if(kind!=Kind::Object)return nullptr;
        for(size_t i=0;i<keys.size();++i)if(keys[i]==key)return &items[i];
        return nullptr;
    }
};
class JsonReader {
public:
    explicit JsonReader(const std::string& text):text_(text){}
    // The whole text is one value, or nothing.
    std::optional<Json> ReadAll(){
        auto value=Value();SkipSpace();
        if(!value || pos_!=text_.size())return {};
        return value;
    }
private:
    void SkipSpace(){while(pos_<text_.size() && (text_[pos_]==' ' || text_[pos_]=='\n' || text_[pos_]=='\r' || text_[pos_]=='\t'))++pos_;}
    bool Take(char expected){SkipSpace();if(pos_<text_.size() && text_[pos_]==expected){++pos_;return true;}return false;}
    bool TakeWord(const std::string& word){if(text_.compare(pos_,word.size(),word)==0){pos_+=word.size();return true;}return false;}
    std::optional<std::string> String(){
        if(!Take('"'))return {};
        std::string out;
        while(pos_<text_.size()){
            const char c=text_[pos_++];
            if(c=='"')return out;
            if(c!='\\'){out.push_back(c);continue;}
            if(pos_>=text_.size())return {};
            const char escaped=text_[pos_++];
            if(escaped!='"' && escaped!='\\' && escaped!='/')return {};
            out.push_back(escaped);
        }
        return {};
    }
    std::optional<Json> Number(){
        const size_t start=pos_;
        if(pos_<text_.size() && text_[pos_]=='-')++pos_;
        const size_t digits=pos_;
        while(pos_<text_.size() && text_[pos_]>='0' && text_[pos_]<='9')++pos_;
        if(pos_==digits || pos_-digits>12)return {};
        if(pos_<text_.size() && (text_[pos_]=='.' || text_[pos_]=='e' || text_[pos_]=='E'))return {}; // integers only
        Json value;value.kind=Json::Kind::Number;value.number=std::stoll(text_.substr(start,pos_-start));
        return value;
    }
    std::optional<Json> Value(){
        SkipSpace();
        if(pos_>=text_.size())return {};
        Json value;
        const char c=text_[pos_];
        if(c=='{'){
            ++pos_;value.kind=Json::Kind::Object;
            if(Take('}'))return value;
            do{
                const auto key=String();
                if(!key || !Take(':'))return {};
                auto member=Value();
                if(!member)return {};
                value.keys.push_back(*key);value.items.push_back(std::move(*member));
            }while(Take(','));
            if(!Take('}'))return {};
            return value;
        }
        if(c=='['){
            ++pos_;value.kind=Json::Kind::Array;
            if(Take(']'))return value;
            do{
                auto element=Value();
                if(!element)return {};
                value.items.push_back(std::move(*element));
            }while(Take(','));
            if(!Take(']'))return {};
            return value;
        }
        if(c=='"'){
            auto text=String();
            if(!text)return {};
            value.kind=Json::Kind::String;value.text=std::move(*text);return value;
        }
        if(TakeWord("null"))return value;
        return Number();
    }
    const std::string& text_;
    size_t pos_{};
};
// One row of the table: where the picture is shown, the JPEG it shows, the click, and the pixel the table expects (none: outside).
struct TableRow {
    std::string name;
    LiveAfRect picture;
    int click_x{},click_y{};
    unsigned jpeg_width{},jpeg_height{};
    std::optional<LiveAfPixel> pixel;
};
std::optional<int> IntegerAt(const Json* parent,const char* key){
    const Json* value=parent?parent->Find(key):nullptr;
    if(!value || value->kind!=Json::Kind::Number || value->number<INT_MIN || value->number>INT_MAX)return {};
    return static_cast<int>(value->number);
}
// Nothing when the row does not have the form of the table (a missing key, a text where a number stands, a negative JPEG size).
std::optional<TableRow> ReadRow(const Json& item){
    const Json* name=item.Find("name");
    if(!name || name->kind!=Json::Kind::String)return {};
    const Json* picture=item.Find("picture");const Json* click=item.Find("click");const Json* jpeg=item.Find("jpeg");const Json* pixel=item.Find("pixel");
    const auto left=IntegerAt(picture,"left"),top=IntegerAt(picture,"top"),width=IntegerAt(picture,"width"),height=IntegerAt(picture,"height");
    const auto click_x=IntegerAt(click,"x"),click_y=IntegerAt(click,"y"),jpeg_width=IntegerAt(jpeg,"width"),jpeg_height=IntegerAt(jpeg,"height");
    if(!left || !top || !width || !height || !click_x || !click_y || !jpeg_width || !jpeg_height || *jpeg_width<0 || *jpeg_height<0 || !pixel)return {};
    TableRow row;
    row.name=name->text;row.picture=LiveAfRect{*left,*top,*width,*height};row.click_x=*click_x;row.click_y=*click_y;
    row.jpeg_width=static_cast<unsigned>(*jpeg_width);row.jpeg_height=static_cast<unsigned>(*jpeg_height);
    if(pixel->kind!=Json::Kind::Null){
        const auto x=IntegerAt(pixel,"x"),y=IntegerAt(pixel,"y");
        if(!x || !y)return {};
        row.pixel=LiveAfPixel{*x,*y};
    }
    return row;
}
std::string Describe(const std::optional<LiveAfPixel>& pixel){return pixel?"("+std::to_string(pixel->x)+","+std::to_string(pixel->y)+")":"outside";}
// Every row of the shared table through LiveAfJpegPixelFromDisplay. A row that disagrees is printed with both values; neither side is changed
// to make it agree.
void SharedTable(){
    const auto path=std::filesystem::path(__FILE__).parent_path()/"fixtures"/"live-af-area"/"jpeg-pixel-from-display.json";
    std::ifstream file(path,std::ios::binary);
    CHECK(file.is_open());
    std::ostringstream content;content<<file.rdbuf();
    const std::string text=content.str();
    const auto table=JsonReader(text).ReadAll();
    CHECK(table.has_value());
    const Json* cases=table?table->Find("cases"):nullptr;
    CHECK(cases && cases->kind==Json::Kind::Array);
    if(!cases || cases->kind!=Json::Kind::Array)return;
    size_t unreadable=0,agreeing=0,outside=0;
    for(const Json& item:cases->items){
        const auto row=ReadRow(item);
        if(!row){++unreadable;continue;}
        const auto got=LiveAfJpegPixelFromDisplay(row->picture,row->click_x,row->click_y,row->jpeg_width,row->jpeg_height);
        const bool same=got.has_value()==row->pixel.has_value() && (!got || (got->x==row->pixel->x && got->y==row->pixel->y));
        if(same)++agreeing;
        else std::cout<<"table row \""<<row->name<<"\": the table says "<<Describe(row->pixel)<<", LiveAfJpegPixelFromDisplay gives "<<Describe(got)<<"\n";
        if(!row->pixel)++outside;
    }
    CHECK(cases->items.size()==32);
    CHECK(unreadable==0);
    CHECK(agreeing==cases->items.size());
    CHECK(outside>0 && outside<cases->items.size()); // the table holds rows inside and rows outside the picture
}
// The far edge of a picture is summed in 64 bit: a picture at the largest coordinates is still a picture, and nothing is undefined.
void FarEdge(){
    const LiveAfRect edge{INT_MAX-50,INT_MAX-50,100,100};
    const auto inside=LiveAfJpegPixelFromDisplay(edge,INT_MAX-1,INT_MAX-1,640,426);
    CHECK(inside && inside->x==316 && inside->y==210);
    const auto last=LiveAfJpegPixelFromDisplay(edge,INT_MAX,INT_MAX,640,426);
    CHECK(last && last->x==323 && last->y==215);
    CHECK(!LiveAfJpegPixelFromDisplay(edge,INT_MAX-51,INT_MAX-1,640,426) && !LiveAfJpegPixelFromDisplay(edge,INT_MAX-1,INT_MAX-51,640,426));
    D810AfHeader h;h.image_width=1280;h.image_height=852;h.frame_width=160;h.frame_height=120;h.center_x=640;h.center_y=426;
    const auto point=LiveAfPointFromClick(edge,INT_MAX-1,INT_MAX-1,h);
    CHECK(point && point->x==633 && point->y==421 && point->width==1280 && point->height==852);
    CHECK(!LiveAfPointFromClick(edge,INT_MAX-51,INT_MAX-1,h) && !LiveAfPointFromClick(edge,INT_MAX-1,INT_MAX-51,h));
}
// The optional `arm` step of the shared flow (the camera agent readies its reservation there; the development window sets none): it is
// called once, after every check and right before the request is built, and a refusal sends nothing.
void ArmStep(){
    const PreviewAfPointRequest point{600,400,1280,852};
    const auto flow=[&](FakeBody& body,bool arm_answer,std::vector<std::string>& order,unsigned& arms){
        auto hooks=body.Hooks();
        hooks.arm=[&]{++arms;order.push_back("arm");return arm_answer;};
        hooks.build_request=[&](DWORD x,DWORD y){order.push_back("build");return BuildPreviewAfPointRequest(x,y);};
        return RunPreviewAfPoint(point,hooks);
    };
    {
        FakeBody body;std::vector<std::string> order;unsigned arms=0;
        const auto result=flow(body,true,order,arms);
        CHECK(result.outcome==PreviewAfPointOutcome::Placed && result.dispatches==1 && arms==1);
        CHECK(order==std::vector<std::string>{"arm","build"} && body.sent==std::vector<DWORD>{0x9205} && body.mode_reads==1);
    }
    {
        FakeBody body;std::vector<std::string> order;unsigned arms=0;
        const auto result=flow(body,false,order,arms);
        CHECK(result.outcome==PreviewAfPointOutcome::NotSent && result.not_sent==PreviewAfPointNotSent::Interrupted && result.dispatches==0);
        CHECK(arms==1 && order==std::vector<std::string>{"arm"} && body.sent.empty() && LiveAfResultText(result).empty());
    }
    // Nothing that stops the flow earlier reaches the step.
    for(int variant=0;variant<5;++variant){
        FakeBody body;std::vector<std::string> order;unsigned arms=0;
        if(variant==0)body.mode=3;
        if(variant==1)body.mode=99;
        if(variant==2)body.bounds.reset();
        if(variant==3)body.stop=true;
        if(variant==4)body.ready_fails=true;
        const auto result=flow(body,true,order,arms);
        CHECK(result.dispatches==0 && arms==0 && order.empty() && body.sent.empty());
    }
    // Without the step the flow is the one of the development window.
    {
        FakeBody body;const auto result=RunPreviewAfPoint(point,body.Hooks());
        CHECK(result.outcome==PreviewAfPointOutcome::Placed && result.dispatches==1 && body.sent==std::vector<DWORD>{0x9205});
    }
}
}
int main(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    // An exception inside a section is a failed check, not a crash.
    for(void (*section)():{HeaderWords,Validation,Display,LogThrottle,Gate,Conversion,Flow,Shared,DisplayConversion,SharedTable,FarEdge,ArmStep}){
        try{section();}catch(const std::exception& error){check(false,error.what());}
    }
    CoUninitialize();
    std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
