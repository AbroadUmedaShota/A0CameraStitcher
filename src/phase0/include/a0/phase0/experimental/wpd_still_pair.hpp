#pragma once
#include <atomic>
#include "a0/phase0/experimental/still_pair.hpp"
#include "a0/phase0/experimental/wpd_product_capture_gate.hpp"
#include "a0/phase0/experimental/wpd_still_core.hpp"

namespace a0::phase0::experimental {
// Adapters between one WpdStillCaptureRun and the transaction steps in
// still_pair.hpp (#389). They never throw: a refusal becomes data so the pair
// transaction decides what to close and what to retain.

// Why a read-only preflight stopped, from the exception it threw (#430). Only the typed
// refusals count as the camera's own state; any other exception (a read that failed, a
// deadline, an alias mismatch the caller decides separately) is a transport-level stop.
struct WpdStillRefusal {StillPreflightKind kind{StillPreflightKind::Transport};std::optional<std::uint16_t> event_code;};
inline WpdStillRefusal ClassifyWpdStillRefusal(const std::exception& error){
    WpdStillRefusal refusal;
    if(const auto* event=dynamic_cast<const WpdStillEventRejected*>(&error)){refusal.kind=StillPreflightKind::Event;refusal.event_code=event->Code();}
    else if(dynamic_cast<const WpdStillOutOfFocus*>(&error))refusal.kind=StillPreflightKind::OutOfFocus;
    else if(const auto* state=dynamic_cast<const WpdStillStateRefused*>(&error)){
        switch(state->Reason()){
        case WpdStillStateRefusal::LiveViewOn:refusal.kind=StillPreflightKind::LiveViewOn;break;
        case WpdStillStateRefusal::Quality:refusal.kind=StillPreflightKind::Quality;break;
        case WpdStillStateRefusal::Size:refusal.kind=StillPreflightKind::Size;break;
        case WpdStillStateRefusal::RecordingMedia:refusal.kind=StillPreflightKind::RecordingMedia;break;
        case WpdStillStateRefusal::NotSettled:refusal.kind=StillPreflightKind::NotSettled;break;
        case WpdStillStateRefusal::NotReady:refusal.kind=StillPreflightKind::NotReady;break;
        case WpdStillStateRefusal::LiveViewOff:refusal.kind=StillPreflightKind::LiveViewOff;break;
        }
    }
    return refusal;
}
// The log line for one preflight read (#430): the number of 0x90C7 reads, the code and count of
// every notice they returned, whether the capture profile was refreshed, and how it ended.
// `stage` is "check" for the read-only preflight and "recheck" for the one before the exposure.
// #426: ` ready_a002=1` is added at the end only when a readiness query of the read was answered "out of focus" and taken as "not busy"
// (a channel whose Live View is expected on, before any shutter). A read on today's channel never has it, so its line is unchanged.
inline std::string DescribeWpdStillPreflightEvents(const char* stage,const WpdStillPreflightRecord& record,const WpdStillRefusal* refusal){
    return std::string("preflight_events stage=")+stage+" polls="+std::to_string(record.polls)+" codes="+record.codes.Describe()+
        " refresh="+(record.refresh?"1":"0")+" result="+(refusal?"refused":"ready")+
        " refused_code="+(refusal && refusal->event_code?WpdStillEventCodeText(*refusal->event_code):std::string("none"))+
        " kind="+(refusal?StillPreflightKindText(refusal->kind):"none")+
        (record.focus_answer_tolerated?" ready_a002=1":"");
}
// Recheck the capture state of a body that is about to be exposed. OutOfFocus is
// typed so the UI can tell it from a generic refusal.
template<class Channel>
inline StillPairPrepared PrepareWpdStillRun(WpdStillCaptureRunCore<Channel>& run,WpdStillPreflightRecord* record=nullptr,WpdStillRefusal* refusal=nullptr){
    StillPairPrepared prepared;
    try{run.Preflight(record);prepared.ready=true;}
    catch(const WpdStillOutOfFocus& error){prepared.error=error.what();prepared.out_of_focus=true;if(refusal)*refusal=ClassifyWpdStillRefusal(error);}
    catch(const std::exception& error){prepared.error=error.what();if(refusal)*refusal=ClassifyWpdStillRefusal(error);}
    catch(...){prepared.error="unknown exposure preflight failure";}
    return prepared;
}
// Send the one shutter. `Uncertain` is reported only when the command reached
// the transport (CaptureAttempted); an admission refusal is NotSent.
template<class Channel>
inline StillShutterOutcome SendWpdStillShutter(WpdStillCaptureRunCore<Channel>& run){
    StillShutterOutcome outcome;
    try{run.Shutter();outcome.state=StillShutterState::Sent;}
    catch(const std::exception& error){outcome.error=error.what();}
    catch(...){outcome.error="unknown shutter failure";}
    if(outcome.state!=StillShutterState::Sent && run.ShutterAttempted())outcome.state=StillShutterState::Uncertain;
    if(const auto at=run.ShutterDispatchedAt())outcome.dispatched_at=*at;
    return outcome;
}

// What WpdProductStillChannel::LiveStatusSeen answers before the channel read the Live View state (or when the last read of it was not one
// byte). The state itself is 0 (off) or 1 (on).
inline constexpr std::uint8_t kWpdStillLiveStatusNotRead{0xff};

// A camera-bound send function belongs to the caller's one serialized session.
// The caller checks identity at open and retains the lease through Close.
class WpdProductStillChannel final : public WpdLiveViewCommandChannel {
public:
    using Send = std::function<WpdLiveViewExchange(IPortableDeviceValues*)>;
    using Admission = std::function<bool()>;

