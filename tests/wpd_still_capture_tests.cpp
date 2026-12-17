#include "wpd_still_fake.hpp"
#include <algorithm>
#include <iostream>
#include <memory>
using namespace a0::phase0::experimental;
namespace {
int checks{},failures{};
void Check(bool value){++checks;if(!value)++failures;}
template<class F>void Reject(F f){bool rejected=false;try{f();}catch(...){rejected=true;}Check(rejected);}
// Requires the typed event rejection with this code/phase; returns its text.
template<class F>std::string RejectedEvent(F f,std::uint16_t code,bool after_shutter){
    std::string what;bool typed=false;
    try{f();}catch(const WpdStillEventRejected& e){typed=e.Code()==code && e.AfterShutter()==after_shutter;what=e.what();}catch(...){}
    Check(typed);return what;
}
// Requires a std::exception; returns its text (empty when nothing was thrown).
template<class F>std::string Rejected(F f){
    std::string what;bool rejected=false;
    try{f();}catch(const std::exception& e){rejected=true;what=e.what();}
    Check(rejected);return what;
}
// Test-sized completion wait. Production uses kWpdStillCompletionWaitMax.
const WpdStillCompletionWait kShortWait{std::chrono::milliseconds(60),std::chrono::milliseconds(2)};
bool Contains(const std::string& text,std::string_view part){return text.find(part)!=std::string::npos;}
}
int main(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    {
        for(auto op:{WpdStillOperation::Ready,WpdStillOperation::LiveStatus,WpdStillOperation::ImageQuality,WpdStillOperation::ImageSize,WpdStillOperation::Events})Check(AllowedWpdStillRequest(BuildWpdStillRequest(op).Get(),false,{}));
        auto shutter=BuildWpdStillRequest(WpdStillOperation::CaptureNoAf);Check(AllowedWpdStillRequest(shutter.Get(),true,{}));Check(!AllowedWpdStillRequest(shutter.Get(),false,{}));
        Check(AllowedWpdStillEventDiagnosticRequest(BuildWpdStillRequest(WpdStillOperation::Events).Get()));
        for(auto op:{WpdStillOperation::Ready,WpdStillOperation::LiveStatus,WpdStillOperation::ImageQuality,WpdStillOperation::ImageSize,WpdStillOperation::CaptureNoAf})
            Check(!AllowedWpdStillEventDiagnosticRequest(BuildWpdStillRequest(op).Get()));
        for(auto op:{WpdStillOperation::Object,WpdStillOperation::ObjectInfo})Check(!AllowedWpdStillEventDiagnosticRequest(BuildWpdStillRequest(op,123).Get()));
        Check(!AllowedWpdStillEventDiagnosticRequest(nullptr));
        Check(AllowedWpdStillEventDiagnosticRequest(BuildWpdLiveViewRead(L"diagnostic",32).Get()));
        Check(AllowedWpdStillEventDiagnosticRequest(BuildWpdLiveViewEndTransfer(L"diagnostic").Get()));
        for(DWORD forbidden:{0x9207u,0x90cbu,0x100eu,0x1016u,0x100bu,0x100fu,0x9201u}){shutter->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE,forbidden);Check(!AllowedWpdStillRequest(shutter.Get(),true,{}));}
        for(auto op:{WpdStillOperation::Object,WpdStillOperation::ObjectInfo}){auto request=BuildWpdStillRequest(op,123);Check(!AllowedWpdStillRequest(request.Get(),false,{}));Check(AllowedWpdStillRequest(request.Get(),false,123));Check(!AllowedWpdStillRequest(request.Get(),false,124));}
        Reject([]{BuildWpdStillRequest(WpdStillOperation::Object,0);});Reject([]{BuildWpdStillRequest(WpdStillOperation::Object,0xffffffff);});
        Check(ParseWpdStillEvents(Events({{0x4006,1}})).size()==1);Reject([]{ParseWpdStillEvents({});});Reject([]{ParseWpdStillEvents(std::vector<unsigned char>{2,0});});
        WpdStillEventLedger l;l.Observe(ParseWpdStillEvents(Events({{0x4006,1}})),false);Check(!l.Handle());
        Reject([&]{l.Observe(ParseWpdStillEvents(Events({{0xc101,123}})),false);});
        WpdStillEventLedger ledger;ledger.Observe(ParseWpdStillEvents(Events({{0xc101,123},{0xc102,0}})),true);Check(ledger.Handle()==123 && ledger.Completed());
        Reject([&]{ledger.Observe(ParseWpdStillEvents(Events({{0xc101,124}})),true);});
        Check(ParseWpdStillObjectInfo(Info(100)).bytes==100);auto bad=Info(100);Put(bad,4,0x3800,2);Reject([&]{ParseWpdStillObjectInfo(bad);});
        bad=Info(100);Put(bad,26,640,4);Reject([&]{ParseWpdStillObjectInfo(bad);});Check(ParseWpdStillString(Text(L"7360x4912"))==L"7360x4912");
        {Fake f;std::vector<unsigned char> partial;auto r=AcquireWpdStillPayload(f,[]{return true;},[&](auto chunk){partial.insert(partial.end(),chunk.begin(),chunk.end());});Check(f.shutters==1 && f.object_reads==1 && r.jpeg==f.jpeg && partial==f.jpeg && r.complete_event);Reject([&]{f.ShutterOnce();});Check(f.shutters==1);}
        {Fake f;f.pending=true;Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});});Check(f.shutters==0);}
        {Fake f;auto baseline=ReadWpdStillPreflight(f,[]{return true;});
            Check(f.shutters==0 && f.object_reads==0 && f.profile_reads==1 && f.preflight_reads==2 && !baseline.Handle() && !baseline.Completed());
            auto captured=AcquireWpdStillPayload(f,[]{return true;},[](auto){});Check(captured.jpeg==f.jpeg && f.profile_reads==2 && f.shutters==1);}
        for(DWORD event:{0xc101u,0xc102u,0x4005u,0x400bu,0x4fffu}){Fake f;f.preflight_event=event;
            const auto what=RejectedEvent([&]{ReadWpdStillPreflight(f,[]{return true;});},static_cast<std::uint16_t>(event),false);
            Check(Contains(what,"code="+WpdStillEventCodeText(static_cast<std::uint16_t>(event))+" phase=before_shutter"));
            Check(f.shutters==0 && f.object_reads==0);}
        // StoreRemoved before shutter names its code (#381).
        {Fake f;f.preflight_event=0x4005;
            Check(RejectedEvent([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});},0x4005,false)=="unclassified capture event code=0x4005 phase=before_shutter");}
        {Fake f;f.preflight_event=0xc101;
            Check(RejectedEvent([&]{ReadWpdStillPreflight(f,[]{return true;});},0xc101,false)=="pending SDRAM object code=0xc101 phase=before_shutter");}
        // The other completion code (0x400d) left over from an earlier capture stops the capture before its shutter too.
        {Fake f;f.preflight_event=0x400d;
            Check(RejectedEvent([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});},0x400d,false)=="pending capture completion code=0x400d phase=before_shutter");
            Check(f.shutters==0 && f.object_reads==0);}
        {Fake f;f.bad_quality=true;Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});});Check(f.shutters==0);}
        for(bool before:{false,true}){Fake f;f.out_of_focus_after_shutter=!before;f.out_of_focus_before_shutter=before;
            bool typed=false;try{AcquireWpdStillPayload(f,[]{return true;},[](auto){});}catch(const WpdStillOutOfFocus&){typed=true;}
            Check(typed && f.shutters==(before?0:1) && f.object_reads==0 && !f.event_sent);}
        {Fake f;f.metadata_before=true;auto r=AcquireWpdStillPayload(f,[]{return true;},[](auto){});Check(f.shutters==1 && f.profile_reads==2 && r.jpeg==f.jpeg);}
        {Fake f;f.metadata_after=true;Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});});Check(f.shutters==1 && f.object_reads==0);}
        // StoreAdded is a preflight invalidation, never a new captured object.
        for(int poll:{0,1}){Fake f;f.preflight_event=0x4004;f.preflight_event_on_read=poll;bool ok=false;
            try{auto r=AcquireWpdStillPayload(f,[]{return true;},[](auto){});ok=r.jpeg==f.jpeg && r.complete_event;}catch(const std::exception&){}
            Check(ok && f.shutters==1 && f.profile_reads==2 && f.preflight_reads==4 && f.object_reads==1);}
        {Fake f;f.preflight_event=0x4004;f.bad_quality_after_refresh=true;
            Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});});Check(f.profile_reads==2 && f.shutters==0 && f.object_reads==0);}
        // #407: Live View on, or an image size other than FX JPEG L, refuses the
        // capture before any shutter or object read. Both the preflight alone and
        // the single capture, at the first profile read and only after the
        // StoreAdded refresh.
        for(bool capture:{false,true}){
            const auto run=[capture](Fake& f){
                if(capture)AcquireWpdStillPayload(f,[]{return true;},[](auto){});
                else ReadWpdStillPreflight(f,[]{return true;});
            };
            for(bool live:{true,false}){
                const std::string_view expected=live?"Live View off":"FX JPEG L";
                {Fake f;(live?f.live_on:f.wrong_size)=true;
                    const auto what=Rejected([&]{run(f);});
                    Check(Contains(what,expected) && f.profile_reads==1 && f.shutters==0 && f.object_reads==0);}
                {Fake f;f.preflight_event=0x4004;(live?f.live_on_after_refresh:f.wrong_size_after_refresh)=true;
                    const auto what=Rejected([&]{run(f);});
                    Check(Contains(what,expected) && f.profile_reads==2 && f.shutters==0 && f.object_reads==0);}
            }
        }
        {Fake f;f.preflight_event=0x4004;f.late_pending=true;
            Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});});Check(f.profile_reads==2 && f.shutters==0 && f.object_reads==0);}
        {Fake f;f.preflight_event=0x4004;f.repeat_preflight_event=true;
            Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});});
            // Four reads of the preflight that did not settle, and the two of the refusal (#458); never a loop.
            Check(f.profile_reads==2 && f.preflight_reads==6 && f.shutters==0 && f.object_reads==0);}
        for(DWORD companion:{0xc101u,0x4002u,0x4005u,0x400bu,0x4fffu}){Fake f;f.preflight_event=0x4004;f.preflight_companion=companion;
            Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});});Check(f.shutters==0 && f.object_reads==0);}
        for(DWORD event:{0x4004u,0x4005u,0x400bu,0x4fffu}){Fake f;f.postflight_event=event;WpdStillCaptureObservation observed;
            const auto what=RejectedEvent([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){},&observed);},static_cast<std::uint16_t>(event),true);
            Check(Contains(what,"code="+WpdStillEventCodeText(static_cast<std::uint16_t>(event))+" phase=after_shutter"));
            Check(f.shutters==1 && f.object_reads==0 && observed.shutter_attempted && !observed.complete_event);}
        // #381: a completion that arrives only after the session's wait ends
        // stays queued in the camera. The next capture's preflight reads it and
        // stops before its shutter, naming the event as pending (not duplicate).
        // Reading it consumed the queue, so the capture after that passes: the
        // field pattern "first press fails, second press passes". The wait is
        // shortened here; production waits kWpdStillCompletionWaitMax.
        {std::vector<WpdStillEvent> camera_queue;
            Fake first;first.completion_late=true;first.camera_queue=&camera_queue;WpdStillCaptureObservation observed{true,true,0x400d};
            auto r=AcquireWpdStillPayload(first,[]{return true;},[](auto){},&observed,kShortWait);
            Check(observed.completion_wait==WpdStillCompletionWaitResult::TimedOut && observed.completion_wait_ms>=kShortWait.max.count());
            Check(r.jpeg==first.jpeg && !r.complete_event && first.shutters==1 && first.object_reads==1 && camera_queue.size()==1);
            Check(observed.shutter_attempted && !observed.complete_event && observed.complete_event_code==0);
            Check(DescribeWpdStillCaptureObservation(observed)=="shutter_attempted=1 complete_event=0 complete_event_code=none");
            Fake second;second.camera_queue=&camera_queue;WpdStillCaptureObservation rejected{true,true,0xc102};
            const auto what=RejectedEvent([&]{AcquireWpdStillPayload(second,[]{return true;},[](auto){},&rejected);},0xc102,false);
            Check(what=="pending capture completion code=0xc102 phase=before_shutter" && !Contains(what,"duplicate"));
            Check(second.shutters==0 && second.object_reads==0 && camera_queue.empty());
            Check(DescribeWpdStillCaptureObservation(rejected)=="shutter_attempted=0 complete_event=0 complete_event_code=none");
            Fake third;third.camera_queue=&camera_queue;WpdStillCaptureObservation passed;
            auto again=AcquireWpdStillPayload(third,[]{return true;},[](auto){},&passed);
            Check(again.jpeg==third.jpeg && again.complete_event && third.shutters==1 && passed.complete_event && passed.complete_event_code==0xc102);
            Check(DescribeWpdStillCaptureObservation(passed)=="shutter_attempted=1 complete_event=1 complete_event_code=0xc102");}
        // #381 wait: the completion is observed inside the same session, before it
        // closes, whenever it arrives within the bound.
        {Fake f;WpdStillCaptureObservation observed;
            auto r=AcquireWpdStillPayload(f,[]{return true;},[](auto){},&observed,kShortWait);
            Check(r.complete_event && observed.completion_wait==WpdStillCompletionWaitResult::AlreadySeen && observed.completion_wait_ms==0);
            Check(DescribeWpdStillCompletionWait(observed,kShortWait)=="result=already_seen waited_ms=0 max_ms=60");}
        // Completion after the image, on a later poll (0x400d is also accepted).
        for(std::uint16_t code:{0xc102,0x400d}){
            Fake f;f.use_script=true;f.post_script={{{0xc101,123}},{},{},{},{{code,0}}};WpdStillCaptureObservation observed;
            auto r=AcquireWpdStillPayload(f,[]{return true;},[](auto){},&observed,kShortWait);
            Check(r.jpeg==f.jpeg && r.complete_event && observed.complete_event && observed.complete_event_code==code);
            Check(observed.completion_wait==WpdStillCompletionWaitResult::Seen && observed.completion_wait_ms>0 && observed.completion_wait_ms<kShortWait.max.count()+40);
            Check(f.shutters==1 && f.object_reads==1);
            Check(DescribeWpdStillCaptureObservation(observed)=="shutter_attempted=1 complete_event=1 complete_event_code="+WpdStillEventCodeText(code));
            Check(Contains(DescribeWpdStillCompletionWait(observed,kShortWait),"result=seen waited_ms="));}
        // Never delivered: the capture still succeeds, the wait is bounded, and
        // the log says so. No shutter or read of the object is repeated.
        {Fake f;f.use_script=true;f.post_script={{{0xc101,123}}};WpdStillCaptureObservation observed;
            const auto started=std::chrono::steady_clock::now();
            auto r=AcquireWpdStillPayload(f,[]{return true;},[](auto){},&observed,kShortWait);
            const auto took=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started);
            Check(r.jpeg==f.jpeg && !r.complete_event && !observed.complete_event && observed.shutter_attempted);
            Check(observed.completion_wait==WpdStillCompletionWaitResult::TimedOut && observed.completion_wait_ms>=kShortWait.max.count());
            Check(took<std::chrono::milliseconds(3000)); // Bounded: never the 5 s production bound times anything.
            Check(Contains(DescribeWpdStillCompletionWait(observed,kShortWait),"result=timeout waited_ms="));
            Check(f.shutters==1 && f.object_reads==1);}
        // Production bound stays inside the 180 s transaction with room for a pair.
        Check(kWpdStillCompletionWaitMax==std::chrono::milliseconds(5000) && 2*kWpdStillCompletionWaitMax<std::chrono::seconds(180)/10);
        // Admission ending during the wait aborts it without failing the capture;
        // the caller's deadline check decides the transaction.
        {Fake f;f.use_script=true;f.post_script={{{0xc101,123}}};WpdStillCaptureObservation observed;
            auto r=AcquireWpdStillPayload(f,[&]{return f.post_reads<=3;},[](auto){},&observed,kShortWait);
            Check(r.jpeg==f.jpeg && !r.complete_event && observed.completion_wait==WpdStillCompletionWaitResult::Aborted);
            Check(Contains(DescribeWpdStillCompletionWait(observed,kShortWait),"result=aborted"));}
        // A second completion while waiting is not accepted silently. The first
        // one ends the wait, so this arrives as a duplicate on the trailing poll.
        {Fake f;f.use_script=true;f.post_script={{{0xc101,123},{0xc102,0}},{{0x400d,0}}};WpdStillCaptureObservation observed;size_t partial=0;
            const auto what=RejectedEvent([&]{AcquireWpdStillPayload(f,[]{return true;},[&](auto c){partial+=c.size();},&observed,kShortWait);},0x400d,true);
            Check(what=="duplicate capture completion code=0x400d phase=after_shutter" && partial==f.jpeg.size() && observed.complete_event);}
        // A rejected event during the wait itself (storage changed) stays terminal
        // and keeps the partial; the shutter is not resent.
        {Fake f;f.use_script=true;f.post_script={{{0xc101,123}},{},{},{{0x4005,0}}};WpdStillCaptureObservation observed;size_t partial=0;
            const auto what=RejectedEvent([&]{AcquireWpdStillPayload(f,[]{return true;},[&](auto c){partial+=c.size();},&observed,kShortWait);},0x4005,true);
            Check(Contains(what,"phase=after_shutter") && partial==f.jpeg.size() && f.shutters==1 && !observed.complete_event && observed.completion_wait==WpdStillCompletionWaitResult::Aborted);}
        // A second completion inside one capture is a duplicate, after shutter.
        {Fake f;f.duplicate_completion=true;WpdStillCaptureObservation observed;size_t partial=0;
            const auto what=RejectedEvent([&]{AcquireWpdStillPayload(f,[]{return true;},[&](auto c){partial+=c.size();},&observed);},0x400d,true);
            Check(what=="duplicate capture completion code=0x400d phase=after_shutter" && !Contains(what,"pending"));
            Check(f.shutters==1 && f.object_reads==1 && partial==f.jpeg.size() && observed.complete_event && observed.complete_event_code==0xc102);
            Check(DescribeWpdStillCaptureObservation(observed)=="shutter_attempted=1 complete_event=1 complete_event_code=0xc102");}
        {Fake f;f.preflight_event=0x4004;
            Reject([&]{AcquireWpdStillPayload(f,[&]{return f.profile_reads<2;},[](auto){});});Check(f.profile_reads==2 && f.shutters==0 && f.object_reads==0);}
        {Fake f;f.ambiguous=true;
            const auto what=RejectedEvent([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});},0xc101,true);
            Check(Contains(what,"ambiguous SDRAM object") && Contains(what,"phase=after_shutter"));
            Check(f.shutters==1 && f.object_reads==0);}
        // An image notice whose handle cannot name an object (0 or 0xffffffff) is refused after the shutter; no object is read.
        for(DWORD invalid:{0u,0xffffffffu}){Fake f;f.handle=invalid;
            const auto what=RejectedEvent([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});},0xc101,true);
            Check(Contains(what,"invalid SDRAM object handle") && Contains(what,"phase=after_shutter"));
            Check(f.shutters==1 && f.object_reads==0);}
        {Fake f;f.reject_object_end=true;size_t partial=0;Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[&](auto c){partial+=c.size();});});Check(f.shutters==1 && partial==f.jpeg.size());}
        {Fake f;f.reject_shutter=true;size_t partial=0;WpdStillCaptureObservation observed;
            Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[&](auto c){partial+=c.size();},&observed);});Check(f.shutters==1 && !f.CaptureConfirmed() && f.object_reads==1 && partial==f.jpeg.size());
            // The shutter was handed to the transport, so the record says so although its answer was a refusal.
            Check(observed.shutter_attempted);
            // The one read that looks for a candidate after the refusal holds the image notice and the completion in one
            // batch, so the completion is recorded as read.
            Check(observed.complete_event && observed.complete_event_code==0xc102);}
        {Fake f;f.admitted=false;Reject([&]{AcquireWpdStillPayload(f,[]{return true;},[](auto){});});Check(f.shutters==0);}
        {Fake f;f.owned=false;Reject([&]{f.ShutterOnce();});Check(f.shutters==0);}

        // #430 C1: every notice of every preflight read is counted by code, whether or not the
        // preflight passes, and before the ledger judges the batch. The judgement is unchanged:
        // it stops at the first rejected notice. Parameters (object handles) are never counted.
        {Fake f;WpdStillPreflightRecord record;ReadWpdStillPreflight(f,[]{return true;},&record);
            Check(record.polls==2 && record.codes.Empty() && record.codes.Describe()=="none" && !record.refresh);}
        {std::vector<WpdStillEvent> queue{{0xc102,0},{0xc101,0x7b},{0x4006,5}};
            Fake f;f.camera_queue=&queue;WpdStillPreflightRecord record;
            const auto what=RejectedEvent([&]{ReadWpdStillPreflight(f,[]{return true;},&record);},0xc102,false);
            Check(what=="pending capture completion code=0xc102 phase=before_shutter"); // The reason is still the first rejected notice.
            Check(record.polls==1 && record.codes.Describe()=="0x4006:1,0xc101:1,0xc102:1" && !record.refresh);
            Check(!Contains(record.codes.Describe(),"7b") && !Contains(record.codes.Describe(),"123") && queue.empty());
            Check(f.shutters==0 && f.object_reads==0);}
        {std::vector<WpdStillEvent> queue{{0x4005,0},{0x4004,9}};
            Fake f;f.camera_queue=&queue;WpdStillPreflightRecord record;
            RejectedEvent([&]{ReadWpdStillPreflight(f,[]{return true;},&record);},0x4005,false);
            Check(record.polls==1 && record.codes.Describe()=="0x4004:1,0x4005:1");
            // The leftover was read, so the next preflight passes.
            WpdStillPreflightRecord again;ReadWpdStillPreflight(f,[]{return true;},&again);Check(again.polls==2 && again.codes.Empty());}
        // A refresh is recorded, and the counts add up across the reads before and after it.
        {Fake f;f.preflight_event=0x4004;WpdStillPreflightRecord record;ReadWpdStillPreflight(f,[]{return true;},&record);
            Check(record.polls==4 && record.refresh && record.codes.Describe()=="0x4004:1" && f.profile_reads==2);}
        {Fake f;f.preflight_event=0x4004;f.repeat_preflight_event=true;WpdStillPreflightRecord record;bool typed=false;
            try{ReadWpdStillPreflight(f,[]{return true;},&record);}
            catch(const WpdStillStateRefused& e){typed=e.Reason()==WpdStillStateRefusal::NotSettled;Check(std::string(e.what())=="camera state did not settle after capture profile refresh");}
            // The two reads of the refusal (#458) are counted too, and the stream is marked as read.
            Check(typed && record.refresh && record.polls==6 && record.codes.Describe()=="0x4004:6" && record.holds.notification_read_complete);}
        // The camera-state refusals are typed, with the text they always had.
        {Fake f;f.live_on=true;WpdStillPreflightRecord record;bool typed=false;
            try{ReadWpdStillPreflight(f,[]{return true;},&record);}catch(const WpdStillStateRefused& e){typed=e.Reason()==WpdStillStateRefusal::LiveViewOn && std::string(e.what())=="capture requires Live View off";}
            // The refusal reads the notices once before it is thrown (#458): two reads, and the stream is marked as read.
            Check(typed && record.polls==2 && record.holds.notification_read_complete);}
        {Fake f;f.bad_quality=true;bool typed=false;
            try{ReadWpdStillPreflight(f,[]{return true;});}catch(const WpdStillStateRefused& e){typed=e.Reason()==WpdStillStateRefusal::Quality && std::string(e.what())=="capture requires JPEG Fine only; camera settings unchanged";}
            Check(typed);}
        {Fake f;f.wrong_size=true;bool typed=false;
            try{ReadWpdStillPreflight(f,[]{return true;});}catch(const WpdStillStateRefused& e){typed=e.Reason()==WpdStillStateRefusal::Size && std::string(e.what())=="capture requires FX JPEG L; camera settings unchanged";}
            Check(typed);}
        // A deadline or stop is not a camera-state refusal.
        {Fake f;bool state=false,other=false;
            try{ReadWpdStillPreflight(f,[]{return false;});}catch(const WpdStillStateRefused&){state=true;}catch(const std::exception&){other=true;}
            Check(!state && other);}

        // #430 C3: a body whose shutter was dispatched but whose capture failed before the
        // completion wait (here OutOfFocus at the first readiness check) polls its notices once
        // before Close. It reads 0x90C7 only, never an object, and changes no result.
        const auto object_operations=[](const std::vector<std::string>& trace){for(const auto& entry:trace)if(Contains(entry,":1008(") || Contains(entry,":1009("))return true;return false;};
        // Tests that expect the notice to arrive on a later poll use a long bound, so that a loaded machine cannot turn
        // them into a timeout; the tests that expect a timeout pass kShortWait.
        const WpdStillCompletionWait kObserveWait{std::chrono::milliseconds(5000),std::chrono::milliseconds(2)};
        const auto failed_run=[&](Fake& f,WpdStillCaptureObservation& observed,std::function<bool()> admission=[]{return true;},WpdStillCompletionWait wait=WpdStillCompletionWait{std::chrono::milliseconds(5000),std::chrono::milliseconds(2)}){
            auto run=std::make_unique<WpdStillCaptureRun>(f,std::move(admission),[](auto){},&observed,wait);
            run->Preflight();run->Shutter();
            bool typed=false;try{run->Collect();}catch(const WpdStillOutOfFocus&){typed=true;}
            Check(typed);return run;};
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{},{},{{0xc102,0}}};std::vector<std::string> trace;f.trace=&trace;
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed);
            Check(f.post_reads==0 && !observed.complete_event && observed.failure.result==WpdStillFailureObservationResult::NotRun); // Collect read no notice.
            run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::Seen && observed.complete_event && observed.complete_event_code==0xc102);
            Check(f.post_reads==3 && f.shutters==1 && f.object_reads==0 && !object_operations(trace) && !observed.failure.late_object_event && observed.failure.rejected_code==0);
            Check(observed.failure.waited_ms>0 && observed.failure.waited_ms<kObserveWait.max.count() && observed.failure.max_ms==5000);
            Check(DescribeWpdStillCaptureObservation(observed)=="shutter_attempted=1 complete_event=1 complete_event_code=0xc102");
            Check(Contains(DescribeWpdStillFailureObservation(observed.failure),"result=seen waited_ms=") &&
                Contains(DescribeWpdStillFailureObservation(observed.failure)," max_ms=5000 late_object_event=0 rejected_code=none codes=0xc102:1"));
            run->ObserveCompletionBeforeClose(); // Called twice: the second does not read again.
            Check(f.post_reads==3);}
        // Without the observation the completion stays in the camera (what the next press found).
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{},{},{{0xc102,0}}};
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed);
            Check(f.post_reads==0 && !observed.complete_event);}
        // The completion arrives only after the bound: timeout, recorded, not a failure.
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script.assign(1000,{});f.post_script.push_back({{0xc102,0}});
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed,[]{return true;},kShortWait);
            const auto started=std::chrono::steady_clock::now();run->ObserveCompletionBeforeClose();
            const auto took=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started);
            Check(observed.failure.result==WpdStillFailureObservationResult::TimedOut && !observed.complete_event && observed.failure.waited_ms>=kShortWait.max.count() && took<std::chrono::milliseconds(3000));
            Check(Contains(DescribeWpdStillFailureObservation(observed.failure),"result=timeout") && observed.failure.codes.Empty());}
        // An image notice: recorded, nothing read or authorized, the observation stops.
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{},{{0xc101,123}},{{0xc102,0}}};std::vector<std::string> trace;f.trace=&trace;
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed);run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::ObjectEvent && observed.failure.late_object_event && !observed.complete_event);
            Check(f.post_reads==2 && f.object_reads==0 && !object_operations(trace) && f.shutters==1);
            Check(Contains(DescribeWpdStillFailureObservation(observed.failure),"late_object_event=1") && Contains(DescribeWpdStillFailureObservation(observed.failure),"codes=0xc101:1"));}
        // The image notice and the completion in one batch: both recorded; still no object read.
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{{0xc101,123},{0xc102,0}}};std::vector<std::string> trace;f.trace=&trace;
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed);run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::Seen && observed.failure.late_object_event && observed.complete_event && !object_operations(trace));}
        // A rejected notice (storage removed) during the observation is recorded and ends it; nothing escapes.
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{},{{0x4005,0},{0xc102,0}}};
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed);run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::Rejected && observed.failure.rejected_code==0x4005 && !observed.complete_event && !observed.failure.late_object_event);
            Check(Contains(DescribeWpdStillFailureObservation(observed.failure),"rejected_code=0x4005 codes=0x4005:1,0xc102:1") && f.object_reads==0);}
        // An image notice in one batch with a notice the ledger refuses is still recorded, whichever comes first.
        for(const auto& batch:std::vector<std::vector<WpdStillEvent>>{{{0xc101,123},{0x4005,0}},{{0x4005,0},{0xc101,123}}}){
            Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={batch};std::vector<std::string> trace;f.trace=&trace;
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed);run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::Rejected && observed.failure.late_object_event && !observed.complete_event);
            Check(Contains(DescribeWpdStillFailureObservation(observed.failure),"late_object_event=1") && f.object_reads==0 && !object_operations(trace));}
        // An image notice followed by a duplicate completion in one batch: rejected on the duplicate, still flagged.
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{{0xc101,123},{0xc102,0},{0xc102,0}}};std::vector<std::string> trace;f.trace=&trace;
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed);run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::Rejected && observed.failure.rejected_code==0xc102 && observed.failure.late_object_event && f.object_reads==0 && !object_operations(trace));}
        // A second image notice after an image was already retrieved is ambiguous: rejected, flagged.
        {Fake f;f.use_script=true;f.jpeg.clear();f.post_script={{{0xc101,123}},{{0xc101,200}}};WpdStillCaptureObservation observed;
            WpdStillCaptureRun run(f,[]{return true;},[](auto){},&observed,kShortWait);run.Preflight();run.Shutter();
            Reject([&]{run.Collect();}); // The object information is refused, so no image is read.
            run.ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::Rejected && observed.failure.rejected_code==0xc101 && observed.failure.late_object_event && f.object_reads==0);}
        // A transfer whose end was refused retires the channel: the observation cannot read, says so, and throws nothing.
        {Fake f;f.use_script=true;f.reject_object_end=true;f.post_script={{{0xc101,123}},{{0xc102,0}}};WpdStillCaptureObservation observed;
            WpdStillCaptureRun run(f,[]{return true;},[](auto){},&observed,kShortWait);run.Preflight();run.Shutter();
            Reject([&]{run.Collect();});
            run.ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::ReadFailed && !observed.complete_event && f.object_reads==1);}
        // The deadline, a stop or a cancel before or during the observation: no I/O, aborted.
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{},{},{{0xc102,0}}};bool admitted=true;
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed,[&]{return admitted;});admitted=false;
            run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::Aborted && f.post_reads==0 && !observed.complete_event);}
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{},{},{},{},{{0xc102,0}}};
            WpdStillCaptureObservation observed;auto run=failed_run(f,observed,[&]{return f.post_reads<=1;});
            run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::Aborted && f.post_reads==2 && !observed.complete_event);}
        // A read that fails while admitted is recorded, not thrown.
        {Fake f;f.out_of_focus_after_shutter=true;WpdStillCaptureObservation observed;auto run=failed_run(f,observed);
            f.owned=false; // The cleanup admission ends: every transport call is refused.
            run->ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::ReadFailed && !observed.complete_event);}
        // Where it must not run: no shutter dispatched, or the success path already waited.
        {Fake f;f.use_script=true;f.post_script={{{0xc102,0}}};WpdStillCaptureObservation observed;
            WpdStillCaptureRun run(f,[]{return true;},[](auto){},&observed,kShortWait);run.Preflight();
            run.ObserveCompletionBeforeClose();
            Check(f.post_reads==0 && f.shutters==0 && observed.failure.result==WpdStillFailureObservationResult::NotRun);}
        {Fake f;WpdStillCaptureObservation observed;WpdStillCaptureRun run(f,[]{return true;},[](auto){},&observed,kShortWait);
            run.Preflight();run.Shutter();(void)run.Collect();
            const auto reads=f.post_reads;run.ObserveCompletionBeforeClose();
            Check(observed.failure.result==WpdStillFailureObservationResult::NotRun && observed.completion_wait==WpdStillCompletionWaitResult::AlreadySeen && reads==f.post_reads);}
        {Fake f;f.use_script=true;f.post_script={{{0xc101,123}}};WpdStillCaptureObservation observed;
            WpdStillCaptureRun run(f,[]{return true;},[](auto){},&observed,kShortWait);run.Preflight();run.Shutter();(void)run.Collect();
            const auto reads=f.post_reads;run.ObserveCompletionBeforeClose();
            Check(observed.completion_wait==WpdStillCompletionWaitResult::TimedOut && observed.failure.result==WpdStillFailureObservationResult::NotRun && f.post_reads==reads);}
        // The three keys of the capture_completion line keep their format on the failure path too.
        {Fake f;f.out_of_focus_after_shutter=true;f.use_script=true;f.post_script={{}};WpdStillCaptureObservation observed;auto run=failed_run(f,observed,[]{return true;},kShortWait);run->ObserveCompletionBeforeClose();
            Check(DescribeWpdStillCaptureObservation(observed)=="shutter_attempted=1 complete_event=0 complete_event_code=none" &&
                DescribeWpdStillCompletionWait(observed,kShortWait)=="result=not_reached waited_ms=0 max_ms=60");}
    }
    CoUninitialize();std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
