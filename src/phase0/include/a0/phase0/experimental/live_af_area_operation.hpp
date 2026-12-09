#pragma once
// The flow of one AF frame move (#426) and the sentences of its result. The development preview runs it on
// its own send port; the camera agent will run it on the product send port.
//
// This header names no operation code and builds no request: the request is made by `build_request` of the
// caller, and what reaches the camera is decided by the caller's own gate, which `send` goes through. It has
// no conditional compilation and names nothing of a window.
#include "a0/phase0/experimental/live_af_area.hpp"
#include "a0/phase0/experimental/live_focus_operation.hpp"
#include "a0/phase0/experimental/wpd_live_view_codec.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include <PortableDevice.h>
#include <WpdMtpExtensions.h>
#include <functional>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

namespace a0::phase0::experimental {
// One click, one try. The steps and what each leaves unsent:
//   DeviceReady -> read the focus mode -> AF-capable value only -> bounds still usable and unchanged ->
//   the request exactly once -> DeviceReady for the completion.
// Nothing is retried, no AF follows, and a result that is not known ends the flow. A completion that
// cannot be established after the request was sent is such a result (Uncertain), as it is for the AF button.
enum class LiveAfOutcome { Placed, RefusedByBody, Uncertain, Blocked, NotSent };
enum class LiveAfNotSent { None, Interrupted, BoundsUnusable, BoundsChanged };
struct LiveAfResult {
    LiveAfOutcome outcome{LiveAfOutcome::NotSent};
    LiveAfNotSent not_sent{LiveAfNotSent::None};
    LiveFocusAdmission admission{LiveFocusAdmission::Allow}; // Blocked only
    DWORD mode{0xffffffff};
    unsigned dispatches{};
    WpdLiveViewCommandResult command;
    DWORD completion{};
    bool ready_confirmed{};
};
struct LiveAfHooks {
    std::function<bool(DWORD* completion)> wait_ready;                // DeviceReady; false when interrupted
    std::function<DWORD()> read_focus_mode;                           // the focus mode now
    std::function<std::optional<LiveAfBounds>()> bounds;              // from the latest frame header
    std::function<LiveAfClock::time_point()> now;
    std::function<bool()> stopping;
    // Optional. Called once, after every check and right before the request is built and sent: false when the move is no longer
    // allowed (nothing is sent). The camera agent puts its reservation into the armed state here; the development window sets none.
    std::function<bool()> arm;
    std::function<WpdValues(DWORD x,DWORD y)> build_request;          // the request for a position
    std::function<WpdLiveViewExchange(IPortableDeviceValues*)> send;  // the caller's gate and the transport
};
inline LiveAfResult RunLiveAfArea(const LiveAfPoint& point,const LiveAfHooks& hooks){
    if(!hooks.build_request)throw std::invalid_argument("AF frame request builder is not set");
    LiveAfResult out;
    if(!point.Plausible()){out.not_sent=LiveAfNotSent::BoundsUnusable;return out;}
    if(!hooks.wait_ready(nullptr)){out.not_sent=LiveAfNotSent::Interrupted;return out;}
    out.mode=hooks.read_focus_mode();
    // The same condition as the AF button: AF-S or AF-F. A manual-focus value never reaches the body.
    out.admission=AdmitLiveFocusMode(LiveFocusAction::AutoFocus,out.mode);
    if(out.admission!=LiveFocusAdmission::Allow){out.outcome=LiveAfOutcome::Blocked;return out;}
    const auto bounds=hooks.bounds();
    if(!LiveAfBoundsUsable(bounds,hooks.now())){out.not_sent=LiveAfNotSent::BoundsUnusable;return out;}
    if(bounds->width!=point.width || bounds->height!=point.height){out.not_sent=LiveAfNotSent::BoundsChanged;return out;}
    if(hooks.stopping()){out.not_sent=LiveAfNotSent::Interrupted;return out;}
    if(hooks.arm && !hooks.arm()){out.not_sent=LiveAfNotSent::Interrupted;return out;}
    auto request=hooks.build_request(point.x,point.y);
    auto reply=hooks.send(request.Get());
    out.dispatches=1;
    out.command=InspectWpdLiveViewCommand(reply.status,reply.results.Get(),true);
    // Neither accepted nor refused by the body: the body may or may not have moved the frame. No second try.
    if(!out.command.Ok() && out.command.error!=WpdLiveViewResultError::MtpRejected){out.outcome=LiveAfOutcome::Uncertain;return out;}
    out.outcome=out.command.Ok()?LiveAfOutcome::Placed:LiveAfOutcome::RefusedByBody;
    out.ready_confirmed=hooks.wait_ready(&out.completion);
    // The request was sent and its completion cannot be established: the result is not known.
    if(!out.ready_confirmed)out.outcome=LiveAfOutcome::Uncertain;
    return out;
}
// The sentence of a result, or an empty one when there is nothing to say (the move was interrupted before
// anything was sent).
inline std::wstring LiveAfResultText(const LiveAfResult& result){
    switch(result.outcome){
    case LiveAfOutcome::Placed:
        return L"AF枠の移動コマンド完了（緑の枠で位置を確認。AFは押していません）";
    case LiveAfOutcome::RefusedByBody:{
        std::wostringstream text;text<<L"カメラが枠の移動を拒否: 0x"<<std::hex<<std::uppercase<<result.command.mtp_response<<L"（本体のAFエリア設定を確認）";
        return text.str();}
    case LiveAfOutcome::Blocked:
        return result.admission==LiveFocusAdmission::NeedsAfSwitch?L"本体・レンズのAF/MスイッチをAF側にしてください（MFのため枠は送りません）":
            L"未対応のフォーカス設定です（枠は送りません）";
    case LiveAfOutcome::NotSent:
        if(result.not_sent!=LiveAfNotSent::Interrupted)return L"AF枠の位置情報が古いため、枠は送りませんでした";
        break;
    case LiveAfOutcome::Uncertain:
        return L"AF枠の移動の結果が不明です。再送しません";
    }
    return L"";
}
}