    // `command_sent` (#466), when given, is set to true just before the first command that can change what the body reports is handed to
    // the transport: the read of its notices, the shutter, the read of an image's information or of the image. It is owned by the caller and
    // outlives the channel, so that a capture which ended by an exception can still tell whether it sent such a command to this body.
    // Reads of a property, the readiness query and the closing of a transfer do not set it.
    // `live_expected_on` (#426): the session is a Live session that stays open, so the body's Live View is on for the whole capture. The
    // capture core asks for it (LiveViewExpectedOn) and then requires the Live View state 1 where today's capture requires 0, and takes the
    // answer "out of focus" to a readiness query as explained at WpdStillFocusAnswerIsNotBusy. The channel sends nothing more and nothing
    // else for it: the gate, the requests and their order are the same. False (the default) is today's channel in every respect.
    WpdProductStillChannel(ProductCaptureSession session, Send exchange, Admission may_continue,
        Admission may_cleanup, std::span<const unsigned char> preflight_media = {}, std::atomic<bool>* command_sent = nullptr,
        bool live_expected_on = false)
        : gate_(session), exchange_(std::move(exchange)), may_continue_(std::move(may_continue)),
          may_cleanup_(std::move(may_cleanup)), preflight_media_(preflight_media.begin(), preflight_media.end()),
          command_sent_(command_sent), live_expected_on_(live_expected_on) {
        if (!exchange_ || !may_continue_ || !may_cleanup_) throw std::invalid_argument("missing capture admission or transport");
    }

    [[nodiscard]] bool CaptureAttempted() const { return gate_.ShutterAttempted(); }
    [[nodiscard]] bool CaptureConfirmed() const { return gate_.ShutterConfirmed(); }
    [[nodiscard]] bool CardImageReported() const { return gate_.CardImageReported(); }
    [[nodiscard]] bool PreShutterObjectReported() const { return gate_.PreShutterObjectReported(); }
    [[nodiscard]] bool AdditionalObjectReported() const { return gate_.AdditionalObjectReported(); }
    [[nodiscard]] auto ShutterDispatchedAt() const { return shutter_dispatched_at_; }
    // Whether this channel handed a command that can change what the body reports to the transport (see the constructor). Read by the
    // capture core to tell a run that sent nothing from one that may have consumed a notice.
    [[nodiscard]] bool ConsequentialCommandSent() const { return consequential_sent_; }
    // Whether the body's Live View is expected to be on for this capture (see the constructor).
    [[nodiscard]] bool LiveViewExpectedOn() const { return live_expected_on_; }
    // The Live View state as the body last answered it to this channel (0 off, 1 on, or whatever single byte it sent), by the check's read
    // or by ReadCaptureSetting; kWpdStillLiveStatusNotRead before any such read. For the log: no decision reads it.
    [[nodiscard]] std::uint8_t LiveStatusSeen() const { return live_status_seen_; }

    WpdLiveViewCommandResult Ready() {
        auto request = BuildWpdProductCaptureRequest(ProductCaptureOperation::DeviceReady);
        const auto reply = Dispatch(request.Get());
        return InspectWpdLiveViewCommand(reply.status, reply.results.Get(), true);
    }

    void ShutterOnce() {
        auto request = BuildWpdProductCaptureRequest(ProductCaptureOperation::Shutter);
        if (!gate_.ArmShutterOnce(preflight_media_)) throw std::runtime_error("capture media or shutter admission refused");
        NoteConsequentialCommand();
        const auto reply = Dispatch(request.Get());
        if (!InspectWpdLiveViewCommand(reply.status, reply.results.Get(), true).Ok()) {
            throw std::runtime_error("still shutter completion unconfirmed; not retried");
        }
    }

    void AuthorizeObject(const WpdStillEventLedger& ledger) {
        const auto handle = ledger.Handle();
        if (!handle || !gate_.AuthorizeObject(*handle)) throw std::runtime_error("still object attribution not established");
        handle_ = *handle;
    }

