#pragma once
#include <span>
#include <stdexcept>
#include <optional>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include "a0/phase0/experimental/wpd_live_view_codec.hpp"
#include <PortableDevice.h>
#include <WpdMtpExtensions.h>

namespace a0::phase0::experimental {
// Graceful stop refuses a new frame but drains one already sent, within its
// original deadline. Aborting a healthy WPD data phase can leave the camera
// unable to accept DeviceReady/Stop. This never extends the I/O deadline.
inline bool ContinuePreviewFrame(bool stop_requested,bool frame_dispatched,bool expired){
    return !expired && (!stop_requested || frame_dispatched);
}
inline size_t D810PreviewPropertyBytes(DWORD property){
    switch(property){
    case 0xd1a2:case 0xd061:case 0x5001:return 1; // Live, Live AF, battery.
    case 0xd1b2:case 0xd1f0:return 1; // Read-only diagnostic: display error, application mode.
    case 0xd1a6:case 0xd10b:return 1; // Live selector, recording media (read only here).
    case 0x500e:return 2; // Standard exposure program (read only here).
    case 0x500a:return 2; // Standard focus mode.
    case 0xd1a4:case 0x500d:return 4; // Prohibition, exposure time.
    default:return 0;
    }
}
inline WpdValues D810PreviewStatusRequest(DWORD property) {
    if(!D810PreviewPropertyBytes(property))throw std::invalid_argument("unsupported diagnostic property");
    auto request=BuildWpdLiveViewOperation(WpdLiveViewOperation::Frame);
    if(request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x1015)!=S_OK)throw std::runtime_error("diagnostic opcode");
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    if(CoCreateInstance(CLSID_PortableDevicePropVariantCollection,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&parameters))!=S_OK)throw std::runtime_error("diagnostic params");
    PROPVARIANT value{};value.vt=VT_UI4;value.ulVal=property;
    if(parameters->Add(&value)!=S_OK || request->SetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,parameters.Get())!=S_OK)throw std::runtime_error("diagnostic parameter");
    return request;
}
// Public digiCamControl NikonD600Base (D810 ancestor), fixed commit in NOTICE:
// 384-byte metadata prefix. Never search arbitrary offsets for an apparent JPEG.
inline std::span<const unsigned char> D810PreviewJpeg(std::span<const unsigned char> payload) {
    if (payload.size() < 388 || payload.size() > WpdLiveViewMaxPayloadBytes ||
        payload[384] != 0xff || payload[385] != 0xd8 ||
        payload[payload.size()-2] != 0xff || payload.back() != 0xd9)
        throw std::runtime_error("invalid D810 preview JPEG envelope");
    return payload.subspan(384);
}
// The body's level angles in the 384-byte prefix (#440). Positions 52, 56 and 60 are the roll,
// pitch and yaw values of the public digiCamControl NikonD600Base (fixed commit in NOTICE), which
// reads only their first two bytes. Each is read here as four bytes. The 1/65536-degree step is
// shared with ExifTool (unsigned, still image) and libgphoto2 (signed INT32, property 0xD067); the
// byte order is the order in which digiCamControl reads this prefix; reading the value as unsigned
// 0 to 360 is this application's own decision (PTP_PROTOCOL_REFERENCES.md). No public source
// describes this prefix's form directly.
// Only a whole part of 0 to 359 is an angle. All ones, and anything else, means the body did not
// measure that angle; it is never shown or logged as an angle (the raw words may be logged in
// hexadecimal).
struct D810LevelAngle {
    bool measured{};
    double degrees{};       // 0 <= degrees < 360 when measured, else 0
    std::uint32_t word{};   // the four bytes as received, for the log
};
inline D810LevelAngle D810LevelAngleOf(std::uint32_t word){
    if(word==0xffffffffu || (word>>16)>359u)return {false,0.,word};
    return {true,static_cast<double>(word)/65536.,word};
}
// The yaw value is read and its measured mark kept, but it is not interpreted: its meaning while
// the camera is near horizontal is not established, and it was unmeasured with the lens down.
struct D810LevelSample {D810LevelAngle roll,pitch,yaw;};
// Empty only when the payload is not a D810 preview (short, or without the JPEG at 384).
inline std::optional<D810LevelSample> D810PreviewLevel(std::span<const unsigned char> payload){
    try{D810PreviewJpeg(payload);}catch(const std::runtime_error&){return {};}
    const auto word=[&](size_t offset){
        return (static_cast<std::uint32_t>(payload[offset])<<24)|(static_cast<std::uint32_t>(payload[offset+1])<<16)|
            (static_cast<std::uint32_t>(payload[offset+2])<<8)|payload[offset+3];
    };
    return D810LevelSample{D810LevelAngleOf(word(52)),D810LevelAngleOf(word(56)),D810LevelAngleOf(word(60))};
}
// The equivalent angle in (-180, 180].
inline double D810SignedDegrees(double degrees){
    const double turned=std::fmod(degrees,360.);
    const double positive=turned<0?turned+360.:turned;
    return positive>180.?positive-360.:positive;
}
// The whole-degree form the earlier log wrote as roll_degrees= and pitch_degrees= (the whole
// part, folded to -180..180). Kept for the log only; the screen uses the fraction.
inline int D810LegacyWholeDegrees(const D810LevelAngle& angle){
    const int whole=static_cast<int>(angle.word>>16);
    return whole>180?whole-360:whole;
}
// What the body can measure in this pose. A measured pitch means the camera is near horizontal.
// An unmeasured pitch with a measured roll means the lens points down: the roll position is then
// taken to send a direction of tilt, not an amount (not checked). Nothing measured means no value.
enum class D810LevelPose {none,near_horizontal,downward};
inline D810LevelPose D810LevelPoseOf(const D810LevelSample& sample){
    if(sample.pitch.measured)return D810LevelPose::near_horizontal;
    if(sample.roll.measured)return D810LevelPose::downward;
    return D810LevelPose::none;
}
inline const char* D810LevelPoseName(D810LevelPose pose){
    return pose==D810LevelPose::near_horizontal?"near_horizontal":pose==D810LevelPose::downward?"downward":"none";
}
// The level fields of one sample for the periodic log. roll_degrees= and pitch_degrees= keep the
// earlier whole-degree form; an unmeasured angle is written "none", never a number.
inline std::string D810LevelLogFields(const D810LevelSample& sample){
    std::ostringstream s;s.imbue(std::locale::classic());
    const auto whole=[&](const char* name,const D810LevelAngle& a){s<<' '<<name<<'=';if(a.measured)s<<D810LegacyWholeDegrees(a);else s<<"none";};
    const auto fine=[&](const char* name,const D810LevelAngle& a){
        s<<' '<<name<<'=';if(a.measured)s<<std::fixed<<std::setprecision(3)<<a.degrees;else s<<"none";
        s<<' '<<name<<"_measured="<<(a.measured?1:0);
    };
    whole("roll_degrees",sample.roll);whole("pitch_degrees",sample.pitch);
    fine("roll",sample.roll);fine("pitch",sample.pitch);
    s<<" yaw_measured="<<(sample.yaw.measured?1:0)<<" level_raw_words="<<std::hex<<std::setfill('0')
     <<std::setw(8)<<sample.roll.word<<','<<std::setw(8)<<sample.pitch.word<<','<<std::setw(8)<<sample.yaw.word<<std::dec
     <<" level_pose="<<D810LevelPoseName(D810LevelPoseOf(sample));
    return s.str();
}
inline bool D810LevelVisible(const std::optional<D810LevelSample>& sample,bool active,
    std::chrono::steady_clock::time_point received,std::chrono::steady_clock::time_point now){
    return active && sample.has_value() && now>=received && now-received<std::chrono::seconds(2);
}
// Last-boundary allowlist. This adapter can never dispatch capture/property writes.
inline bool AllowedD810PreviewRequest(IPortableDeviceValues* request) {
    if (!request) return false;
    GUID category{}; DWORD id{};
    if (request->GetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY, &category) != S_OK ||
        request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &id) != S_OK) return false;
    PROPERTYKEY command{category,id};
    if (IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_READ_DATA) ||
        IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER)) return true;
    DWORD opcode{};
    if (request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&opcode) != S_OK) return false;
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    DWORD count{};
    if (request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&parameters) != S_OK ||
        !parameters || parameters->GetCount(&count) != S_OK) return false;
    if(opcode==0x1015 && count==1 && IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ)){
        PROPVARIANT value{};const auto hr=parameters->GetAt(0,&value);
        bool allowed=hr==S_OK && value.vt==VT_UI4 && D810PreviewPropertyBytes(value.ulVal)!=0;
        PropVariantClear(&value);return allowed;
    }
    if(opcode==0x9204 && count==2 && IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE)){
        PROPVARIANT direction{},steps{};
        const auto first=parameters->GetAt(0,&direction),second=parameters->GetAt(1,&steps);
        const bool allowed=first==S_OK && second==S_OK && direction.vt==VT_UI4 && steps.vt==VT_UI4 &&
            (direction.ulVal==1 || direction.ulVal==2) && steps.ulVal==10;
        PropVariantClear(&direction);PropVariantClear(&steps);return allowed;
    }
    if(count!=0)return false;
    return (IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE) &&
        (opcode==0x9201 || opcode==0x9202 || opcode==0x90c1 || opcode==0x90c8)) ||
        (IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ) && opcode==0x9203);
}
// Session ownership is required even for cleanup. END/Stop remain permitted
// after a frame deadline so a timed-out transfer can still be closed safely.
inline bool AdmitD810PreviewDispatch(IPortableDeviceValues* request,bool owned,bool stop_requested,bool expired){
    if(!owned || !AllowedD810PreviewRequest(request))return false;
    GUID category{};DWORD id{},opcode{};
    request->GetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY,&category);
    request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,&id);
    request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&opcode);
    const PROPERTYKEY command{category,id};
    if(IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER) ||
        (IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE) && opcode==0x9202))return true;
    if(expired)return false;
    return !(stop_requested && (opcode==0x9201 || opcode==0x9203 || opcode==0x90c1 || opcode==0x9204));
}
}
