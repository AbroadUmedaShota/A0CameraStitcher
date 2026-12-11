#pragma once
#include "a0/phase0/experimental/wpd_live_view_codec.hpp"
#include <PortableDevice.h>
#include <WpdMtpExtensions.h>
#include <chrono>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

namespace a0::phase0::experimental {
enum class LiveFocusAction { AutoFocus, Near, Far };
enum class LiveFocusAdmission { Allow, NeedsAfSwitch, NeedsAfS, UnsupportedMode };
inline LiveFocusAdmission AdmitLiveFocusMode(LiveFocusAction action,DWORD mode){
    if(action!=LiveFocusAction::AutoFocus && action!=LiveFocusAction::Near && action!=LiveFocusAction::Far)
        return LiveFocusAdmission::UnsupportedMode;
    if(mode==3 || mode==4)return LiveFocusAdmission::NeedsAfSwitch;
    if(mode==0)return LiveFocusAdmission::Allow;
    if(mode==2)return action==LiveFocusAction::AutoFocus?LiveFocusAdmission::Allow:LiveFocusAdmission::NeedsAfS;
    return LiveFocusAdmission::UnsupportedMode;
}
inline constexpr DWORD LiveFineFocusSteps=10;
inline bool ValidLiveFocusAction(LiveFocusAction action){
    return action==LiveFocusAction::AutoFocus || action==LiveFocusAction::Near || action==LiveFocusAction::Far;
}
// Numbers/directions from public MIT NikonBase at the fixed commit in NOTICE.
// AF-only is NOT the AF-and-capture operation. Fine drive has one fixed small step.
// The source check of the focus build (tests/wpd_camera_agent_source_tests.cmake) compares the whole body of this function, as the
// compiler sees it, with a fixed text. The body therefore uses no macro: HRESULT{} is S_OK. Change the body and that text together.
inline WpdValues BuildLiveFocusRequest(LiveFocusAction action){
    if(!ValidLiveFocusAction(action))throw std::invalid_argument("invalid focus action");
    auto request=BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
    if(request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,
        action==LiveFocusAction::AutoFocus?0x90c1:0x9204)!=HRESULT{})throw std::runtime_error("focus opcode");
    if(action!=LiveFocusAction::AutoFocus){
        Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
        if(request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS,&args)!=HRESULT{})throw std::runtime_error("focus args");
        PROPVARIANT value{};value.vt=VT_UI4;value.ulVal=action==LiveFocusAction::Near?1:2;
        if(args->Add(&value)!=HRESULT{})throw std::runtime_error("focus direction");
        value.ulVal=LiveFineFocusSteps;if(args->Add(&value)!=HRESULT{})throw std::runtime_error("focus step");
    }
    return request;
}
enum class LiveFocusResult { Completed, NeedsAfSwitch, NeedsAfS, UnsupportedMode, CameraRefused, Stopped, Uncertain };
struct LiveFocusOutcome {
    LiveFocusResult result;
    DWORD response{};
};
inline std::wstring LiveFocusText(LiveFocusAction action, LiveFocusOutcome outcome) {
    switch (outcome.result) {
    case LiveFocusResult::Completed:
        switch (action) {
        case LiveFocusAction::AutoFocus: return L"AFコマンド完了（合焦は映像で確認）";
        case LiveFocusAction::Near: return L"近くへ微調整しました";
        case LiveFocusAction::Far: return L"遠くへ微調整しました";
        }
        break;
    case LiveFocusResult::NeedsAfSwitch: return L"本体・レンズのAF/MスイッチをAF側にしてください";
    case LiveFocusResult::NeedsAfS: return L"微調整にはライブビューのAF-S設定が必要です";
    case LiveFocusResult::UnsupportedMode: return L"未対応のフォーカス設定です";
    case LiveFocusResult::Stopped: return L"操作を取り消しました";
    case LiveFocusResult::Uncertain: return L"結果が分からないため両方のライブを停止しました";
    case LiveFocusResult::CameraRefused: {
        std::wostringstream text;
        text << L"カメラが操作を拒否: 0x" << std::hex << std::uppercase << outcome.response << L"（AF設定・レンズを確認）";
        return text.str();
    }
    }
    return L"未対応のフォーカス設定です";
}
// The sentence while one press runs. The development window and the operator screen show the same words.
inline std::wstring LiveFocusRunningText(LiveFocusAction action) {
    return action == LiveFocusAction::AutoFocus ? L"AF 実行中…" : L"ピント微調整中…";
}
// The sentence of a mode that the worker would refuse, so that a button can say it before it is pressed.
inline LiveFocusResult LiveFocusRefusalOf(LiveFocusAdmission admission) {
    switch (admission) {
    case LiveFocusAdmission::NeedsAfSwitch: return LiveFocusResult::NeedsAfSwitch;
    case LiveFocusAdmission::NeedsAfS: return LiveFocusResult::NeedsAfS;
    case LiveFocusAdmission::UnsupportedMode: return LiveFocusResult::UnsupportedMode;
    case LiveFocusAdmission::Allow: break;
    }
    return LiveFocusResult::Completed;
}

// The worker has exclusive access to the target between frames. A drive whose reply or final readiness
// cannot be established is uncertain. The caller stops the pair on that result.
// Before the drive nothing has been sent: when the readiness or the focus mode cannot be read (the body stays
// busy until the deadline, answers DeviceReady with an error, or the mode read fails), the press ends as
// Stopped (not sent), drives nothing and does not stop the pair. In the operator screen's camera a transfer
// that such a failure left open is the product send gate's matter: it refuses what follows, and the frame loop
// fails as it would without a press. The development window has no such gate: after such a failure it sends
// the BEGIN of its next frame as well (the press itself has driven nothing).
template<class Ready, class ReadMode, class MaySend, class Drive>
LiveFocusOutcome RunLiveFocus(LiveFocusAction action, Ready ready, ReadMode read_mode, MaySend may_send, Drive drive) {
    if (!ValidLiveFocusAction(action)) return {LiveFocusResult::UnsupportedMode};
    LiveFocusAdmission admission{LiveFocusAdmission::UnsupportedMode};
    try {
        if (!ready()) return {LiveFocusResult::Stopped};
        admission = AdmitLiveFocusMode(action, read_mode());
    } catch (...) {
        return {LiveFocusResult::Stopped};
    }
    switch (admission) {
    case LiveFocusAdmission::NeedsAfSwitch: return {LiveFocusResult::NeedsAfSwitch};
    case LiveFocusAdmission::NeedsAfS: return {LiveFocusResult::NeedsAfS};
    case LiveFocusAdmission::UnsupportedMode: return {LiveFocusResult::UnsupportedMode};
    case LiveFocusAdmission::Allow: break;
    }
    if (!may_send()) return {LiveFocusResult::Stopped};
    try {
        // An empty result means the send boundary refused the request before it reached the camera.
        const std::optional<WpdLiveViewCommandResult> reply = drive(action);
        if (!reply) return {LiveFocusResult::Stopped};
        if (!reply->Ok() && reply->error != WpdLiveViewResultError::MtpRejected) return {LiveFocusResult::Uncertain};
        const auto completion = ready();
        if (!completion) return {LiveFocusResult::Uncertain};
        if (!reply->Ok()) return {LiveFocusResult::CameraRefused, reply->mtp_response};
        if (*completion == 0xa002) return {LiveFocusResult::CameraRefused, *completion};
        return {LiveFocusResult::Completed};
    } catch (...) {
        return {LiveFocusResult::Uncertain};
    }
}
}
