#pragma once
// Camera-local worker state of the focus press on the product Live View path. Read by the product Agent only in the build with
// A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON (cmake/a0_wpd_camera_agent_isolation.cmake). In the standard build no file of the Agent reads it.
//
// One turn belongs to one opened camera whose identity was checked: it is a member of that camera and ends with it. A new Live View run
// makes new cameras and new turns; a camera of a run that ended is retired and never reached again.
//
// The order of one press:
//   the pipe thread, under the session's lock:  Reserve (fresh frame, no frame transfer, nothing else pending, no capture, no writer)
//   the camera's worker, between two frames:    RunReserved: recheck, DeviceReady, focus mode, arm, send, DeviceReady
//   the camera's one send port, under its I/O lock, immediately before its one SendCommand:  WpdProductLiveGate::AdmitFocus
// The worker holds the turn from before the BEGIN of a frame to its END (BeginFrame / EndFrame), so a press never runs inside a transfer.
// It gives the turn back as soon as the END is confirmed, before the decode: a press made while the frame is decoded is reserved, and runs
// between this frame and the next.
#include "a0/phase0/experimental/live_focus_operation.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include <concepts>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace a0::phase0::experimental {
inline constexpr std::chrono::seconds kProductLiveFocusFreshFrame{2};
inline constexpr std::chrono::seconds kProductLiveFocusDeadline{10};

// What the state of one camera says about its turn, read under the turn's lock in one piece.
struct ProductLiveFocusSnapshot {
    bool fresh{};    // a frame was decoded less than kProductLiveFocusFreshFrame ago
    bool busy{};     // a press is reserved or running, or the turn was retired
    bool running{};  // a press is reserved or running
    bool retired{};
    std::optional<LiveFocusAction> action;   // the press that runs, or the last one
    std::optional<LiveFocusOutcome> outcome; // the result of the last press of this turn
};

class ProductLiveFocusTurn final {
public:
    using Clock = WpdProductLiveGate::Clock;
    explicit ProductLiveFocusTurn(WpdProductLiveGate& gate) : gate_(gate) {}
    ProductLiveFocusTurn(const ProductLiveFocusTurn&) = delete;
    ProductLiveFocusTurn& operator=(const ProductLiveFocusTurn&) = delete;
    // The worker holds this lane across the entire frame transfer, including END.
    bool BeginFrame() {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Idle) return false;
        phase_ = Phase::Frame;
        return true;
    }
    // The worker gives the lane back: right after the END of the frame was confirmed (before the decode, which sends nothing), or when
    // the transfer failed. `decoded` is the time of a frame that was decoded, when there is one.
    void EndFrame(std::optional<Clock::time_point> decoded) {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Frame) return;
        if (decoded) last_frame_ = *decoded;
        phase_ = Phase::Idle;
    }
    // The frame whose transfer ended was decoded at `decoded`: a press can be reserved while the newest decoded frame is fresh.
    void FrameDecoded(Clock::time_point decoded) {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Retired) last_frame_ = decoded;
    }
    // Called under the same session lock as the capture and settings decisions. Stop is sticky.
    bool Reserve(LiveFocusAction action, bool capture, bool writing, Clock::time_point now) {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Idle || capture || writing || !ValidLiveFocusAction(action) || !FreshLocked(now)) return false;
        phase_ = Phase::Pending;
        action_ = action;
        last_action_ = action;
        last_.reset();
        deadline_ = now + kProductLiveFocusDeadline;
        return true;
    }
    bool Busy() const {
        std::lock_guard lock(mutex_);
        return BusyLocked();
    }
    bool Retired() const {
        std::lock_guard lock(mutex_);
        return phase_ == Phase::Retired;
    }
    ProductLiveFocusSnapshot View(Clock::time_point now) const {
        std::lock_guard lock(mutex_);
        ProductLiveFocusSnapshot snapshot;
        snapshot.fresh = FreshLocked(now);
        snapshot.busy = BusyLocked();
        snapshot.retired = phase_ == Phase::Retired;
        snapshot.running = snapshot.busy && !snapshot.retired;
        snapshot.action = last_action_;
        snapshot.outcome = last_;
        return snapshot;
    }
    // Camera switch, stop and end: the turn is discarded. A press that waits is dropped and nothing is reserved again.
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
            if (now >= deadline_ || !FreshLocked(now)) {
                phase_ = Phase::Idle;
                last_ = LiveFocusOutcome{LiveFocusResult::Stopped};
                return last_;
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
            // RunLiveFocus ends a failure before the drive as Stopped and a failure after it as Uncertain; anything that still escapes
            // is not known to be before the drive, and is uncertain.
            result = {LiveFocusResult::Uncertain};
        }
        if (result.result == LiveFocusResult::Uncertain) stop_pair();
        {
            std::lock_guard lock(mutex_);
            worker_ = {};
            last_ = result;
            if (result.result == LiveFocusResult::Uncertain) phase_ = Phase::Retired;
            else if (phase_ != Phase::Retired) phase_ = Phase::Idle;
        }
        return result;
    }
