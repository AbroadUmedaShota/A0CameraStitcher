#pragma once
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/fixed_composite_text.hpp"
#include "a0/phase0/experimental/still_pair.hpp"
#include <cstdint>
#include <cwchar>
#include <string>

// Operator-facing sentences for a pair capture that stopped before any shutter (#430). They name,
// per body, what the camera answered and what to do next, in plain Japanese with the notice
// code in brackets. They carry no path, no device identifier and no notice parameter.
// Compile this header with /utf-8.
namespace a0::phase0::experimental {
namespace still_pair_text_detail {
inline std::wstring CodeText(std::uint16_t code){
    wchar_t text[16]{};std::swprintf(text,16,L"0x%04X",static_cast<unsigned>(code));return text;
}
inline std::wstring BodyName(int index){return index==0?L"A":L"B";}
inline std::string_view BodyAlias(int index){return index==0?"CAM-A":"CAM-B";}
inline bool IsNoticeEvent(const VerifiedStillPreflight& status){
    return status.kind==StillPreflightKind::Event && !(status.event_code && *status.event_code==0xc101);
}
inline bool IsImageEvent(const VerifiedStillPreflight& status){
    return status.kind==StillPreflightKind::Event && status.event_code && *status.event_code==0xc101;
}
inline std::wstring EventSentence(const VerifiedStillPreflight& status){
    if(!status.event_code)return L"想定していない知らせがありました。";
    const auto code=*status.event_code;
    if(code==0xc102 || code==0x400d)return L"前の撮影の『撮影終了』の知らせが本体に残っていました（"+CodeText(code)+L"）。";
    if(code==0x4005)return L"本体から『記録先が外れた』という知らせが届いていました（"+CodeText(code)+L"）。USB の抜き差し後に出ることがあります。";
    if(code==0xc101)return L"PC に取り込んでいない画像が本体にある、という知らせがありました（"+CodeText(code)+L"）。";
    return L"想定していない知らせがありました（"+CodeText(code)+L"）。";
}
inline std::wstring NotCheckedReason(const VerifiedStillPair& pair,int index){
    const auto& other=pair.preflight[1-index];
    if(pair.preflight_checked[1-index] && (other.kind==StillPreflightKind::Identity || other.kind==StillPreflightKind::Transport || other.kind==StillPreflightKind::Close))
        return L"（"+BodyName(1-index)+L" の接続を確かめられなかったため）";
    return L"（制限時間または停止の要求のため）";
}
inline std::wstring BodyLine(const VerifiedStillPair& pair,int index){
    const auto name=BodyName(index)+L"：";
    if(!pair.preflight_checked[index])return name+L"点検していません"+NotCheckedReason(pair,index)+L"。";
    const auto& status=pair.preflight[index];
    if(status.ready && status.closed)return name+L"点検は通りました。";
    switch(status.kind){
    case StillPreflightKind::Event:return name+EventSentence(status);
    case StillPreflightKind::NotSettled:return name+L"本体の状態が続けて変わったので止めました。";
    case StillPreflightKind::Quality:return name+L"画質が JPEG Fine になっていません。";
    case StillPreflightKind::Size:return name+L"画像サイズが L になっていません。";
    case StillPreflightKind::RecordingMedia:return WidenUtf8(capture_stage_text::DescribeLocalNotice(
        capture_stage_text::LocalNotice::RecordingDestination,BodyAlias(index)));
    case StillPreflightKind::LiveViewOn:return name+L"ライブビューが止まり切っていませんでした。";
    case StillPreflightKind::NotReady:return name+L"本体が 10 秒たっても準備中のままでした。";
    case StillPreflightKind::OutOfFocus:return name+L"ピントが合っていないと本体が答えました。";
    case StillPreflightKind::Identity:return name+L"登録済みのカメラとして確かめられませんでした。";
    case StillPreflightKind::Transport:return name+L"本体と通信できませんでした。";
    case StillPreflightKind::Close:return name+L"点検の後の接続の終了を確かめられませんでした。";
    case StillPreflightKind::DeadlineStop:return name+L"制限時間または停止の要求で点検を終えられませんでした。";
    default:return name+L"点検を終えられませんでした。";
    }
}
}
// The status text of a pair whose preflight stopped it: one line saying nothing was exposed, the
// next step, then one line per body. The step comes second because the status row holds four
// lines and a narrow window cuts the last one. Empty when the preflight did not stop the pair or
// no body was checked, so the caller keeps its existing text.
inline std::wstring DescribeStillPairPreflightRefusal(const VerifiedStillPair& pair){
    using namespace still_pair_text_detail;
    if(pair.complete || pair.preflight_complete || pair.shutter_dispatched[0] || pair.shutter_dispatched[1])return {};
    bool any_refused=false;
    for(int i=0;i<2;++i)if(pair.preflight_checked[i] && !(pair.preflight[i].ready && pair.preflight[i].closed))any_refused=true;
    if(!any_refused)return {};
    std::wstring lines;
    bool escalate=false,notice=false,settings=false,focus=false;
    for(int i=0;i<2;++i){
        lines+=L"\n"+BodyLine(pair,i);
        if(!pair.preflight_checked[i]){escalate=true;continue;}
        const auto& status=pair.preflight[i];
        if(status.ready && status.closed)continue;
        switch(status.kind){
        case StillPreflightKind::Event:if(IsImageEvent(status))escalate=true;else notice=true;break;
        case StillPreflightKind::NotSettled:case StillPreflightKind::LiveViewOn:case StillPreflightKind::NotReady:notice=true;break;
        case StillPreflightKind::Quality:case StillPreflightKind::Size:case StillPreflightKind::RecordingMedia:settings=true;break;
        case StillPreflightKind::OutOfFocus:focus=true;break;
        default:escalate=true;break;
        }
    }
    // One next step only. A leftover notice and a focus miss are both cleared by restarting and checking AF, so they share
    // a sentence; any other mix, or a body that cannot be checked, gets the general one.
    const wchar_t* step=L"この画面を閉じて、担当者に知らせてください。";
    if(!escalate && !(settings && (notice || focus))){
        if(settings)step=L"本体の設定を直し、アプリを閉じて起動し直してから、もう一度撮影してください。";
        else if(focus)step=L"アプリを閉じて起動し直し、AF で確かめてから撮影してください。";
        else if(notice)step=L"アプリを閉じて起動し直してください。残っていた知らせは読み取ったので、次は通る見込みです。";
    }
    return std::wstring(L"撮影前の点検で止めました。A・B どちらもシャッターは切っていません。\n")+step+lines;
}
// One line per body that read an image notice it did not import while waiting for the
// completion before Close, then what to do. Empty when no body did.
inline std::wstring DescribeStillPairLateObjects(const VerifiedStillPair& pair){
    std::wstring text;
    for(int i=0;i<2;++i)
        if(pair.originals[i].late_object_event)text+=std::wstring(text.empty()?L"":L"\n")+still_pair_text_detail::BodyName(i)+L"：撮影は完了できませんでしたが、本体に取り込んでいない画像が残っているかもしれません。";
    if(!text.empty())text+=L"\nこの画面を閉じて、担当者に知らせてください。";
    return text;
}
// The same for a single-camera capture that failed: the body is the one that was shot.
inline std::wstring DescribeStillSingleLateObject(){
    return L"撮影は完了できませんでしたが、本体に取り込んでいない画像が残っているかもしれません。\nこの画面を閉じて、担当者に知らせてください。";
}
}
