#pragma once
// Camera-local worker state for the focus candidate. The product's live send port stays closed
// until the restricted command sites, worker integration and agreement tests have passed review.
#include "a0/phase0/experimental/live_focus_operation.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include <mutex>
#include <thread>
#include <utility>

namespace a0::phase0::experimental {
class ProductLiveFocusTurn final {
public:
    using Clock = WpdProductLiveGate::Clock;
    explicit ProductLiveFocusTurn(WpdProductLiveGate& gate) : gate_(gate) {}
    // The worker holds this lane across the entire frame transfer, including END.
    bool BeginFrame() {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Idle) return false;
        phase_ = Phase::Frame;
        return true;
    }
    void EndFrame(std::optional<Clock::time_point> decoded) {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Frame) return;
        if (decoded) last_frame_ = *decoded;
        phase_ = Phase::Idle;
    }
    // Called under the same session lock as the capture and settings decisions. Stop is sticky.
    bool Reserve(LiveFocusAction action, bool capture, bool writing, Clock::time_point now) {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Idle || capture || writing || !ValidLiveFocusAction(action) ||
            !last_frame_ || now < *last_frame_ || now - *last_frame_ >= std::chrono::seconds(2)) return false;
        phase_ = Phase::Pending;
        action_ = action;
        deadline_ = now + std::chrono::seconds(10);
        return true;
    }
    bool Busy() const {
        std::lock_guard lock(mutex_);
        return phase_ == Phase::Pending || phase_ == Phase::Checking || phase_ == Phase::Armed ||
            phase_ == Phase::Consumed || phase_ == Phase::Retired;
    }
    void Retire() {
        std::lock_guard lock(mutex_);
        phase_ = Phase::Retired;
    }
    // The target's worker calls this between frames. send uses the camera's sole send port:
    // under the I/O lock it must call gate.AdmitFocus(*this,request,now) immediately before sending.
    template<class Ready, class ReadMode, class Send, class StopPair>
    std::optional<LiveFocusOutcome> RunReserved(Ready ready, ReadMode read_mode, Send send, StopPair stop_pair) {
        LiveFocusAction action;
        Clock::time_point deadline;
        {
            std::lock_guard lock(mutex_);
            if (phase_ != Phase::Pending) return {};
            const auto now = Clock::now();
            if (!last_frame_ || now < *last_frame_ || now >= deadline_ || now - *last_frame_ >= std::chrono::seconds(2)) {
                phase_ = Phase::Idle;
                return LiveFocusOutcome{LiveFocusResult::Stopped};
            }
            phase_ = Phase::Checking;
            worker_ = std::this_thread::get_id();
            action = action_;
            deadline = deadline_;
        }
        const auto arm = [&] {
            std::lock_guard lock(mutex_);
            if (phase_ != Phase::Checking || Clock::now() >= deadline) return false;
            phase_ = Phase::Armed;
            return true;
        };
        LiveFocusOutcome result{LiveFocusResult::Stopped};
        try {
            result = RunLiveFocus(action, [&]() -> std::optional<DWORD> {
                {
                    std::lock_guard lock(mutex_);
                    if (phase_ == Phase::Retired || Clock::now() >= deadline) return {};
                }
                return ready(deadline);
            }, [&] { return read_mode(deadline); },
                arm, [&](LiveFocusAction fixed) { return send(BuildLiveFocusRequest(fixed), deadline); });
        } catch (...) {
            // A preflight transport error can leave a live transfer uncertain even before a drive.
            result = {LiveFocusResult::Uncertain};
        }
        if (result.result == LiveFocusResult::Uncertain) stop_pair();
        {
            std::lock_guard lock(mutex_);
            worker_ = {};
            if (result.result == LiveFocusResult::Uncertain) phase_ = Phase::Retired;
            else if (phase_ != Phase::Retired) phase_ = Phase::Idle;
        }
        return result;
    }
private:
    friend class WpdProductLiveGate;
    enum class Phase { Idle, Frame, Pending, Checking, Armed, Consumed, Retired };
    mutable std::mutex mutex_;
    WpdProductLiveGate& gate_;
    Phase phase_{Phase::Idle};
    LiveFocusAction action_{LiveFocusAction::AutoFocus};
    std::optional<Clock::time_point> last_frame_;
    Clock::time_point deadline_{};
    std::thread::id worker_;
};

// This is the only focus command comparison at the product send boundary. Every field is read
// at its actual type. A malformed request also spends this press. No pipe field supplies a number.
inline bool WpdProductLiveGate::AdmitFocus(ProductLiveFocusTurn& turn, IPortableDeviceValues* request, Clock::time_point now) {
    const auto refuse = [this] { ++rejected_; return false; };
    std::lock_guard lock(turn.mutex_);
    if (&turn.gate_ != this || turn.phase_ != ProductLiveFocusTurn::Phase::Armed ||
        turn.worker_ != std::this_thread::get_id()) return refuse();
    turn.phase_ = ProductLiveFocusTurn::Phase::Consumed;
    if (state_ != State::Idle || !started_ || stopped_ || failed_ || now >= turn.deadline_ || !request) return refuse();
    DWORD fields{}, id{}, opcode{}, count{};
    GUID category{};
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
    if (request->GetCount(&fields) != S_OK || fields != 4 ||
        !ProductLiveGuid(request, WPD_PROPERTY_COMMON_COMMAND_CATEGORY, category) ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_COMMON_COMMAND_ID, id) ||
        !IsEqualPropertyKey((PROPERTYKEY{category, id}), WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE) ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode) ||
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &args) != S_OK ||
        !args || args->GetCount(&count) != S_OK) return refuse();
    if (turn.action_ == LiveFocusAction::AutoFocus) {
        if (opcode != 0x90c1 || count != 0) return refuse();
    } else {
        if (opcode != 0x9204 || count != 2) return refuse();
        const DWORD expected[]{turn.action_ == LiveFocusAction::Near ? 1U : 2U, LiveFineFocusSteps};
        for (DWORD i = 0; i < 2; ++i) {
            PROPVARIANT arg{};
            const bool ok = args->GetAt(i, &arg) == S_OK && arg.vt == VT_UI4 && arg.ulVal == expected[i];
            PropVariantClear(&arg);
            if (!ok) return refuse();
        }
    }
    ++admitted_;
    state_ = State::ExecutePending;
    return true;
}
}
