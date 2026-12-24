#pragma once
#include "a0/phase0/experimental/capture_hold_signals.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace a0::phase0::experimental {
struct VerifiedStillOriginal {
    bool success{},closed{};
    std::filesystem::path path;
    std::uintmax_t bytes{};
    std::string sha256,error;
    bool out_of_focus{};
    // An image notification (0xC101) was read after the shutter, but not imported, while the
    // session waited for the completion notice before Close (#430). The body may still hold an
    // image that nothing in this transaction retrieved.
    bool late_object_event{};
    bool published{};
    CaptureHoldSignals holds{.notification_read_complete=true};
    // #466: the body answered "out of focus" (0xA002) to the readiness query right after its shutter was acknowledged. Set only by the
    // camera agent's acquisition (WpdProductStillAcquisition::Finish); it only words the result, it decides no hold.
    bool out_of_focus_after_shutter{};
};
// Why a body's read-only preflight stopped (#430). The first seven kinds are the camera's own
// state (a notice it still held, a capture setting, readiness, focus): the camera answered and
// the session closed. The last four are not: identity, transport, Close and the deadline or a
// stop request say nothing certain about the body.
// LiveViewOff (#426) stands after them only so that no value moved; it is the camera's own state too: the check of a capture on a Live
// session that stays open found the body's Live View off. LiveViewOn is its opposite, for today's capture, which needs Live View off.
enum class StillPreflightKind {None,Event,LiveViewOn,Quality,Size,RecordingMedia,NotSettled,NotReady,OutOfFocus,Identity,Transport,Close,DeadlineStop,LiveViewOff};
inline bool StillPreflightIsBodyState(StillPreflightKind kind){
    switch(kind){
    case StillPreflightKind::Event:case StillPreflightKind::LiveViewOn:case StillPreflightKind::Quality:case StillPreflightKind::Size:
    case StillPreflightKind::RecordingMedia:case StillPreflightKind::NotSettled:
    case StillPreflightKind::NotReady:case StillPreflightKind::OutOfFocus:case StillPreflightKind::LiveViewOff:return true;
    default:return false;
    }
}
inline const char* StillPreflightKindText(StillPreflightKind kind){
    switch(kind){
    case StillPreflightKind::Event:return "event";
    case StillPreflightKind::LiveViewOn:return "live_view_on";
    case StillPreflightKind::Quality:return "quality";
    case StillPreflightKind::Size:return "size";
    case StillPreflightKind::RecordingMedia:return "recording_media";
    case StillPreflightKind::NotSettled:return "not_settled";
    case StillPreflightKind::NotReady:return "not_ready";
    case StillPreflightKind::OutOfFocus:return "out_of_focus";
    case StillPreflightKind::Identity:return "identity";
    case StillPreflightKind::Transport:return "transport";
    case StillPreflightKind::Close:return "close";
    case StillPreflightKind::DeadlineStop:return "deadline_stop";
    case StillPreflightKind::LiveViewOff:return "live_view_off";
    default:return "none";
    }
}
struct VerifiedStillPreflight {
    bool ready{},closed{};std::string error;bool out_of_focus{};
    // Why it stopped, and the notice code when an event stopped it. Set only on a refusal.
    StillPreflightKind kind{};std::optional<std::uint16_t> event_code;
    CaptureHoldSignals holds{.notification_read_complete=true};
};
struct VerifiedStillPair {
    std::array<VerifiedStillOriginal,2> originals;bool complete{};std::string error;bool out_of_focus{},preflight_complete{};
    // What each body's preflight said (#430), for the bodies that were checked. Used only when
    // the preflight stopped the transaction; `preflight_checked[i]` false means body i was not
    // opened for it.
    std::array<VerifiedStillPreflight,2> preflight;
    std::array<bool,2> preflight_checked{};
    // Set only by CaptureStillOneShutterOnce (#458): the other body's preflight refused for a state of that body alone, which does
    // not stop the one-camera capture (StillOneCameraOtherMayStay). Its `preflight[i]` still holds what the preflight read.
    std::array<bool,2> preflight_tolerated{};
    // Why a body's recheck right before the exposure refused (#458), for the body whose `recheck_refused` is set: its `kind` and
    // `event_code` only. Set only by the camera agent's transaction; the development preview's pairs keep it empty.
    std::array<VerifiedStillPreflight,2> recheck;
    std::array<bool,2> recheck_refused{};
    // Whether each body's shutter command was handed to the transport. Both false
    // means nothing was exposed.
    std::array<bool,2> shutter_dispatched{};
    // Dispatch of B minus dispatch of A, whole milliseconds. Set only when both
    // shutters were dispatched (#389).
    std::optional<long long> shutter_gap_ms;
    bool published{};
    std::array<CaptureHoldSignals,2> holds;
    // Set by the camera agent's transaction when a session it opened was not confirmed closed. Nothing else sets it, so the development
    // preview's pairs keep it false.
    bool session_close_unconfirmed{};
};
// A body opened for exposure whose capture state was rechecked. `ready` false
// means no shutter may be sent to either body.
struct StillPairPrepared {bool ready{};std::string error;bool out_of_focus{};};
// NotSent: the command never reached the transport. Sent: acknowledged. Uncertain:
// dispatched but the acknowledgement failed, so an exposure may exist.
enum class StillShutterState {NotSent,Sent,Uncertain};
struct StillShutterOutcome {
    StillShutterState state{StillShutterState::NotSent};
    std::chrono::steady_clock::time_point dispatched_at{};
    std::string error;bool out_of_focus{};
};
// The steps of one dual-body capture transaction (#389). Index 0 is CAM-A and 1
// is CAM-B, bound by the caller to registered aliases.
struct StillPairSteps {
    // Open the body, read-only preflight, Close (#345). No exposure.
    std::function<VerifiedStillPreflight(int,std::chrono::steady_clock::time_point)> preflight;
    // Open the body again for exposure and recheck its capture state. The session
    // stays open until `close`. Must tolerate being closed after a partial open.
    std::function<StillPairPrepared(int,std::chrono::steady_clock::time_point)> prepare;
    // Send the one shutter. Must not wait for the image.
    std::function<StillShutterOutcome(int)> shutter;
    // Import and persist the image of a body whose shutter was acknowledged.
    std::function<VerifiedStillOriginal(int)> collect;
    // After an uncertain shutter: retain an attributable candidate as a private
    // partial only. Never promote it to an original and never resend.
    std::function<void(int)> rescue;
    // Close the session opened by `prepare` and fold the close and deadline
    // result into the original. Called once for every body that was prepared.
    std::function<void(int,VerifiedStillOriginal&)> close;
    std::function<void(const std::string&)> log;
    // Optional (#466). Whether anything that can change what body `i` reports (the read of its notices, the shutter, the read of an image)
    // was handed to its transport since the transaction began. Asked only when a step threw: a body to which nothing was handed has nothing
    // unread, so its notices count as read. Unset (the development preview): unknown, and a step that threw leaves them unread, as before.
    std::function<bool(int)> consequential_command_sent;
};
// One transaction under one deadline:
//   preflight+Close A, preflight+Close B          (no exposure; a refusal stops both. B is still
//                                                  checked after a camera-state refusal of A: #430)
//   open A, open B and recheck each               (still no exposure)
//   shutter A, shutter B                          (nothing slow between them)
//   import+save A, import+save B, close both
// B is exposed only after A's shutter was acknowledged. Once B has been exposed
// its image is imported even if A's import failed: that is one attempt at an
// existing exposure, not a retry, and the pair still fails. No shutter is ever
// resent, no old or other image is substituted, and nothing starts after the
// deadline. A stop request prevents a shutter that has not been dispatched; the
// import of a dispatched one is the lane's own admission and continues.
inline VerifiedStillPair CaptureStillPairShutterFirstOnce(const StillPairSteps& steps,const std::function<bool()>& admission,
    std::chrono::steady_clock::time_point deadline){
    using Clock=std::chrono::steady_clock;
    VerifiedStillPair result;
    const auto name=[](int i){return i==0?"CAM-A":"CAM-B";};
    const auto may_start=[&]{return admission() && Clock::now()<deadline;};
    const auto log=[&](const std::string& line){if(steps.log)steps.log(line);};
    const auto finished=[&]{
        result.published=result.originals[0].published && result.originals[1].published;
        for(int i=0;i<2;++i){
            const auto& preflight=result.preflight[i].holds;
            const auto& original=result.originals[i];
            const auto& capture=original.holds;
            auto& facts=result.holds[i];
            facts.alias=name(i);
            facts.shutter_not_sent=!result.shutter_dispatched[i];
            facts.original_published_and_verified=original.published;
            facts.notification_read_complete=preflight.notification_read_complete &&
                capture.notification_read_complete;
            facts.authorized_import_incomplete=capture.authorized_import_incomplete && !original.published;
            facts.shutter_uncertain=facts.shutter_uncertain || capture.shutter_uncertain;
            facts.object_after_failure=capture.object_after_failure;
            facts.additional_unattributed_object=capture.additional_unattributed_object;
            facts.object_at_preflight=preflight.object_at_preflight || capture.object_at_preflight;
            facts.card_image=preflight.card_image || capture.card_image;
            // #466: what the preflight reads of this run saw beside an image or a card notice (the check, and the recheck of the capture).
            facts.completion_notice_at_preflight=preflight.completion_notice_at_preflight || capture.completion_notice_at_preflight;
            facts.unclassified_notice_code=preflight.unclassified_notice_code ? preflight.unclassified_notice_code : capture.unclassified_notice_code;
            // #466: the capture core's own statement that the acknowledged shutter made no photograph, only for a body that was exposed
            // and whose original was not published.
            facts.no_photograph=result.shutter_dispatched[i] && !original.published ? capture.no_photograph : CaptureNoPhotograph::none;
        }
        return std::move(result);
    };
    // #430: when A's preflight stops for the camera's own state and A's Close is confirmed, B is
    // checked and closed too, so one press reads what both bodies still hold. No exposure either
    // way. Anything else about A (identity, transport, Close, deadline, stop) leaves B unopened.
    std::string refusals;
    for(int i=0;i<2;++i){
        if(!may_start()){
            if(refusals.empty()){result.error="pair preflight deadline/admission";return finished();}
            break;
        }
        VerifiedStillPreflight status;
        try{status=steps.preflight(i,deadline);}
        catch(const std::exception& error){
            status=VerifiedStillPreflight{};status.error=error.what();status.kind=StillPreflightKind::Transport;
            status.holds.notification_read_complete=steps.consequential_command_sent && !steps.consequential_command_sent(i);
            if(refusals.empty()){result.preflight[i]=status;result.error=error.what();return finished();}
        }
        result.preflight[i]=status;result.preflight_checked[i]=true;
        if(!status.ready || !status.closed){
            result.out_of_focus=result.out_of_focus || status.out_of_focus;
            refusals+=std::string(refusals.empty()?"":"; ")+name(i)+" preflight: "+(status.error.empty()?"readiness/close unconfirmed":status.error);
            if(i==0 && !(status.closed && StillPreflightIsBodyState(status.kind)))break;
        }
    }
    if(!refusals.empty()){
        const auto token=[&](int i)->std::string{return !result.preflight_checked[i]?"not_checked":(result.preflight[i].ready && result.preflight[i].closed)?"ready":"refused";};
        const auto code=[&](int i)->std::string{
            if(!result.preflight[i].event_code)return "none";
            char text[8]{};std::snprintf(text,sizeof text,"0x%04x",static_cast<unsigned>(*result.preflight[i].event_code));return text;
        };
        log("pair_preflight_result a="+token(0)+" b="+token(1)+" a_kind="+StillPreflightKindText(result.preflight[0].kind)+" b_kind="+StillPreflightKindText(result.preflight[1].kind)+
            " a_code="+code(0)+" b_code="+code(1)+" shutter_commands=0");
        result.error=refusals;return finished();
    }
    result.preflight_complete=true;
    std::array<bool,2> opened{};
    const auto close_all=[&]{
        for(int i=0;i<2;++i){
            if(!opened[i])continue;
            auto& original=result.originals[i];
            try{steps.close(i,original);}
            catch(const std::exception& error){
                original.success=false;original.closed=false;
                original.error+=std::string(original.error.empty()?"":"; ")+"session close failed: "+error.what();
            }
        }
    };
    for(int i=0;i<2;++i){
        if(!may_start()){result.error="pair shutter deadline/admission";close_all();return finished();}
        opened[i]=true;
        StillPairPrepared prepared;
        try{prepared=steps.prepare(i,deadline);}catch(const std::exception& error){prepared.ready=false;prepared.error=error.what();}
        if(!prepared.ready){
            result.out_of_focus=prepared.out_of_focus;
            result.error=std::string(name(i))+" exposure preflight: "+(prepared.error.empty()?"not ready":prepared.error);
            close_all();return finished();
        }
    }
    if(!may_start()){result.error="pair shutter deadline/admission";close_all();return finished();}
    const auto send=[&](int i){
        StillShutterOutcome outcome;
        try{outcome=steps.shutter(i);}
        catch(const std::exception& error){outcome.state=StillShutterState::Uncertain;outcome.error=error.what();}
        result.shutter_dispatched[i]=outcome.state!=StillShutterState::NotSent;
        result.holds[i].shutter_uncertain=outcome.state==StillShutterState::Uncertain;
        return outcome;
    };
    std::array<StillShutterOutcome,2> shutters;
    shutters[0]=send(0);
    if(shutters[0].state==StillShutterState::Sent){
        if(may_start())shutters[1]=send(1);
        else shutters[1].error="CAM-B shutter not sent: pair deadline/admission";
    }else shutters[1].error="CAM-B shutter not sent: CAM-A shutter did not complete";
    // A callback that threw has no dispatch time: the gap is then unknown, not zero.
    const bool timed=shutters[0].dispatched_at!=Clock::time_point{} && shutters[1].dispatched_at!=Clock::time_point{};
    if(result.shutter_dispatched[0] && result.shutter_dispatched[1] && timed){
        result.shutter_gap_ms=std::chrono::duration_cast<std::chrono::milliseconds>(shutters[1].dispatched_at-shutters[0].dispatched_at).count();
        log("pair_shutters shutter_gap_ms="+std::to_string(*result.shutter_gap_ms));
    }else log(std::string("pair_shutters shutter_gap_ms=none a_dispatched=")+(result.shutter_dispatched[0]?"1":"0")+" b_dispatched="+(result.shutter_dispatched[1]?"1":"0"));
    for(int i=0;i<2;++i){
        auto& original=result.originals[i];
        if(shutters[i].state==StillShutterState::Sent){
            try{original=steps.collect(i);}
            catch(const std::exception& error){original=VerifiedStillOriginal{};original.error=error.what();original.holds.notification_read_complete=false;}
        }else{
            if(shutters[i].state==StillShutterState::Uncertain){try{steps.rescue(i);}catch(...){}}
            original.error=shutters[i].error.empty()?std::string(name(i))+" shutter not completed":shutters[i].error;
        }
        original.out_of_focus=original.out_of_focus || shutters[i].out_of_focus;
    }
    close_all();
    for(int i=0;i<2;++i){
        const auto& original=result.originals[i];
        if(!original.success || !original.closed || original.path.empty() || !original.bytes || original.sha256.size()!=64 ||
            original.sha256.find_first_not_of("0123456789abcdef")!=std::string::npos){
            result.out_of_focus=original.out_of_focus;
            result.error=original.error.empty()?"pair original not fully verified and closed":original.error;return finished();
        }
    }
    if(!admission() || Clock::now()>=deadline){result.error="pair completed after deadline/admission";return finished();}
    result.complete=true;return finished();
}
// The saved original is whole: imported, hashed and closed.
[[nodiscard]] inline bool StillOriginalVerifiedAndClosed(const VerifiedStillOriginal& original){
    return original.success && original.closed && !original.path.empty() && original.bytes && original.sha256.size()==64 &&
        original.sha256.find_first_not_of("0123456789abcdef")==std::string::npos;
}
// Whether a one-camera capture may go on although the other (not exposed) body's preflight refused (#458). Only a state of that body
// alone qualifies (not ready, out of focus, live view on or off, quality, size, recording media), and only when its session was confirmed
// closed, its notices were read to the end, and it reported no object at the preflight and no image on the card. Notices, an unsettled
// body, identity, transport, Close, the deadline and a stop request still stop the capture.
[[nodiscard]] inline bool StillOneCameraOtherMayStay(const VerifiedStillPreflight& status){
    if(status.ready || !status.closed || !status.holds.notification_read_complete || status.holds.object_at_preflight || status.holds.card_image)return false;
    switch(status.kind){
    case StillPreflightKind::NotReady:case StillPreflightKind::OutOfFocus:case StillPreflightKind::LiveViewOn:
    case StillPreflightKind::LiveViewOff:
    case StillPreflightKind::Quality:case StillPreflightKind::Size:case StillPreflightKind::RecordingMedia:return true;
    default:return false;
    }
}
// Both registered bodies present: what CaptureStillOneShutterOnce assumes when it is not told which bodies were found (#460).
inline constexpr std::array<bool,2> kStillBothPresent={true,true};
// One transaction for one body (the one-camera capture, #351): `target` is 0 for CAM-A or 1 for CAM-B. It runs the same steps in the
// same order as CaptureStillPairShutterFirstOnce, with one difference: only the target is exposed.
//   preflight+Close A, preflight+Close B          (both bodies are read whichever is the target; a refusal of the target, or of the
//                                                  other body for anything StillOneCameraOtherMayStay does not accept, stops both,
//                                                  and B is still checked after a camera-state refusal of A: #430, #458)
//   open the target and recheck it                (still no exposure; the other body is not opened again)
//   shutter target                                (once)
//   import+save target, close it
// The other body gets its read-only preflight and nothing else: no prepare, shutter, collect, rescue or close is called for it, its
// hold facts say `shutter_not_sent` and carry what its preflight read, and its original stays empty. No shutter is ever resent, no old or
// other image is substituted, and nothing starts after the deadline. A stop request prevents a shutter that has not been dispatched; the
// import of a dispatched one continues.
// Reading the result: `complete` and `published` say a PAIR (both originals verified, closed and published) and are always false here, so
// a reader written for the pair never takes this result for one. The target is read from `originals[target]` and `holds[target]`
// (`original_published_and_verified`), or with StillOneShutterTargetCaptured for "the target was exposed, imported and closed". The other
// body's `originals[other]` stays empty (`closed` false too: it was never opened) and its `holds[other]` carry what its preflight read;
// whether its preflight closed is `preflight[other].closed`. `shutter_dispatched` holds the target only; `shutter_gap_ms` stays empty.
// `steps.shutter` is called at most once, with the target, and that call is always the first and only shutter of the transaction.
// `error` is empty exactly when the target was captured. An invalid target calls no step.
// `present` says which registered bodies were found when Live View started (#460); a caller that does not pass it means both. A body that is
// not present and is not the target is not opened at all: its preflight is not called, its `preflight_checked` stays false, and its hold facts
// say what a body that was never opened says (`shutter_not_sent`, notices read to the end, no object and no card image). A target that is not
// present ends the transaction before any step is called. When both are present the calls are the ones of a transaction without `present`, in
// the same order. "Not present" is never inferred here from a body that could not be opened: that stays a failure of the preflight.
inline VerifiedStillPair CaptureStillOneShutterOnce(const StillPairSteps& steps,int target,const std::function<bool()>& admission,
    std::chrono::steady_clock::time_point deadline,const std::array<bool,2>& present=kStillBothPresent){
    using Clock=std::chrono::steady_clock;
    VerifiedStillPair result;
    const auto name=[](int i){return i==0?"CAM-A":"CAM-B";};
    const auto may_start=[&]{return admission() && Clock::now()<deadline;};
    const auto log=[&](const std::string& line){if(steps.log)steps.log(line);};
    const auto finished=[&]{
        for(int i=0;i<2;++i){
            const auto& preflight=result.preflight[i].holds;
            const auto& original=result.originals[i];
            const auto& capture=original.holds;
            auto& facts=result.holds[i];
            facts.alias=name(i);
            facts.shutter_not_sent=!result.shutter_dispatched[i];
            facts.original_published_and_verified=original.published;
            facts.notification_read_complete=preflight.notification_read_complete &&
                capture.notification_read_complete;
            facts.authorized_import_incomplete=capture.authorized_import_incomplete && !original.published;
            facts.shutter_uncertain=facts.shutter_uncertain || capture.shutter_uncertain;
            facts.object_after_failure=capture.object_after_failure;
            facts.additional_unattributed_object=capture.additional_unattributed_object;
            facts.object_at_preflight=preflight.object_at_preflight || capture.object_at_preflight;
            facts.card_image=preflight.card_image || capture.card_image;
            // #466: what the preflight reads of this run saw beside an image or a card notice (the check, and the recheck of the capture).
            facts.completion_notice_at_preflight=preflight.completion_notice_at_preflight || capture.completion_notice_at_preflight;
            facts.unclassified_notice_code=preflight.unclassified_notice_code ? preflight.unclassified_notice_code : capture.unclassified_notice_code;
            // #466: the capture core's own statement that the acknowledged shutter made no photograph, only for a body that was exposed
            // and whose original was not published.
            facts.no_photograph=result.shutter_dispatched[i] && !original.published ? capture.no_photograph : CaptureNoPhotograph::none;
        }
        return std::move(result);
    };
    if(target!=0 && target!=1){result.error="one-camera target is not a registered body";return finished();}
    if(!present[static_cast<std::size_t>(target)]){result.error="one-camera target is not present";return finished();}
    // The preflight of both bodies: the same reading and the same log line as the pair's (#430). The other body's preflight is
    // called whenever that body is present; only a refusal that StillOneCameraOtherMayStay accepts is set aside (#458). A body that
    // is not present and is not the target is skipped whole (#460).
    std::string refusals;
    for(int i=0;i<2;++i){
        if(!present[static_cast<std::size_t>(i)] && i!=target){
            log(std::string("one_camera_other_absent body=")+name(i));
            continue;
        }
        if(!may_start()){
            if(refusals.empty()){result.error="one-camera preflight deadline/admission";return finished();}
            break;
        }
        VerifiedStillPreflight status;
        try{status=steps.preflight(i,deadline);}
        catch(const std::exception& error){
            status=VerifiedStillPreflight{};status.error=error.what();status.kind=StillPreflightKind::Transport;
            status.holds.notification_read_complete=steps.consequential_command_sent && !steps.consequential_command_sent(i);
            if(refusals.empty()){result.preflight[i]=status;result.error=error.what();return finished();}
        }
        result.preflight[i]=status;result.preflight_checked[i]=true;
        if(i!=target && StillOneCameraOtherMayStay(status)){
            result.preflight_tolerated[i]=true;
            log(std::string("one_camera_other_tolerated body=")+name(i)+" kind="+StillPreflightKindText(status.kind));
            continue;
        }
        if(!status.ready || !status.closed){
            result.out_of_focus=result.out_of_focus || status.out_of_focus;
            refusals+=std::string(refusals.empty()?"":"; ")+name(i)+" preflight: "+(status.error.empty()?"readiness/close unconfirmed":status.error);
            if(i==0 && !(status.closed && StillPreflightIsBodyState(status.kind)))break;
        }
    }
    if(!refusals.empty()){
        const auto token=[&](int i)->std::string{return !result.preflight_checked[i]?"not_checked":(result.preflight[i].ready && result.preflight[i].closed)?"ready":"refused";};
        const auto code=[&](int i)->std::string{
            if(!result.preflight[i].event_code)return "none";
            char text[8]{};std::snprintf(text,sizeof text,"0x%04x",static_cast<unsigned>(*result.preflight[i].event_code));return text;
        };
        log("pair_preflight_result a="+token(0)+" b="+token(1)+" a_kind="+StillPreflightKindText(result.preflight[0].kind)+" b_kind="+StillPreflightKindText(result.preflight[1].kind)+
            " a_code="+code(0)+" b_code="+code(1)+" shutter_commands=0");
        result.error=refusals;return finished();
    }
    result.preflight_complete=true;
    bool opened=false;
    const auto close_target=[&]{
        if(!opened)return;
        auto& original=result.originals[target];
        try{steps.close(target,original);}
        catch(const std::exception& error){
            original.success=false;original.closed=false;
            original.error+=std::string(original.error.empty()?"":"; ")+"session close failed: "+error.what();
        }
    };
    if(!may_start()){result.error="one-camera shutter deadline/admission";return finished();}
    opened=true;
    StillPairPrepared prepared;
    try{prepared=steps.prepare(target,deadline);}catch(const std::exception& error){prepared.ready=false;prepared.error=error.what();}
    if(!prepared.ready){
        result.out_of_focus=prepared.out_of_focus;
        result.error=std::string(name(target))+" exposure preflight: "+(prepared.error.empty()?"not ready":prepared.error);
        close_target();return finished();
    }
    if(!may_start()){result.error="one-camera shutter deadline/admission";close_target();return finished();}
    StillShutterOutcome shutter;
    try{shutter=steps.shutter(target);}
    catch(const std::exception& error){shutter.state=StillShutterState::Uncertain;shutter.error=error.what();}
    result.shutter_dispatched[target]=shutter.state!=StillShutterState::NotSent;
    result.holds[target].shutter_uncertain=shutter.state==StillShutterState::Uncertain;
    log(std::string("one_shutter target=")+name(target)+" dispatched="+(result.shutter_dispatched[target]?"1":"0"));
    auto& original=result.originals[target];
    if(shutter.state==StillShutterState::Sent){
        try{original=steps.collect(target);}
        catch(const std::exception& error){original=VerifiedStillOriginal{};original.error=error.what();original.holds.notification_read_complete=false;}
    }else{
        if(shutter.state==StillShutterState::Uncertain){try{steps.rescue(target);}catch(...){}}
        original.error=shutter.error.empty()?std::string(name(target))+" shutter not completed":shutter.error;
    }
    original.out_of_focus=original.out_of_focus || shutter.out_of_focus;
    close_target();
    if(!StillOriginalVerifiedAndClosed(original)){
        result.out_of_focus=original.out_of_focus;
        result.error=original.error.empty()?"one-camera original not fully verified and closed":original.error;return finished();
    }
    if(!admission() || Clock::now()>=deadline){result.error="one-camera completed after deadline/admission";return finished();}
    // The target is captured; `complete` and `published` stay false because they say a pair (see the contract above).
    return finished();
}
// Whether the result of CaptureStillOneShutterOnce says the target was exposed, imported and closed in time: no error, and the target's
// original verified and closed. It is the one-camera reading of what `complete` is for the pair. It does not say the original was
// published: that is `originals[target].published` (and `holds[target].original_published_and_verified`).
[[nodiscard]] inline bool StillOneShutterTargetCaptured(const VerifiedStillPair& result,int target){
    return (target==0 || target==1) && result.error.empty() && StillOriginalVerifiedAndClosed(result.originals[target]);
}
}