    [[nodiscard]] std::vector<unsigned char> ReadCaptureSetting(std::uint32_t code) {
        const auto limit = ProductCapturePayloadLimit(ProductCaptureOperation::ReadProperty, code);
        if (!limit) throw std::invalid_argument("capture property is outside the table");
        auto bytes = ReadPayload(ProductCaptureOperation::ReadProperty, code, limit, {});
        if (code == kLiveStatusCode) {
            NoteLiveStatus(bytes);
            if (live_expected_on_) {
                // #426: with Live View expected on, the only accepted state is 1. The value handed to the settings and approval records
                // is the byte 0, the one that today's capture reads at this place, so that those records stay byte-equal whichever way
                // the capture was taken. What the body really answered is LiveStatusSeen. A single byte other than 1 is the body's own
                // state (Live View went off after the read before this one) and is refused with its kind, as that read refuses it.
                if (bytes.size() != 1) throw std::runtime_error("capture setting value refused");
                if (bytes.front() != 1) throw WpdStillStateRefused(WpdStillStateRefusal::LiveViewOff, "capture requires Live View on");
                return std::vector<unsigned char>{static_cast<unsigned char>(0)};
            }
        }
        if (!ProductCapturePropertyDataAllowed(code, bytes)) throw std::runtime_error("capture setting value refused");
        return bytes;
    }

    [[nodiscard]] std::vector<unsigned char> Read(WpdStillOperation operation, std::uint64_t cap,
        const std::function<void(std::span<const unsigned char>)>& partial_sink = {}) {
        using Op = ProductCaptureOperation;
        switch (operation) {
        case WpdStillOperation::LiveStatus: {
            auto bytes = ReadPayload(Op::ReadProperty, kLiveStatusCode, cap, {});
            NoteLiveStatus(bytes);
            return bytes;
        }
        case WpdStillOperation::ImageQuality: return ReadPayload(Op::ReadProperty, 0x5004u, cap, {});
        case WpdStillOperation::ImageSize: return ReadPayload(Op::ReadProperty, 0x5003u, cap, {});
        case WpdStillOperation::RecordingMedia: return ReadPayload(Op::ReadProperty, kProductCaptureRecordingMediaCode, cap, {});
        case WpdStillOperation::Events: return ReadPayload(Op::ReadEvents, 0, cap, {});
        case WpdStillOperation::ObjectInfo: return ReadPayload(Op::ReadObjectInfo, handle_, cap, {});
        case WpdStillOperation::Object: return ReadPayload(Op::ReadObject, handle_, cap, partial_sink);
        default: throw std::invalid_argument("not a capture read operation");
        }
    }

private:
    static constexpr std::uint32_t kLiveStatusCode = 0xd1a2u;

    void NoteConsequentialCommand() {
        consequential_sent_ = true;
        if (command_sent_) command_sent_->store(true);
    }

    void NoteLiveStatus(std::span<const unsigned char> bytes) {
        live_status_seen_ = bytes.size() == 1 ? bytes.front() : kWpdStillLiveStatusNotRead;
    }

    std::vector<unsigned char> ReadPayload(ProductCaptureOperation operation, std::uint32_t parameter, std::uint64_t cap,
        const std::function<void(std::span<const unsigned char>)>& partial_sink) {
        if (operation != ProductCaptureOperation::ReadProperty) NoteConsequentialCommand();
        WpdLiveViewTransferOptions options;
        options.may_continue = may_continue_;
        options.may_cleanup = may_cleanup_;
        options.purpose = WpdPayloadPurpose::StillImage;
        options.max_payload_bytes = std::min(cap, ProductCapturePayloadLimit(operation, parameter));
        options.on_chunk = partial_sink;
        options.begin_request = [&] { return BuildWpdProductCaptureRequest(operation, parameter); };
        auto result = ReadWpdLiveViewPayload(*this, options);
        if (!result.Ok()) throw std::runtime_error("still data transfer failed: " + std::to_string(static_cast<int>(result.error)));
        return std::move(result.payload);
    }

    WpdLiveViewExchange Dispatch(IPortableDeviceValues* request) override {
        try {
            GUID category{};
            DWORD id{};
            const bool has_key = ProductLiveGuid(request, WPD_PROPERTY_COMMON_COMMAND_CATEGORY, category) &&
                ProductLiveUnsigned32(request, WPD_PROPERTY_COMMON_COMMAND_ID, id);
            const PROPERTYKEY key{category, id};
            const bool cleanup = has_key && IsEqualPropertyKey(key, WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER);
            if (!gate_.Admit(request, may_cleanup_() && (cleanup || may_continue_()))) {
                throw std::runtime_error("capture command not admitted");
            }
        } catch (...) {
            (void)gate_.Admit(nullptr, false);
            throw;
        }
        if (gate_.ShutterAttempted() && !shutter_dispatched_at_) shutter_dispatched_at_ = std::chrono::steady_clock::now();
        try {
            auto reply = exchange_(request);
            gate_.Observe(reply);
            // A completed event reply can close the gate. Preserve its bytes
            // so the capture ledger still reports the specific hold reasons.
            return reply;
        } catch (...) {
            gate_.TransportFailed();
            throw;
        }
    }

    WpdProductCaptureGate gate_;
    Send exchange_;
    Admission may_continue_;
    Admission may_cleanup_;
    std::vector<unsigned char> preflight_media_;
    std::optional<std::chrono::steady_clock::time_point> shutter_dispatched_at_;
    std::uint32_t handle_{};
    std::atomic<bool>* command_sent_{};
    bool consequential_sent_{};
    bool live_expected_on_{};
    std::uint8_t live_status_seen_{kWpdStillLiveStatusNotRead};
};
}
