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
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include <PortableDevice.h>
#include <WpdMtpExtensions.h>

namespace a0::phase0::experimental {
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