private:
    friend class WpdProductLiveGate;
    enum class Phase { Idle, Frame, Pending, Checking, Armed, Consumed, Retired };
    bool BusyLocked() const {
        return phase_ == Phase::Pending || phase_ == Phase::Checking || phase_ == Phase::Armed ||
            phase_ == Phase::Consumed || phase_ == Phase::Retired;
    }
    bool FreshLocked(Clock::time_point now) const {
        return last_frame_ && now >= *last_frame_ && now - *last_frame_ < kProductLiveFocusFreshFrame;
    }
    mutable std::mutex mutex_;
    WpdProductLiveGate& gate_;
    Phase phase_{Phase::Idle};
    LiveFocusAction action_{LiveFocusAction::AutoFocus};
    std::optional<LiveFocusAction> last_action_;
    std::optional<LiveFocusOutcome> last_;
    std::optional<Clock::time_point> last_frame_;
    Clock::time_point deadline_{};
    std::thread::id worker_;
};

// The view of a turn whose last press ended with a result that is not known (which retired the turn and stopped both cameras), or nothing.
// The focus row shows it after the cameras stopped, until the end is acknowledged or a new Live view starts, so that the operator sees
// why both stopped. A turn that a stop or the end retired, or whose press ended otherwise, gives nothing.
inline std::optional<ProductLiveFocusSnapshot> ProductLiveFocusUncertainView(const ProductLiveFocusTurn& turn,
    ProductLiveFocusTurn::Clock::time_point now) {
    auto view = turn.View(now);
    if (!view.retired || !view.outcome || view.outcome->result != LiveFocusResult::Uncertain) return std::nullopt;
    return view;
}

// What the camera's worker gives the turn. A camera of the product Agent and the camera-free tests implement it alike.
//   Ready(deadline)            DeviceReady until it is not busy; empty when stopping or the deadline passed (throws when it fails)
//   ReadMode(deadline)         reads the focus mode word (0xD061) through the ordinary property read of the gate
//   Drive(request, deadline)   the one send port with the turn: empty when the port refused before sending, else the reply
//   StopPair()                 the common stop flag of both cameras, and the failure of this one; nothing restarts by itself
template<class Worker>
concept ProductLiveFocusWorker = requires(Worker& worker, WpdValues request, WpdProductLiveGate::Clock::time_point deadline) {
    { worker.FocusReady(deadline) } -> std::same_as<std::optional<DWORD>>;
    { worker.FocusMode(deadline) } -> std::convertible_to<DWORD>;
    { worker.FocusDrive(std::move(request), deadline) } -> std::same_as<std::optional<WpdLiveViewCommandResult>>;
    worker.FocusStopPair();
    { worker.FocusStopping() } -> std::convertible_to<bool>;
};

// The whole work of a camera between two frames: a press that was reserved runs, then the worker takes the turn for the next frame
// before its BEGIN. A press reserved after the run and before the frame runs first (the frame waits). The loop ends when the frame was
// taken, when the pair stops, or when the turn was retired. It is bounded: a press can only be reserved while the last frame is fresh.
template<ProductLiveFocusWorker Worker>
bool ProductLiveFocusBetweenFrames(ProductLiveFocusTurn& turn, Worker& worker) {
    for (;;) {
        (void)turn.RunReserved(
            [&](WpdProductLiveGate::Clock::time_point deadline) { return worker.FocusReady(deadline); },
            [&](WpdProductLiveGate::Clock::time_point deadline) { return static_cast<DWORD>(worker.FocusMode(deadline)); },
            [&](WpdValues request, WpdProductLiveGate::Clock::time_point deadline) {
                return worker.FocusDrive(std::move(request), deadline);
            },
            [&] { worker.FocusStopPair(); });
        if (worker.FocusStopping() || turn.Retired()) return false;
        if (turn.BeginFrame()) return true;
    }
}

// This is the only focus command comparison at the product send boundary. Every field is read
// at its actual type. A malformed request also spends this press. No pipe field supplies a number.
// The source check of the focus build (tests/wpd_camera_agent_source_tests.cmake) compares the whole body of this function, as the
// compiler sees it, with a fixed text. The body therefore uses no macro: HRESULT{} is S_OK, and the command key is compared field by
// field instead of through IsEqualPropertyKey. Change the body and that text together.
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
    if (request->GetCount(&fields) != HRESULT{} || fields != 4 ||
        !ProductLiveGuid(request, WPD_PROPERTY_COMMON_COMMAND_CATEGORY, category) ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_COMMON_COMMAND_ID, id) ||
        category != WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.fmtid ||
        id != WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.pid ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode) ||
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &args) != HRESULT{} ||
        !args || args->GetCount(&count) != HRESULT{}) return refuse();
    if (turn.action_ == LiveFocusAction::AutoFocus) {
        if (opcode != 0x90c1 || count != 0) return refuse();
    } else {
        if (opcode != 0x9204 || count != 2) return refuse();
        const DWORD expected[]{turn.action_ == LiveFocusAction::Near ? 1U : 2U, LiveFineFocusSteps};
        for (DWORD i = 0; i < 2; ++i) {
            PROPVARIANT arg{};
            const bool ok = args->GetAt(i, &arg) == HRESULT{} && arg.vt == VT_UI4 && arg.ulVal == expected[i];
            PropVariantClear(&arg);
            if (!ok) return refuse();
        }
    }
    ++admitted_;
    state_ = State::ExecutePending;
    return true;
}
}
