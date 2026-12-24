#pragma once
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/still_pair.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The sentences for what one body's read-only check before a still capture answered (#430, #458). This is the one place that maps a refusal
// kind to its sentence: the development window (still_pair_text.hpp) and the operator app's camera agent (wpd_camera_agent_v3_capture.hpp)
// both read it, so the two never say a different thing for the same refusal. It has no window and no I/O.
// A sentence is UTF-8, names no body, and carries no path, no device identifier and no notice parameter; the notice code in brackets is a
// public protocol code. Compile this header with /utf-8.
namespace a0::phase0::experimental::still_preflight_text {

inline std::string NoticeCode(std::uint16_t code){
    char text[16]{};std::snprintf(text,sizeof text,"0x%04X",static_cast<unsigned>(code));return text;
}
inline std::string EventSentence(const VerifiedStillPreflight& status){
    if(!status.event_code)return "想定していない知らせがありました。";
    const auto code=*status.event_code;
    if(code==0xc102 || code==0x400d)return "前の撮影の『撮影終了』の知らせが本体に残っていました（"+NoticeCode(code)+"）。";
    if(code==0x4005)return "本体から『記録先が外れた』という知らせが届いていました（"+NoticeCode(code)+"）。USB の抜き差し後に出ることがあります。";
    if(code==0xc101)return "PC に取り込んでいない画像が本体にある、という知らせがありました（"+NoticeCode(code)+"）。";
    return "想定していない知らせがありました（"+NoticeCode(code)+"）。";
}
// The sentence of one refused body, with no body name. Empty for the recording destination: its sentence names the body's own setting
// (capture_stage_text::DescribeLocalNotice for the window, the result's own recording destination row for the camera agent), so a caller
// says it its own way. A refusal with no kind says only that the check did not end.
inline std::string RefusalSentence(const VerifiedStillPreflight& status){
    switch(status.kind){
    case StillPreflightKind::Event:return EventSentence(status);
    case StillPreflightKind::NotSettled:return "本体の状態が続けて変わったので止めました。";
    case StillPreflightKind::Quality:return "画質が JPEG Fine になっていません。";
    case StillPreflightKind::Size:return "画像サイズが L になっていません。";
    case StillPreflightKind::RecordingMedia:return {};
    case StillPreflightKind::LiveViewOn:return "ライブビューが止まり切っていませんでした。";
    case StillPreflightKind::LiveViewOff:return std::string(capture_stage_text::kLiveViewOffSentenceDraft);
    case StillPreflightKind::NotReady:return "本体が 10 秒たっても準備中のままでした。";
    case StillPreflightKind::OutOfFocus:return "ピントが合っていないと本体が答えました。";
    case StillPreflightKind::Identity:return "登録済みのカメラとして確かめられませんでした。";
    case StillPreflightKind::Transport:return "本体と通信できませんでした。";
    case StillPreflightKind::Close:return "点検の後の接続の終了を確かめられませんでした。";
    case StillPreflightKind::DeadlineStop:return "制限時間または停止の要求で点検を終えられませんでした。";
    default:return "点検を終えられませんでした。";
    }
}

// #466 draft. What a person does next, for one refused body, in the order in which it is most likely to help. The camera agent's rows add
// it after RefusalSentence (a sentence of its own for a refusal that names no body is made elsewhere); the development window's sentences
// are not changed here. `camera_word` is the word of the screen for the body ("左のカメラ"), which gives the side of the focus button.
// A refusal whose notice says an image or the card is held ends in the hold's own steps; every other one ends in the press that retries,
// which is capture_stage_text::kPressCaptureDraft (the capture of one camera and a calibration shot change it: AdaptRowsToOneCameraShotDraft,
// AdaptRowsToCalibrationShotDraft).
inline std::string AfButtonDraft(std::string_view camera_word){
    constexpr std::string_view left="左",right="右";
    if(camera_word.substr(0,left.size())==left)return "［左AF］";
    if(camera_word.substr(0,right.size())==right)return "［右AF］";
    return "［左AF］または［右AF］";
}
inline std::string RefusalActionDraft(const VerifiedStillPreflight& status,std::string_view camera_word){
    switch(status.kind){
    case StillPreflightKind::Event:
        if(status.event_code && (*status.event_code==0xc101 || *status.event_code==0x4002))
            return "カメラの電源を切って入れ直し、準備の画面で止めを解いてから、もう一度［撮影］を押してください";
        return "もう一度［撮影］を押してください。続く時は、カメラの電源を入れ直してください";
    case StillPreflightKind::NotSettled:return "カメラ本体のボタンやダイヤルに触れずに少し待ってから、もう一度［撮影］を押してください";
    case StillPreflightKind::Quality:return "カメラ本体で画質を JPEG Fine にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません";
    case StillPreflightKind::Size:return "カメラ本体で画像サイズを L にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません";
    case StillPreflightKind::RecordingMedia:return {};
    case StillPreflightKind::LiveViewOn:return "カメラ本体でライブビューが入っていないか確かめ、入っていれば止めてから、もう一度［撮影］を押してください";
    case StillPreflightKind::LiveViewOff:return std::string(capture_stage_text::kLiveViewOffActionDraft);
    case StillPreflightKind::NotReady:return "カメラ本体の処理が終わるのを待ってから、もう一度［撮影］を押してください。続く時は、カメラの電源を入れ直してください";
    case StillPreflightKind::OutOfFocus:return AfButtonDraft(camera_word)+"でピントを合わせてから、もう一度［撮影］を押してください";
    case StillPreflightKind::Identity:return "カメラの USB をつなぎ直し、ライブを止めて、ライブを始め直してから、"+std::string(capture_stage_text::kPressCaptureDraft);
    case StillPreflightKind::Transport:return "カメラの USB と電源を確かめてから、もう一度［撮影］を押してください";
    case StillPreflightKind::Close:return "カメラの電源を切って入れ直してから、もう一度［撮影］を押してください";
    case StillPreflightKind::DeadlineStop:return "もう一度［撮影］を押してください";
    default:return "もう一度［撮影］を押してください。続く時は、カメラの USB と電源を確かめてください";
    }
}

// What the operator app's camera agent says in the result of a capture that stopped at its checks before any shutter: one row for each
// body that the check (or the recheck right before the shutter) refused, in the order of the registered bodies. The row names the body the
// way the rest of the screen does, by its place and not by its alias (the pipe's rule for a displayed sentence refuses an alias).
// The words follow the recalibration's own (recalibration_text.hpp CameraWord): body 0 is the left camera and body 1 the right one.
struct RefusalRow {std::string kind;std::string text;};
inline constexpr std::array<std::string_view,2> kBodyWords{"左のカメラ","右のカメラ"};
inline constexpr std::array<std::string_view,2> kRowKinds{"refusalLeft","refusalRight"};
// The words and the kinds of the rows of the two bodies, in registered order, for a placement that is not today's: the word and the kind of
// the side where each body sits now (made by rig_layout_text.hpp BodyCameraWords and RefusalRowKindOf; no alias, the pipe refuses one).
struct BodyRowNames {std::array<std::string,2> words;std::array<std::string,2> kinds;};
// Whether a refusal has a row of its own in the result. A refusal with no kind is a settings refusal (its rows say it); the recording
// destination has its own row of the result.
inline bool HasRowOfItsOwn(const VerifiedStillPreflight& status){
    return status.kind!=StillPreflightKind::None && status.kind!=StillPreflightKind::RecordingMedia;
}
// `refused[i]` is what refused body i, or null when body i did not refuse (or was not checked). Nothing is made for a body without a row of
// its own.
inline std::vector<RefusalRow> AgentRefusalRows(const std::array<const VerifiedStillPreflight*,2>& refused){
    std::vector<RefusalRow> rows;
    for(std::size_t i=0;i<refused.size();++i){
        if(!refused[i] || !HasRowOfItsOwn(*refused[i]))continue;
        rows.push_back({std::string(kRowKinds[i]),std::string(kBodyWords[i])+"："+RefusalSentence(*refused[i])+RefusalActionDraft(*refused[i],kBodyWords[i])});
    }
    return rows;
}
// The same rows with the word and the kind of each body taken from `names` (the placement now). With today's placement `names` holds
// kBodyWords and kRowKinds and the rows are the same ones, byte for byte.
inline std::vector<RefusalRow> AgentRefusalRows(const std::array<const VerifiedStillPreflight*,2>& refused,const BodyRowNames& names){
    std::vector<RefusalRow> rows;
    for(std::size_t i=0;i<refused.size();++i){
        if(!refused[i] || !HasRowOfItsOwn(*refused[i]))continue;
        rows.push_back({names.kinds[i],names.words[i]+"："+RefusalSentence(*refused[i])+RefusalActionDraft(*refused[i],names.words[i])});
    }
    return rows;
}

}
