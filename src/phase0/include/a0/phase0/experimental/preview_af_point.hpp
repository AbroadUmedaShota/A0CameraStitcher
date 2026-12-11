#pragma once
// AF frame of the development Live View preview (#426).
//
// The reading of the frame header, the validity, the click conversion, the rectangles, the state of one
// camera, the flow of one move and its sentences are shared with the camera agent and live in
// live_af_area.hpp and live_af_area_operation.hpp. What stays here is what only the development preview
// has: the request itself and the dedicated allowlist that admits it, and the names the preview and its
// tests use for the shared parts.
#include "a0/phase0/experimental/d810_preview.hpp"
#include "a0/phase0/experimental/live_af_area.hpp"
#include "a0/phase0/experimental/live_af_area_operation.hpp"
#include "a0/phase0/experimental/preview_focus.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

namespace a0::phase0::experimental {
// The names the development preview uses for the shared parts.
using PreviewAfRect=LiveAfRect;
using PreviewAfClock=LiveAfClock;
inline constexpr auto PreviewAfBoundsMaxAge=LiveAfBoundsMaxAge;
using PreviewAfBounds=LiveAfBounds;
using PreviewAfLogThrottle=LiveAfLogThrottle;
using PreviewAfMark=LiveAfMark;
using PreviewAfState=LiveAfState;
using PreviewAfPointOutcome=LiveAfOutcome;
using PreviewAfPointNotSent=LiveAfNotSent;
using PreviewAfPointResult=LiveAfResult;
using PreviewAfPointHooks=LiveAfHooks;
inline std::optional<PreviewAfRect> PreviewAfFrameOnDisplay(const D810AfHeader& header,const PreviewAfRect& picture){
    return LiveAfFrameInRect(header,picture);
}
inline std::optional<PreviewAfBounds> PreviewAfBoundsFrom(const std::optional<D810AfHeader>& frame,PreviewAfClock::time_point at){
    return LiveAfBoundsFrom(frame,at);
}
inline bool PreviewAfBoundsUsable(const std::optional<PreviewAfBounds>& bounds,PreviewAfClock::time_point now){
    return LiveAfBoundsUsable(bounds,now);
}
inline std::optional<PreviewAfPointRequest> PreviewAfPointFromClick(const PreviewAfRect& picture,int click_x,int click_y,const D810AfHeader& header){
    return LiveAfPointFromClick(picture,click_x,click_y,header);
}
// A click on a picture shown at another size than its JPEG (the development window), as a point in the header's
// space. It takes the two steps of the operator screen: the display pixel -> the JPEG pixel that holds its middle
// (the pixel is cut down to a whole pixel), then that JPEG pixel -> the header's space. The same click on the
// same picture therefore gives the same point as the pixel the operator screen sends.
inline std::optional<PreviewAfPointRequest> PreviewAfPointFromDisplay(const PreviewAfRect& picture,int click_x,int click_y,unsigned jpeg_width,unsigned jpeg_height,const D810AfHeader& header){
    const auto pixel=LiveAfJpegPixelFromDisplay(picture,click_x,click_y,jpeg_width,jpeg_height);
    if(!pixel)return {};
    return LiveAfPointFromJpegPixel(jpeg_width,jpeg_height,pixel->x,pixel->y,header);
}

// ---------------------------------------------------------------------------------------------
// Moving the AF frame once per click.
//
// ChangeAfArea 0x9205 takes two UINT32 parameters (x, then y) and has no data phase. Public sources
// and their lines are in third_party/PTP_PROTOCOL_REFERENCES.md. That a D810 accepts it, the origin
// of the coordinates and whether the point is the centre or a corner of the frame are not
// established (unverified): the point is the centre because the public driver draws the frame
// around FocusX/FocusY, and the answer of the body is shown back as the green frame.
//
// This request is NOT admitted by AllowedD810PreviewRequest (that allowlist is unchanged and its
// test still expects a refusal). Only the dedicated gate below admits it, and nothing else.
// ---------------------------------------------------------------------------------------------
inline WpdValues BuildPreviewAfPointRequest(DWORD x,DWORD y){
    auto request=BuildWpdLiveViewOperation(WpdLiveViewOperation::Start); // EXECUTE_COMMAND_WITHOUT_DATA_PHASE, no parameters yet
    if(request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,0x9205)!=S_OK)throw std::runtime_error("af point opcode");
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
    if(request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args)!=S_OK)throw std::runtime_error("af point args");
    PROPVARIANT value{};value.vt=VT_UI4;value.ulVal=x;
    if(args->Add(&value)!=S_OK)throw std::runtime_error("af point x");
    value.ulVal=y;
    if(args->Add(&value)!=S_OK)throw std::runtime_error("af point y");
    return request;
}
// The dedicated allowlist. It admits one thing: operation 0x9205 as a command without a data phase,
// with exactly two UINT32 parameters, x < width and y < height of the bounds read from a frame header
// less than two seconds ago. Every other request, including the ones the Live View allowlist admits,
// is refused here.
inline bool AllowedPreviewAfPointRequest(IPortableDeviceValues* request,const std::optional<PreviewAfBounds>& bounds,PreviewAfClock::time_point now){
    if(!request || !LiveAfBoundsUsable(bounds,now))return false;
    GUID category{};DWORD id{},opcode{};
    if(request->GetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY,&category)!=S_OK ||
        request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,&id)!=S_OK)return false;
    const PROPERTYKEY command{category,id};
    if(!IsEqualPropertyKey(command,WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE))return false;
    if(request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,&opcode)!=S_OK || opcode!=0x9205)return false;
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    DWORD count{};
    if(request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&parameters)!=S_OK ||
        !parameters || parameters->GetCount(&count)!=S_OK || count!=2)return false;
    PROPVARIANT x{},y{};
    const auto first=parameters->GetAt(0,&x),second=parameters->GetAt(1,&y);
    const bool allowed=first==S_OK && second==S_OK && x.vt==VT_UI4 && y.vt==VT_UI4 && x.ulVal<bounds->width && y.ulVal<bounds->height;
    PropVariantClear(&x);PropVariantClear(&y);return allowed;
}
// Session ownership, stop request and the I/O deadline, as for the other Live View operations: a
// request is never sent for a camera this process does not own, after a stop was asked for, or
// after the deadline.
inline bool AdmitPreviewAfPointDispatch(IPortableDeviceValues* request,const std::optional<PreviewAfBounds>& bounds,
    PreviewAfClock::time_point now,bool owned,bool stop_requested,bool expired){
    return owned && !stop_requested && !expired && AllowedPreviewAfPointRequest(request,bounds,now);
}

// One click, one try: the shared flow (RunLiveAfArea), with the request of this header. A caller that
// sets no `build_request` gets BuildPreviewAfPointRequest.
inline PreviewAfPointResult RunPreviewAfPoint(const PreviewAfPointRequest& point,const PreviewAfPointHooks& hooks){
    PreviewAfPointHooks run=hooks;
    if(!run.build_request)run.build_request=[](DWORD x,DWORD y){return BuildPreviewAfPointRequest(x,y);};
    return RunLiveAfArea(point,run);
}
}
