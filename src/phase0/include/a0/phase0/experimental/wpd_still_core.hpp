#pragma once

// Windowless still preflight, event attribution and acquisition. The caller supplies the channel.
#include "a0/phase0/experimental/capture_hold_signals.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <exception>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {
enum class WpdStillOperation { Ready, LiveStatus, ImageQuality, ImageSize, RecordingMedia, Events, CaptureNoAf, ObjectInfo, Object };
inline bool ValidStillHandle(DWORD handle){return handle!=0 && handle!=0xffffffff;}
inline std::uint32_t StillLittleEndian(std::span<const unsigned char> data,size_t offset,size_t size){
    if(size==0 || size>4 || offset>data.size() || size>data.size()-offset)throw std::runtime_error("truncated still metadata");
    std::uint32_t value{};for(size_t i=0;i<size;++i)value|=static_cast<std::uint32_t>(data[offset+i])<<(8*i);return value;
}
struct WpdStillEvent {std::uint16_t code{};DWORD parameter{};};
inline std::vector<WpdStillEvent> ParseWpdStillEvents(std::span<const unsigned char> data){
    const auto count=StillLittleEndian(data,0,2);
    if(count>1024 || data.size()!=2+6*static_cast<size_t>(count))throw std::runtime_error("invalid Nikon event payload");
    std::vector<WpdStillEvent> result;result.reserve(count);
    for(size_t i=0;i<count;++i)result.push_back({static_cast<std::uint16_t>(StillLittleEndian(data,2+6*i,2)),StillLittleEndian(data,4+6*i,4)});
    return result;
}
// A rejected event names its code and whether the shutter had been sent, so a
// completion left over from an earlier capture (read by the next preflight) is
// distinguishable from a second completion inside one capture (#381).
inline std::string WpdStillEventCodeText(std::uint16_t code){char text[8]{};std::snprintf(text,sizeof text,"0x%04x",static_cast<unsigned>(code));return text;}
class WpdStillEventRejected final:public std::runtime_error {
public:
    WpdStillEventRejected(const std::string& reason,std::uint16_t code,bool after_shutter):
        std::runtime_error(reason+" code="+WpdStillEventCodeText(code)+" phase="+(after_shutter?"after_shutter":"before_shutter")),
        code_(code),after_shutter_(after_shutter){}
    std::uint16_t Code()const{return code_;}
    bool AfterShutter()const{return after_shutter_;}
private:
    std::uint16_t code_{};bool after_shutter_{};
};
// How many notices of each code one session has read (#430). Only the code is kept: the
// parameter (an object handle or storage ID) is never counted, stored or logged.
class WpdStillEventCounts final {
public:
    void Add(std::span<const WpdStillEvent> events){for(const auto& event:events)++counts_[event.code];}
    bool Empty()const{return counts_.empty();}
    // The counts by code, in ascending code order.
    const std::map<std::uint16_t,unsigned>& Counts()const{return counts_;}
    // "0x4006:1,0xc102:1" in ascending code order, or "none".
    std::string Describe()const{
        if(counts_.empty())return "none";
        std::string text;
        for(const auto& [code,count]:counts_)text+=std::string(text.empty()?"":",")+WpdStillEventCodeText(code)+":"+std::to_string(count);
        return text;
    }
private:
    std::map<std::uint16_t,unsigned> counts_;
};
// What a preflight read from the camera, filled as it goes so that a preflight that stops on its
// first rejected notice still shows every notice of that read and of the reads before it.
struct WpdStillPreflightRecord {
    unsigned polls{};WpdStillEventCounts codes;bool refresh{};
    std::vector<unsigned char> recording_media;
    CaptureHoldSignals holds{.notification_read_complete=true};
    // #426: a readiness query of this preflight was answered "out of focus" (0xA002) and taken as "not busy". That happens only on a channel
    // whose Live View is expected on, before any shutter (WpdStillFocusAnswerIsNotBusy). Kept for the log (`ready_a002=1`); no decision reads it.
    bool focus_answer_tolerated{};
};
// LiveViewOn: Live View was on where the capture needs it off (today's capture, which closes Live first). LiveViewOff (#426, added last so
// that no value moved): Live View was off where the capture needs it on (a capture on a session whose Live View stays on).
enum class WpdStillStateRefusal {LiveViewOn,Quality,Size,RecordingMedia,NotSettled,NotReady,LiveViewOff};
// A preflight refusal that is the camera's own answer (capture setting, readiness, an unsettled
// state), as opposed to a transport failure or an expired deadline. The text is the one the
// untyped exception carried before.
class WpdStillStateRefused final:public std::runtime_error {
public:
    WpdStillStateRefused(WpdStillStateRefusal reason,const char* text):std::runtime_error(text),reason_(reason){}
    WpdStillStateRefusal Reason()const{return reason_;}
private:
    WpdStillStateRefusal reason_;
};
class WpdStillEventLedger final {
public:
    void Observe(std::span<const WpdStillEvent> events,bool after_shutter){
        for(const auto& event:events){
            auto reject=[&](const char* reason){throw WpdStillEventRejected(reason,event.code,after_shutter);};
            if(event.code==0x4006 || event.code==0xc104)continue; // property/obsolete event, no image ownership.
            if(event.code==0x4004 || event.code==0x4008 || event.code==0xc10c){
                // StoreAdded invalidates preflight; its parameter is not an
                // image handle. After shutter, any such change is terminal.
                if(after_shutter)reject("camera storage/metadata/live state changed during capture");
                refresh_required_=true;continue; // Never grants image ownership.
            }
            if(event.code==0xc101){
                if(!after_shutter)reject("pending SDRAM object");
                if(handle_)reject("ambiguous SDRAM object");
                if(!ValidStillHandle(event.parameter))reject("invalid SDRAM object handle");
                handle_=event.parameter;
            }else if(event.code==0xc102 || event.code==0x400d){
                // Before shutter it belongs to an earlier capture; after shutter
                // a second one is a duplicate. Both stay terminal.
                if(!after_shutter)reject("pending capture completion");
                if(completed_)reject("duplicate capture completion");
                completed_=true;completion_code_=event.code;
            }else if(event.code==0x4002)reject("unexpected card image event");
            else reject("unclassified capture event");
        }
    }
    std::optional<DWORD> Handle()const{return handle_;}
    bool Completed()const{return completed_;}
    std::uint16_t CompletionCode()const{return completion_code_;}
    bool ProfileRefreshRequired()const{return refresh_required_;}
private:
    std::optional<DWORD> handle_;bool completed_{},refresh_required_{};std::uint16_t completion_code_{};
};
// #466: the closed list of notice codes that are known to say no photograph exists: a completion left over from an earlier capture
// (0xC102, 0x400D) and the codes that the ledger above already treats as updates or as ignored (0x4006, 0xC104, and the storage, metadata
// and live-state changes 0x4004, 0x4008, 0xC10C). Keep it in step with WpdStillEventLedger::Observe. A code that is not on it (an unclassified
// one, an image notice 0xC101, a card notice 0x4002) is never taken to say that nothing was photographed.
inline bool WpdStillNoticeSaysNoPhotograph(std::uint16_t code){
    switch(code){
    case 0xc102:case 0x400d:case 0x4006:case 0xc104:case 0x4004:case 0x4008:case 0xc10c:return true;
    default:return false;
    }
}
struct WpdStillObjectInfo {std::uint32_t bytes{},width{},height{};};
inline WpdStillObjectInfo ParseWpdStillObjectInfo(std::span<const unsigned char> data){
    if(data.size()<52 || data.size()>4096 || StillLittleEndian(data,4,2)!=0x3801)throw std::runtime_error("still object is not JPEG metadata");
    WpdStillObjectInfo result{StillLittleEndian(data,8,4),StillLittleEndian(data,26,4),StillLittleEndian(data,30,4)};
    if(result.bytes==0 || result.bytes>WpdStillImageMaxPayloadBytes || result.width!=7360 || result.height!=4912)throw std::runtime_error("still object violates FX JPEG Fine L profile");
    return result;
}
inline std::wstring ParseWpdStillString(std::span<const unsigned char> data){
    if(data.empty() || data[0]==0 || data.size()!=1+2*static_cast<size_t>(data[0]) || data[data.size()-1]!=0 || data[data.size()-2]!=0)throw std::runtime_error("invalid PTP string");
    std::wstring value;for(size_t i=0;i+1<data[0];++i){auto c=StillLittleEndian(data,1+2*i,2);if(!c || c>127)throw std::runtime_error("non-ASCII image dimensions");value.push_back(static_cast<wchar_t>(c));}return value;
}
struct WpdStillPayload {std::vector<unsigned char> jpeg;WpdStillObjectInfo info;bool complete_event{};};
// #381: the completion event (0xC102/0x400D) can reach the camera's queue after
// the image has been read. A leftover is read by the next capture's preflight
// and stops it as "pending capture completion". Before closing, the capture
// therefore keeps polling the same session for it, inside the 180 s transaction
// deadline. This is observation, not a retry: nothing is resent and a missing
// completion does not fail an otherwise verified capture.
// Upper bound per camera. The SDRAM-object wait (15 s) already allows for a slow
// body; the completion follows the same exposure, so a third of that is ample
// and costs at most 2 x 5 s of the 180 s budget for a pair. No measured
// completion delay exists yet (an estimate): review it against `completion_wait_ms`
// from the field logs rather than treating 5 s as established.
inline constexpr std::chrono::milliseconds kWpdStillCompletionWaitMax{5000};
// Same cadence as the other event polls in this file (100 ms).
inline constexpr std::chrono::milliseconds kWpdStillCompletionPoll{100};
struct WpdStillCompletionWait {std::chrono::milliseconds max{kWpdStillCompletionWaitMax},poll{kWpdStillCompletionPoll};};
enum class WpdStillCompletionWaitResult {NotReached,AlreadySeen,Seen,TimedOut,Aborted};
inline const char* WpdStillCompletionWaitResultText(WpdStillCompletionWaitResult result){
    switch(result){
    case WpdStillCompletionWaitResult::AlreadySeen:return "already_seen";
    case WpdStillCompletionWaitResult::Seen:return "seen";
    case WpdStillCompletionWaitResult::TimedOut:return "timeout";
    case WpdStillCompletionWaitResult::Aborted:return "aborted";
    default:return "not_reached";
    }
}
// Filled on every exit of a capture, failures included, so each capture can log
// whether its completion event was read before the session closed. Completion is
// still not required for success (#381 observation).
// #430: a body whose shutter was dispatched but whose capture did not reach the completion
// observation (OutOfFocus, an import failure, an unconfirmed shutter) still polls its notices
// once, up to the same bound, before its session closes, so a completion notice it is about to
// emit is not left in the camera for the next press to find. Observation only: nothing is
// resent, no object is read or imported, and a missing completion changes no result.
// NotRun: the observation did not apply (no shutter dispatched, the completion already read, or
// the success path's own wait ran). Seen: the completion arrived. TimedOut: the bound passed.
// Aborted: the deadline, a stop or a cancel ended the wait first, with no further I/O.
// Rejected: the ledger refused a notice (a second image, a storage or state change, an unknown
// code). ReadFailed: a read failed while still admitted. ObjectEvent: an image notice (0xC101)
// was read; it is recorded and the observation stops.
enum class WpdStillFailureObservationResult {NotRun,Seen,TimedOut,Aborted,Rejected,ReadFailed,ObjectEvent};
inline const char* WpdStillFailureObservationResultText(WpdStillFailureObservationResult result){
    switch(result){
    case WpdStillFailureObservationResult::Seen:return "seen";
    case WpdStillFailureObservationResult::TimedOut:return "timeout";
    case WpdStillFailureObservationResult::Aborted:return "aborted";
    case WpdStillFailureObservationResult::Rejected:return "rejected";
    case WpdStillFailureObservationResult::ReadFailed:return "read_failed";
    case WpdStillFailureObservationResult::ObjectEvent:return "object_event";
    default:return "not_run";
    }
}
// The order of the members is part of the contract: `codes` (a map, the only member whose copy allocates) stays last. The run
// publishes this by member-wise copy assignment, which copies in declaration order, so when copying `codes` runs out of memory the
// result, the late-object flag and the refused code before it are already copied. A member declared after `codes` would not be.
struct WpdStillFailureObservation {
    WpdStillFailureObservationResult result{};long long waited_ms{},max_ms{};
    // A 0xC101 was read during the observation (the body may hold an image nothing retrieved).
    bool late_object_event{};
    // Code of the notice the ledger refused, 0 when none.
    std::uint16_t rejected_code{};
    WpdStillEventCounts codes;
};
// The line written after `completion_wait` when the observation ran (#430). Codes and counts only.
inline std::string DescribeWpdStillFailureObservation(const WpdStillFailureObservation& observation){
    return std::string("result=")+WpdStillFailureObservationResultText(observation.result)+
        " waited_ms="+std::to_string(observation.waited_ms)+" max_ms="+std::to_string(observation.max_ms)+
        " late_object_event="+(observation.late_object_event?"1":"0")+
        " rejected_code="+(observation.rejected_code?WpdStillEventCodeText(observation.rejected_code):std::string("none"))+
        " codes="+observation.codes.Describe();
}
// #466: what a readiness query that was refused said: the camera's MTP response (MtpRejected only), or that the exchange itself failed. The
// text of an exception and every identifier stay out of it. `None`: the query was not refused (or ended for the deadline or a stop).
enum class WpdStillReadyRefusalKind {None,MtpRejected,Transport};
struct WpdStillReadyRefusal {WpdStillReadyRefusalKind kind{};std::uint32_t mtp_response{};};
inline const char* WpdStillReadyRefusalKindText(WpdStillReadyRefusalKind kind){
    switch(kind){
    case WpdStillReadyRefusalKind::MtpRejected:return "rejected";
    case WpdStillReadyRefusalKind::Transport:return "transport";
    default:return "none";
    }
}
// #466: where Collect stopped. `Done` is the only value of a Collect that returned; any other value is the step that was running when it threw
// (`NotStarted`: it threw before it handed the transport anything). Observation only: nothing reads it to decide.
enum class WpdStillCollectStep {NotStarted,ReadyAfterShutter,ImageWait,Authorize,ReadyBeforeRead,ObjectInfo,ObjectRead,AfterRead,CompletionWait,GateEvents,Done};
inline const char* WpdStillCollectStepText(WpdStillCollectStep step){
    switch(step){
    case WpdStillCollectStep::ReadyAfterShutter:return "ready_after_shutter";
    case WpdStillCollectStep::ImageWait:return "image_wait";
    case WpdStillCollectStep::Authorize:return "authorize";
    case WpdStillCollectStep::ReadyBeforeRead:return "ready_before_read";
    case WpdStillCollectStep::ObjectInfo:return "object_info";
    case WpdStillCollectStep::ObjectRead:return "object_read";
    case WpdStillCollectStep::AfterRead:return "after_read";
    case WpdStillCollectStep::CompletionWait:return "completion_wait";
    case WpdStillCollectStep::GateEvents:return "gate_events";
    case WpdStillCollectStep::Done:return "done";
    default:return "not_started";
    }
}
struct WpdStillCaptureObservation {
    bool shutter_attempted{},complete_event{};std::uint16_t complete_event_code{};
    WpdStillCompletionWaitResult completion_wait{};long long completion_wait_ms{};
    WpdStillFailureObservation failure;
    CaptureHoldSignals holds{.notification_read_complete=true};
    // #466: Collect's own trail. The scalars are copied with the other scalars of the run; `collect_codes` (a map) is copied last, apart from
    // everything that a decision reads, so that running out of memory there loses only this member.
    WpdStillCollectStep collect_step{};
    // The camera's last refusal of a readiness query of Collect that ended it (the answer after the shutter or before the read).
    // #426: on a channel whose Live View is expected on, the answer "out of focus" is kept here as well although Collect went on, so a
    // Collect that returned (`collect_step` done) can carry it; `focus_answered_after_shutter` below says that this happened.
    WpdStillReadyRefusal ready_refusal;
    // Code of the notice that the ledger refused during Collect, 0 when none.
    std::uint16_t collect_rejected_code{};
    // #426: on a channel whose Live View is expected on, the body answered "out of focus" (0xA002) to a readiness query of Collect and
    // Collect went on (to the wait for the image, or to the read of the image). Always false on today's channel, where that answer ends
    // Collect at once and is told by `collect_step` and `ready_refusal` as before.
    bool focus_answered_after_shutter{};
    WpdStillEventCounts collect_codes;
};
// One line for the development window's log (#466): fixed words, codes and counts only. The agent writes its own, narrower form
// (wpd_camera_agent_v3_capture.hpp), whose shape the diagnostic file's check holds.
inline std::string DescribeWpdStillCollect(const WpdStillCaptureObservation& observation){
    return std::string("step=")+WpdStillCollectStepText(observation.collect_step)+
        " ready="+WpdStillReadyRefusalKindText(observation.ready_refusal.kind)+
        " mtp="+(observation.ready_refusal.kind==WpdStillReadyRefusalKind::MtpRejected?WpdStillEventCodeText(static_cast<std::uint16_t>(observation.ready_refusal.mtp_response)):std::string("none"))+
        " rejected_code="+(observation.collect_rejected_code?WpdStillEventCodeText(observation.collect_rejected_code):std::string("none"))+
        " codes="+observation.collect_codes.Describe();
}
// The line that field counting relies on (#381): keep the three keys and their
// format exactly. Wait details go to DescribeWpdStillCompletionWait instead.
inline std::string DescribeWpdStillCaptureObservation(const WpdStillCaptureObservation& observation){
    return std::string("shutter_attempted=")+(observation.shutter_attempted?"1":"0")+
        " complete_event="+(observation.complete_event?"1":"0")+
        " complete_event_code="+(observation.complete_event?WpdStillEventCodeText(observation.complete_event_code):std::string("none"));
}
// The log fields for the completion wait (#381), written after the
// capture_completion line: `result=timeout` is a completion that was not seen
// before the session closed; `aborted` means the deadline or a stop ended the
// wait first; `already_seen` means no wait was needed.
inline std::string DescribeWpdStillCompletionWait(const WpdStillCaptureObservation& observation,const WpdStillCompletionWait& wait={}){
    return std::string("result=")+WpdStillCompletionWaitResultText(observation.completion_wait)+
        " waited_ms="+std::to_string(observation.completion_wait_ms)+
        " max_ms="+std::to_string(wait.max.count());
}
class WpdStillOutOfFocus final:public std::runtime_error {
public:WpdStillOutOfFocus():std::runtime_error("camera reports OutOfFocus; no automatic AF or shutter retry"){}
};
template<class Channel>
inline void RecordGateHoldEvents(const Channel& channel,CaptureHoldSignals& facts){
    if constexpr(requires{channel.CardImageReported();channel.PreShutterObjectReported();channel.AdditionalObjectReported();}){
        facts.card_image=facts.card_image || channel.CardImageReported();
        facts.object_at_preflight=facts.object_at_preflight || channel.PreShutterObjectReported();
        facts.additional_unattributed_object=facts.additional_unattributed_object || channel.AdditionalObjectReported();
    }
}
// #426: whether this capture runs on a session whose Live View stays on (the camera agent's capture on a Live session it was lent). The core
// asks the channel; nothing is threaded through the steps. A channel that cannot say is today's channel: Live View is off for the capture.
template<class Channel>
inline bool WpdStillLiveExpectedOn(const Channel& channel){
    if constexpr(requires{channel.LiveViewExpectedOn();})return channel.LiveViewExpectedOn();
    else return false;
}
// #426: whether the answer "out of focus" (0xA002) to a readiness query only says that the body is not busy: Live View is expected on and
// this channel has handed no shutter to the transport. With Live View on the body reports its own focus judgement at any time, and before
// the exposure that says nothing about a photograph. After the shutter it is the body's answer about the exposure, as it always was.
// A channel that cannot say both things (today's channels) keeps today's rule: the answer is thrown as out of focus.
template<class Channel>
inline bool WpdStillFocusAnswerIsNotBusy(const Channel& channel){
    if constexpr(requires{channel.LiveViewExpectedOn();channel.CaptureAttempted();})
        return channel.LiveViewExpectedOn() && !channel.CaptureAttempted();
    else return false;
}
// `refusal` (#466), when given, is set only when the query is refused (out of focus, the busy answer that outlasted its 10 s, any other answer
// or failure): the camera's MTP response for a rejection, or a failed exchange. It changes nothing that is thrown or sent.
// #426: the answer "out of focus" is noted in `refusal` as before; when WpdStillFocusAnswerIsNotBusy says so the query then returns as ready
// instead of throwing, so a caller that sees the note after a return knows that the answer was tolerated. Never so on today's channel.
template<class Channel>
inline void WaitWpdStillReady(Channel& channel,const std::function<bool()>& may_continue,WpdStillReadyRefusal* refusal=nullptr){
    if(!may_continue)throw std::invalid_argument("missing still admission");
        auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        for(;;){if(!may_continue())throw std::runtime_error("still transaction deadline/stop");const auto r=channel.Ready();if(r.Ok())return;
            const bool rejected=r.error==WpdLiveViewResultError::MtpRejected;
            const auto note=[&]{if(refusal)*refusal={rejected?WpdStillReadyRefusalKind::MtpRejected:WpdStillReadyRefusalKind::Transport,rejected?static_cast<std::uint32_t>(r.mtp_response):0u};};
            if(rejected && r.mtp_response==0xa002){note();if(WpdStillFocusAnswerIsNotBusy(channel))return;throw WpdStillOutOfFocus();}
            const bool busy=rejected && r.mtp_response==0x2019;
            if(busy && std::chrono::steady_clock::now()>=until){note();throw WpdStillStateRefused(WpdStillStateRefusal::NotReady,"still camera not ready");}
            if(!busy){note();throw std::runtime_error("still camera not ready");}
            std::this_thread::sleep_for(std::chrono::milliseconds(50));}
}
// `record` (#430), when given, is filled as the reads happen: every notice code of every batch is
// counted before the ledger judges that batch, so a batch that stops the preflight is still shown
// whole. The judgement itself is unchanged and stops at the first rejected notice as before.
// #458: a refusal by the body's own state also reads the notices to their end before it is thrown (see
// `read_notices_before_refusing`), so that a refusal with no shutter does not leave the stream marked unread.
template<class Channel>
inline WpdStillEventLedger ReadWpdStillPreflight(Channel& channel,const std::function<bool()>& may_continue,WpdStillPreflightRecord* record=nullptr){
    if(!may_continue)throw std::invalid_argument("missing still preflight admission");
    auto active=[&]{if(!may_continue())throw std::runtime_error("still transaction deadline/stop");};
    // #426: the query is given a place for its note. A return with the focus answer noted means that the answer was taken as "not busy"
    // (only on a channel whose Live View is expected on); the record keeps that for the log. Nothing that is thrown or sent changes.
    auto ready=[&]{
        WpdStillReadyRefusal answer;
        WaitWpdStillReady(channel,may_continue,&answer);
        if(record && answer.kind==WpdStillReadyRefusalKind::MtpRejected && answer.mtp_response==0xa002)record->focus_answer_tolerated=true;
    };
    auto validate_profile=[&]{
    // #426: the one Live View state that this capture accepts is off (0) for today's capture and on (1) when the channel says that the
    // session's Live View stays on. Any other single byte is the body's own state and is refused with its kind.
    const bool live_expected=WpdStillLiveExpectedOn(channel);
    const char* const live_text=live_expected?"capture requires Live View on":"capture requires Live View off";
    auto live=channel.Read(WpdStillOperation::LiveStatus,16);
    if(live.size()!=1)throw std::runtime_error(live_text);
    if(live[0]!=(live_expected?1:0))throw WpdStillStateRefused(live_expected?WpdStillStateRefusal::LiveViewOff:WpdStillStateRefusal::LiveViewOn,live_text);
    auto quality=channel.Read(WpdStillOperation::ImageQuality,16);
    if(quality.size()!=1 && quality.size()!=2)throw std::runtime_error("capture requires JPEG Fine only; camera settings unchanged");
    if(StillLittleEndian(quality,0,quality.size())!=2)throw WpdStillStateRefused(WpdStillStateRefusal::Quality,"capture requires JPEG Fine only; camera settings unchanged");
    if(ParseWpdStillString(channel.Read(WpdStillOperation::ImageSize,128))!=L"7360x4912")throw WpdStillStateRefused(WpdStillStateRefusal::Size,"capture requires FX JPEG L; camera settings unchanged");
    };
    active();
    if(record)record->holds.notification_read_complete=false;
    auto poll=[&](WpdStillEventLedger& baseline){
        std::vector<WpdStillEvent> events;
        try{events=ParseWpdStillEvents(channel.Read(WpdStillOperation::Events,8192));}
        catch(...){if(record)RecordGateHoldEvents(channel,record->holds);throw;}
        if(record){
            ++record->polls;record->codes.Add(events);
            for(const auto& event:events){
                if(event.code==0xc101)record->holds.object_at_preflight=true;
                if(event.code==0x4002)record->holds.card_image=true;
            }
        }
        try{baseline.Observe(events,false);}
        catch(const WpdStillEventRejected&){
            // #466: the whole batch was read and counted above before the ledger judged it (the ledger stops at the notice it refuses, so
            // this is the batch that was read, not every notice the body still holds: the notices that come after it stay in the camera and
            // are judged by the next preflight). The read of the notices counts as finished only when every code of this batch is on the
            // closed list of codes known to say no photograph exists (WpdStillNoticeSaysNoPhotograph: a completion left over from an
            // earlier capture, or an update the ledger ignores). An image notice (0xC101), a card notice (0x4002) and any code that is not
            // on the list keep the mark false, as before; the first unclassified code is kept in `unclassified_notice_code` for the
            // diagnostics. A completion notice is also noted in `completion_notice_at_preflight`, which a body that earlier made a silent
            // failure is judged by (camera_hold.hpp QuietKeep).
            if(record){
                RecordGateHoldEvents(channel,record->holds);
                bool every_code_known=true;
                for(const auto& event:events){
                    if(event.code==0xc102 || event.code==0x400d)record->holds.completion_notice_at_preflight=true;
                    if(WpdStillNoticeSaysNoPhotograph(event.code))continue;
                    every_code_known=false;
                    if(event.code!=0xc101 && event.code!=0x4002 && !record->holds.unclassified_notice_code)
                        record->holds.unclassified_notice_code=event.code;
                }
                if(every_code_known && !record->holds.object_at_preflight && !record->holds.card_image)
                    record->holds.notification_read_complete=true;
            }
            throw;
        }
    };
    auto drain_preflight=[&](WpdStillEventLedger& baseline){
        active();poll(baseline);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));active();
        poll(baseline);
    };
    // A refusal by the body's own state (not ready, Live View on or off, a capture setting, focus, a state that
    // did not settle) is the camera's answer, not a failed read, and it is thrown before any shutter. The
    // notices are read to their end once first (the same two reads as the baseline, 0x90C7 only), so that
    // a refusal that sent no shutter does not leave the notification stream marked unread and the camera
    // held. The mark is set only when that read finishes and the ledger refused no notice in it; a failed
    // read, a deadline or stop, or a refused notice (an object or a card image is also recorded in
    // `holds`) leaves it false. Nothing thrown inside is let out: the caller gets the original refusal.
    auto read_notices_before_refusing=[&]()noexcept{
        try{
            WpdStillEventLedger drained;drain_preflight(drained);
            if(record)record->holds.notification_read_complete=true;
        }catch(...){}
    };
    auto check_state=[&]{
        try{ready();validate_profile();}
        catch(const WpdStillStateRefused&){read_notices_before_refusing();throw;}
        catch(const WpdStillOutOfFocus&){read_notices_before_refusing();throw;}
    };
    check_state();
    WpdStillEventLedger ledger;drain_preflight(ledger);
    if(ledger.ProfileRefreshRequired()){
        if(record)record->refresh=true;
        active();check_state();
        // One read-only refresh, then a new bounded baseline. Never loop until
        // a changing camera looks stable or carry an old object into capture.
        WpdStillEventLedger settled;drain_preflight(settled);
        if(settled.ProfileRefreshRequired()){
            read_notices_before_refusing();
            throw WpdStillStateRefused(WpdStillStateRefusal::NotSettled,"camera state did not settle after capture profile refresh");
        }
    }
    active();
    if(record)record->holds.notification_read_complete=true;
    auto media=channel.Read(WpdStillOperation::RecordingMedia,1);
    if(media.size()!=1 || media.front()!=1)
        throw WpdStillStateRefused(WpdStillStateRefusal::RecordingMedia,"capture requires SDRAM recording; camera settings unchanged");
    if(record)record->recording_media=std::move(media);
    active();return ledger;
}
// One camera's capture, split into the steps a pair transaction interleaves
// (#389): Preflight, Shutter, then Collect (or RetainUncertainShutterCandidate
// when the shutter acknowledgement failed). The ledger, object handle and
// observation belong to this run and its channel only, so an event read from one
// body is never credited to the other even if both report the same handle.
template<class Channel>
class WpdStillCaptureRunCore {
public:
    WpdStillCaptureRunCore(Channel& channel,std::function<bool()> may_continue,
        std::function<void(std::span<const unsigned char>)> partial_sink,
        WpdStillCaptureObservation* observation=nullptr,WpdStillCompletionWait wait={}):
        channel_(channel),may_continue_(std::move(may_continue)),partial_sink_(std::move(partial_sink)),observation_(observation),wait_(wait){
        if(!may_continue_ || !partial_sink_)throw std::invalid_argument("missing capture admission/partial sink");
        if(observation_)*observation_={};
    }
    WpdStillCaptureRunCore(const WpdStillCaptureRunCore&)=delete;
    WpdStillCaptureRunCore& operator=(const WpdStillCaptureRunCore&)=delete;
    // Profile and event baseline. No exposure happens before this passes.
    void Preflight(WpdStillPreflightRecord* record=nullptr){
        auto& report=record?*record:local_preflight_;
        try{ledger_=ReadWpdStillPreflight(channel_,may_continue_,&report);}
        catch(...){signals_=report.holds;Publish();throw;}
        signals_=report.holds;preflighted_=true;Publish();
    }
    // Hands the single shutter to the transport. Throws if it was refused or
    // its acknowledgement is unconfirmed; the caller must never resend it.
    void Shutter(){
        if(!preflighted_)throw std::logic_error("shutter before preflight");
        Publisher publisher{*this};
        channel_.ShutterOnce();
    }
    // A failed acknowledgement can still follow a real exposure. Observe once
    // and retain an attributable candidate only as a private partial; never
    // resend the shutter or promote it to canonical original.jpg. Best effort:
    // the original uncertain shutter failure stays the terminal result.
    void RetainUncertainShutterCandidate()noexcept{
        if(!preflighted_ || !channel_.CaptureAttempted())return;
        Publisher publisher{*this};
        try{
            const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(15);
            while(!ledger_.Handle()){
                Active();ObserveEvents(ReadEvents(),true);
                if(!ledger_.Handle()){
                    if(std::chrono::steady_clock::now()>=until)break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
            }
            if(ledger_.Handle()){
                channel_.AuthorizeObject(ledger_);
                object_authorized_=true;
                const auto info=ParseWpdStillObjectInfo(channel_.Read(WpdStillOperation::ObjectInfo,4096));
                channel_.Read(WpdStillOperation::Object,info.bytes,partial_sink_);
            }
        }catch(...){}
    }
    // Waits for this body's image, reads it, then observes the completion event
    // (#381) before the caller closes the session.
    WpdStillPayload Collect(){
        if(!preflighted_ || !channel_.CaptureAttempted())throw std::logic_error("collect before shutter");
        if(!channel_.CaptureConfirmed())throw std::runtime_error("unconfirmed shutter cannot publish an original");
        Publisher publisher{*this};
        // #466: `collect_step_` is set before each step begins, so a throw leaves the step that was running in the observation.
        collect_step_=WpdStillCollectStep::ReadyAfterShutter;
        // A shutter acknowledgement alone does not prove exposure completion.
        // Observe its final readiness/focus result before waiting for an image.
        // #466: the body's own answer right after the shutter (out of focus) and the end of the bounded wait for the image notice are kept
        // as facts of this run, so that a capture that made no photograph can say why. Nothing else changes: both still throw as before.
        // #426: on a session whose Live View stays on, that answer does not end Collect. The exposure may have been made all the same, so
        // an image may follow: the answer is kept as a fact and the wait for the image runs. With an image it is imported as usual, so
        // nothing stays in the body; without one the bounded wait ends and the run states out of focus as before.
        // Today's channel takes neither branch: it throws at the first query, and its second query is not watched, exactly as before.
        const bool live_expected=WpdStillLiveExpectedOn(channel_);
        try{Ready();}
        catch(const WpdStillOutOfFocus&){
            focus_refused_=true;
            if(!live_expected)throw;
            focus_answered_after_shutter_=true;
        }
        collect_step_=WpdStillCollectStep::ImageWait;
        const auto event_deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
        while(!ledger_.Handle()){
            Active();ObserveEvents(ReadEvents());
            if(!ledger_.Handle()){
                if(std::chrono::steady_clock::now()>=event_deadline){photo_wait_timed_out_=true;throw std::runtime_error("fresh SDRAM capture event timeout");}
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
        collect_step_=WpdStillCollectStep::Authorize;
        channel_.AuthorizeObject(ledger_);object_authorized_=true;
        collect_step_=WpdStillCollectStep::ReadyBeforeRead;
        if(live_expected){
            try{Ready();}
            catch(const WpdStillOutOfFocus&){focus_refused_=true;focus_answered_after_shutter_=true;}
        }else Ready();
        collect_step_=WpdStillCollectStep::ObjectInfo;
        const auto info=ParseWpdStillObjectInfo(channel_.Read(WpdStillOperation::ObjectInfo,4096));
        collect_step_=WpdStillCollectStep::ObjectRead;
        auto bytes=channel_.Read(WpdStillOperation::Object,info.bytes,partial_sink_);
        collect_step_=WpdStillCollectStep::AfterRead;
        if(bytes.size()!=info.bytes)throw std::runtime_error("still image byte count mismatch");
        for(int i=0;i<2;++i){
            Active();ObserveEvents(ReadEvents());
            if(i==0)std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        Active();if(!channel_.CaptureConfirmed())throw std::runtime_error("unconfirmed shutter cannot publish an original");
        collect_step_=WpdStillCollectStep::CompletionWait;
        AwaitCompletion();
        collect_step_=WpdStillCollectStep::GateEvents;
        RecordGateHoldEvents(channel_,signals_);
        if(signals_.card_image)throw WpdStillEventRejected("unexpected card image event",0x4002,true);
        if(signals_.additional_unattributed_object)throw WpdStillEventRejected("ambiguous SDRAM object",0xc101,true);
        collect_step_=WpdStillCollectStep::Done;
        return {std::move(bytes),info,ledger_.Completed()};
    }
    // #430: called by the owner just before it closes the session. When this body's shutter was
    // dispatched and its completion has not been read (a failed capture never reached the wait
    // that follows a successful import), polls the notice queue, bounded by `wait_` and the
    // transaction admission, until the completion arrives. Reads 0x90C7 only: no object is read
    // or authorized, the shutter is not resent, and no result of the capture changes. An image
    // notice (0xC101) is recorded as `late_object_event` and ends the observation. Never throws.
    void ObserveCompletionBeforeClose()noexcept{
        if(!preflighted_ || !channel_.CaptureAttempted() || ledger_.Completed() ||
            wait_result_!=WpdStillCompletionWaitResult::NotReached || failure_.result!=WpdStillFailureObservationResult::NotRun)return;
        failure_.max_ms=wait_.max.count();
        try{ObserveFailureCompletion();}
        catch(...){failure_.result=WpdStillFailureObservationResult::ReadFailed;}
        Publish();
    }
    bool ShutterAttempted()const{return channel_.CaptureAttempted();}
    std::optional<std::chrono::steady_clock::time_point> ShutterDispatchedAt()const{return channel_.ShutterDispatchedAt();}
private:
    struct Publisher {
        WpdStillCaptureRunCore& run;
        ~Publisher(){run.Publish();}
    };
    // Copying failure_ allocates (it holds a map); an allocation failure must not terminate.
    void Publish()noexcept{
        if(!observation_)return;
        try{
            observation_->shutter_attempted=channel_.CaptureAttempted();
            observation_->complete_event=ledger_.Completed();
            observation_->complete_event_code=ledger_.CompletionCode();
            observation_->completion_wait=wait_result_;observation_->completion_wait_ms=wait_ms_;
            observation_->collect_step=collect_step_;observation_->ready_refusal=ready_refusal_;observation_->collect_rejected_code=collect_rejected_code_;
            observation_->focus_answered_after_shutter=focus_answered_after_shutter_;
            observation_->failure=failure_;
            observation_->holds=signals_;
            RecordGateHoldEvents(channel_,observation_->holds);
            observation_->holds.shutter_not_sent=!channel_.CaptureAttempted();
            observation_->holds.shutter_uncertain=channel_.CaptureAttempted() && !channel_.CaptureConfirmed();
            observation_->holds.authorized_import_incomplete=object_authorized_;
            observation_->holds.no_photograph=CaptureNoPhotograph::none;
            if(!channel_.CaptureAttempted()){
                // #466: a run that handed nothing to the transport that can change what the body reports (the read of its notices, the
                // shutter, the read of an image) has nothing unread, whatever stopped it. A channel that cannot say keeps the mark as it was.
                if constexpr(requires{channel_.ConsequentialCommandSent();}){
                    if(!channel_.ConsequentialCommandSent())observation_->holds.notification_read_complete=true;
                }
            }
            if(channel_.CaptureAttempted()){
                const bool fully_observed=
                    wait_result_==WpdStillCompletionWaitResult::AlreadySeen ||
                    wait_result_==WpdStillCompletionWaitResult::Seen ||
                    wait_result_==WpdStillCompletionWaitResult::TimedOut ||
                    failure_.result==WpdStillFailureObservationResult::Seen ||
                    failure_.result==WpdStillFailureObservationResult::TimedOut;
                observation_->holds.notification_read_complete=!notification_failed_ && fully_observed;
                // #466: no photograph is claimed only when the whole story is quiet: the shutter was acknowledged, the notices were read to
                // the end with no failed read, the bounded observation after the failure ran to its end with no completion notice, no
                // image notice (also not late), no card notice, no object authorized and nothing refused by the ledger. The reason is the
                // body's own answer (out of focus right after the shutter) or the end of the 15 s wait for the image notice; a run that
                // stopped for any other reason (deadline, stop, a failed read) claims nothing.
                const auto& holds=observation_->holds;
                const bool quiet=channel_.CaptureConfirmed() && holds.notification_read_complete && !object_authorized_ && !saw_object_ &&
                    !ledger_.Completed() && !failure_.late_object_event && failure_.result==WpdStillFailureObservationResult::TimedOut &&
                    !holds.card_image && !holds.object_after_failure && !holds.additional_unattributed_object && !holds.object_at_preflight &&
                    !holds.shutter_uncertain && !holds.authorized_import_incomplete;
                if(quiet && focus_refused_)observation_->holds.no_photograph=CaptureNoPhotograph::out_of_focus;
                else if(quiet && photo_wait_timed_out_)observation_->holds.no_photograph=CaptureNoPhotograph::no_photograph_notice;
            }
        }catch(...){}
        // #466: the map of Collect's notice codes is copied last and on its own: nothing above reads it, so running out of memory here loses
        // only this member and never a fact that a decision reads.
        try{observation_->collect_codes=collect_codes_;}catch(...){}
    }
    void Active()const{if(!may_continue_())throw std::runtime_error("still transaction deadline/stop");}
    void Ready(){WaitWpdStillReady(channel_,may_continue_,&ready_refusal_);}
    std::vector<WpdStillEvent> ReadEvents(){
        try{return ParseWpdStillEvents(channel_.Read(WpdStillOperation::Events,8192));}
        catch(...){notification_failed_=true;throw;}
    }
    void ObserveEvents(std::span<const WpdStillEvent> events,bool after_failure=false){
        // #466: Collect's own reads are counted before the ledger judges them, as the preflight and the observation after a failure count
        // theirs. Observation only: running out of memory here is not a failure of the read.
        if(!after_failure){try{collect_codes_.Add(events);}catch(...){}}
        for(const auto& event:events){
            if(event.code==0x4002)signals_.card_image=true;
            if(event.code!=0xc101)continue;
            if(after_failure)signals_.object_after_failure=true;
            if(saw_object_ || !ValidStillHandle(event.parameter))signals_.additional_unattributed_object=true;
            saw_object_=true;
        }
        try{ledger_.Observe(events,true);}
        catch(const WpdStillEventRejected& rejected){
            if(!after_failure)collect_rejected_code_=rejected.Code();
            notification_failed_=true;throw;
        }
        catch(...){notification_failed_=true;throw;}
    }
    // Polls this session's own event queue until its completion arrives, the
    // bound passes, or the transaction stops admitting I/O. An event that the
    // ledger rejects (duplicate completion, storage change) stays terminal. A
    // read that fails only because admission ended is an abort, not a failure:
    // the image is already complete and the caller's deadline check decides.
    void AwaitCompletion(){
        if(ledger_.Completed()){wait_result_=WpdStillCompletionWaitResult::AlreadySeen;wait_ms_=0;return;}
        const auto start=std::chrono::steady_clock::now();
        struct Elapsed {
            WpdStillCaptureRunCore& run;std::chrono::steady_clock::time_point start;
            ~Elapsed(){run.wait_ms_=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();}
        } elapsed{*this,start};
        wait_result_=WpdStillCompletionWaitResult::Aborted;
        for(;;){
            const auto waited=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start);
            if(!may_continue_())return;
            if(waited>=wait_.max){wait_result_=WpdStillCompletionWaitResult::TimedOut;return;}
            std::this_thread::sleep_for(std::min(wait_.poll,wait_.max-waited));
            if(!may_continue_())return;
            try{ObserveEvents(ReadEvents());}
            catch(const WpdStillEventRejected&){throw;}
            catch(...){if(may_continue_())throw;return;}
            if(ledger_.Completed()){wait_result_=WpdStillCompletionWaitResult::Seen;return;}
        }
    }
    void ObserveFailureCompletion(){
        const auto start=std::chrono::steady_clock::now();
        const auto finish=[&](WpdStillFailureObservationResult result){
            failure_.result=result;
            failure_.waited_ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();
        };
        for(;;){
            const auto waited=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start);
            if(!may_continue_())return finish(WpdStillFailureObservationResult::Aborted);
            if(waited>=wait_.max)return finish(WpdStillFailureObservationResult::TimedOut);
            std::this_thread::sleep_for(std::min(wait_.poll,wait_.max-waited));
            if(!may_continue_())return finish(WpdStillFailureObservationResult::Aborted);
            std::vector<WpdStillEvent> events;
            try{events=ReadEvents();}
            catch(...){return finish(may_continue_()?WpdStillFailureObservationResult::ReadFailed:WpdStillFailureObservationResult::Aborted);}
            // Counted before the ledger judges the batch, as in the preflight.
            failure_.codes.Add(events);
            if(std::any_of(events.begin(),events.end(),[](const WpdStillEvent& e){return e.code==0xc101;}))failure_.late_object_event=true;
            try{ObserveEvents(events,true);}
            catch(const WpdStillEventRejected& rejected){
                failure_.rejected_code=rejected.Code();
                return finish(WpdStillFailureObservationResult::Rejected);
            }
            if(failure_.late_object_event && !ledger_.Completed())return finish(WpdStillFailureObservationResult::ObjectEvent);
            if(ledger_.Completed())return finish(WpdStillFailureObservationResult::Seen);
        }
    }
    Channel& channel_;
    std::function<bool()> may_continue_;
    std::function<void(std::span<const unsigned char>)> partial_sink_;
    WpdStillCaptureObservation* observation_{};
    WpdStillCompletionWait wait_;
    WpdStillEventLedger ledger_;
    WpdStillPreflightRecord local_preflight_;
    CaptureHoldSignals signals_{.notification_read_complete=true};
    bool notification_failed_{},object_authorized_{},saw_object_{};
    bool focus_refused_{},photo_wait_timed_out_{};
    // #426: see WpdStillCaptureObservation::focus_answered_after_shutter. Set only on a channel whose Live View is expected on.
    bool focus_answered_after_shutter_{};
    bool preflighted_{};
    WpdStillCompletionWaitResult wait_result_{};long long wait_ms_{};
    WpdStillFailureObservation failure_;
    // #466: Collect's trail (see WpdStillCaptureObservation). Nothing here is read by a decision.
    WpdStillCollectStep collect_step_{};WpdStillReadyRefusal ready_refusal_;std::uint16_t collect_rejected_code_{};
    WpdStillEventCounts collect_codes_;
};
} // namespace a0::phase0::experimental
