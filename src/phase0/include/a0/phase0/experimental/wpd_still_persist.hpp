#pragma once
// PC original persistence for one WPD still payload (#408): the step the
// development pair window runs after a body's import. No camera, device,
// window or log is touched here, so the refusals can be tested directly.
#include "a0/phase0/experimental/wpd_still_pair.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include <chrono>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

namespace a0::phase0::experimental {
inline void VerifyWpdStillJpeg(const WpdStillPayload& payload){
    if(!record_store::IsValidJpeg(payload.jpeg))throw std::runtime_error("captured bytes are not a valid JPEG");
    (void)record_store::FullyDecodeJpeg(payload.jpeg,payload.info.width,payload.info.height);
}

template<class Outcome>
inline VerifiedStillOriginal VerifiedWpdStillOriginal(const Outcome& frame){
    VerifiedStillOriginal original;
    original.success=frame.success;original.published=frame.success;
    original.path=frame.path;original.bytes=frame.bytes;original.sha256=frame.sha256;
    if(!frame.success)original.error="PC original persistence failed: "+frame.error_category;
    return original;
}

// JPEG markers, full pixel decode at the reported size, then PersistExactlyOne
// (.partial, atomic rename without replace, reread and SHA-256) under the
// transaction deadline. Throws on any refusal; on success returns the saved
// original's path, size and hash. `steady_now` overrides the deadline clock
// for tests only; production leaves it empty.
template<class Evidence>
inline VerifiedStillOriginal PersistVerifiedWpdStill(Evidence& evidence,const std::string& alias,WpdStillPayload payload,
    std::chrono::steady_clock::time_point deadline,
    const std::function<std::chrono::steady_clock::time_point()>& steady_now={}){
    VerifyWpdStillJpeg(payload);
    const auto frame=evidence.PersistExactlyOne("capture",alias,{{"camera-original.jpg",std::move(payload.jpeg),true,{}}},deadline,{},steady_now);
    if(!frame.success)throw std::runtime_error("PC original persistence failed: "+frame.error_category);
    return VerifiedWpdStillOriginal(frame);
}

inline std::unique_ptr<record_store::ExclusiveStream> OpenWpdStillPartial(
    const record_store::RecordRun& run,const record_store::SafeName& alias){
    record_store::CreateRunPart(run,record_store::RunPart::transport);
    return record_store::OpenExclusiveStream(run,record_store::RunPart::transport,std::nullopt,alias,
        record_store::FileSuffix::jpg_partial);
}

inline VerifiedStillOriginal PersistVerifiedWpdStill(const record_store::RecordRun& run,
    const record_store::SafeName& alias,const WpdStillPayload& payload,
    std::chrono::steady_clock::time_point deadline,const record_store::StateCallback& on_state={}){
    VerifyWpdStillJpeg(payload);
    const auto frame=record_store::PersistOriginalExactlyOne(run,alias,
        {record_store::CaptureCandidate{payload.jpeg}},deadline,on_state);
    return VerifiedWpdStillOriginal(frame);
}

// Whether a body's result is worded as "the body answered out of focus after its shutter" (VerifiedStillOriginal::out_of_focus_after_shutter;
// it words the result and decides no hold). #466: the answer (0xA002) to the readiness query right after the shutter ended Collect there.
// #426: on a session whose Live View stays on, the same answer does not end Collect (the wait for the image runs), so the run states it as
// a fact of its own, and it counts only when no original was published: with an original the capture was saved and nothing is said.
// Today's capture never has that fact, so its answer is the #466 one alone, as before.
inline bool WpdStillOutOfFocusAfterShutter(const WpdStillCaptureObservation& observation,bool original_published){
    const bool ended_collect=observation.collect_step==WpdStillCollectStep::ReadyAfterShutter &&
        observation.ready_refusal.kind==WpdStillReadyRefusalKind::MtpRejected && observation.ready_refusal.mtp_response==0xa002;
    return ended_collect || (observation.focus_answered_after_shutter && !original_published);
}

// The caller binds and owns the camera session. This acquisition owns only
// the camera's event ledger and the private stream under the reserved run.
// The copy that the stream writes (transport\<alias>.jpg.partial) stays when this
// object is gone, whatever came of the capture. Taking it away is not a step of
// Collect: the camera agent does it after its camera transaction, and only for a
// photograph whose original was verified (RetireTransportCopies of
// wpd_camera_agent_v3_capture.hpp, #469). A capture that is refused after Prepare
// opened the stream leaves an empty file under the same name, which stays too.
class WpdProductStillAcquisition final {
public:
    WpdProductStillAcquisition(WpdProductStillChannel& channel,const record_store::RecordRun& record,
        record_store::SafeName alias,std::chrono::steady_clock::time_point deadline,
        std::function<bool()> may_continue)
        : record_(record),alias_(std::move(alias)),deadline_(deadline),may_continue_(std::move(may_continue)),
          core_(channel,may_continue_,
              [this](std::span<const unsigned char> bytes){partial_->Write(bytes);},&observation_) {}

    StillPairPrepared Prepare(WpdStillPreflightRecord* report=nullptr,WpdStillRefusal* refusal=nullptr){
        partial_=OpenWpdStillPartial(record_,alias_);
        return PrepareWpdStillRun(core_,report,refusal);
    }

    StillShutterOutcome Shutter(){return SendWpdStillShutter(core_);}

    VerifiedStillOriginal Collect(const record_store::StateCallback& on_state={}){
        const auto payload=core_.Collect();
        partial_->Finish();
        partial_.reset();
        if(!may_continue_())throw std::runtime_error("capture admission ended before original persistence");
        return PersistVerifiedWpdStill(record_,alias_,payload,deadline_,on_state);
    }

    // What this body's run observed (#466): read after Finish, the last thing that wrote it. The camera agent logs it from here.
    const WpdStillCaptureObservation& Observation() const { return observation_; }

    // Run before the owner's Close and copy the resulting facts to the pair.
    // Only the record entrance's verified publication clears an incomplete import.
    void Finish(VerifiedStillOriginal& original){
        core_.ObserveCompletionBeforeClose();
        partial_.reset();
        original.holds=observation_.holds;
        original.holds.authorized_import_incomplete=
            original.holds.authorized_import_incomplete && !original.published;
        original.late_object_event=observation_.failure.late_object_event;
        original.out_of_focus_after_shutter=WpdStillOutOfFocusAfterShutter(observation_,original.published);
    }

private:
    const record_store::RecordRun& record_;
    record_store::SafeName alias_;
    std::chrono::steady_clock::time_point deadline_;
    std::function<bool()> may_continue_;
    WpdStillCaptureObservation observation_;
    std::unique_ptr<record_store::ExclusiveStream> partial_;
    WpdStillCaptureRunCore<WpdProductStillChannel> core_;
};
// After the session closed: a transaction that reached its deadline is not a
// success, whatever was saved before it. The PC bytes are kept for diagnosis.
inline void ApplyStillDeadline(VerifiedStillOriginal& outcome,std::chrono::steady_clock::time_point now,std::chrono::steady_clock::time_point deadline){
    if(now>=deadline){outcome.success=false;outcome.error+="; transaction deadline exceeded; PC bytes retained";}
}
}
