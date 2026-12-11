#pragma once
// Camera-local worker state of the focus press on the product Live View path. Read by the product Agent only in the build with
// A0_BUILD_WPD_CAMERA_AGENT_LIVE_FOCUS=ON (cmake/a0_wpd_camera_agent_isolation.cmake). In the standard build no file of the Agent reads it.
//
// One turn belongs to one opened camera whose identity was checked: it is a member of that camera and ends with it. A new Live View run
// makes new cameras and new turns; a camera of a run that ended is retired and never reached again.
//
// The order of one press:
//   the pipe thread, under the session's lock:  Reserve (fresh frame, nothing else pending or waiting, no capture, no writer); it never
//                                               waits: during a frame transfer it only notes that the press waits for that frame's end
//   the camera's worker, at the END of a frame: the press that waits for it becomes pending (TransferEnded), or is dropped
//   the camera's worker, between two frames:    RunReserved: recheck, DeviceReady, focus mode, arm, send, DeviceReady
//   the camera's one send port, under its I/O lock, immediately before its one SendCommand:  WpdProductLiveGate::AdmitFocus
// The worker holds the turn from before the BEGIN of a frame to its END (BeginFrame / TransferEnded or EndFrame), so a press never runs
// inside a transfer. A press made during a transfer waits for the END of that frame only: it runs between that frame and the next when
// the frame ended with its END confirmed within kProductLiveFocusFrameWait of the press, and is dropped (nothing sent, not carried to a
// later frame) when the transfer failed, the pair stopped, the turn was retired or the wait was longer. While it waits the turn is busy.
//
// The same reservation also carries the move of the AF frame (ReserveAfArea, RunAfAreaReservation, WpdProductLiveGate::AdmitAfArea). Those
// three are declared here and defined in wpd_product_live_af_area.hpp, which only the build with that move reads. RunReserved never runs
// a reservation of that kind; the worker of that build runs it first, between two frames (AfAreaBetweenFrames).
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
// The longest a press made during a frame transfer waits for the END of that frame.
inline constexpr std::chrono::milliseconds kProductLiveFocusFrameWait{300};
// The longest after the press that moved the AF frame that the second press of a double click on the merged picture (#442) is taken.
inline constexpr std::chrono::seconds kProductLiveAfAreaFollowWindow{2};

// The position of an AF frame move, in the coordinate space of the frame header of the camera: the size of that space travels with it.
struct ProductLiveAfAreaSpot {
    unsigned x{}, y{}, width{}, height{};
};
// How an AF frame move ended. NotSent: nothing reached the camera. Refused: the camera answered with a refusal code. Uncertain: the camera
// may or may not have moved the frame; the turn is retired.
enum class ProductLiveAfAreaEnd { NotSent, Placed, Refused, Uncertain };
// What the second press of a double click on the merged picture (#442) came to for one camera's turn. Chained: the move of the AF frame is
// reserved or runs, and the AF press follows it when it is placed. Reserved: the move was placed already and the AF press is reserved now.
// Refused: nothing changes.
enum class ProductLiveAfAreaFollow { Chained, Reserved, Refused };

// What the state of one camera says about its turn, read under the turn's lock in one piece.
struct ProductLiveFocusSnapshot {
    bool fresh{};    // a frame was decoded less than kProductLiveFocusFreshFrame ago
    bool busy{};     // a press is reserved or running, or the turn was retired
    bool running{};  // a press is reserved or running
    bool retired{};
    std::optional<LiveFocusAction> action;   // the press that runs, or the last one
    std::optional<LiveFocusOutcome> outcome; // the result of the last press of this turn
    bool af_area{};                          // the press that is reserved or running is the move of the AF frame
    std::optional<ProductLiveAfAreaEnd> af_end; // how the last move of the AF frame of this turn ended
    bool af_refused{};                       // the camera refused a move of the AF frame: this turn takes no more of them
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
    // The worker gives the lane back right after the END of the frame was confirmed (before the decode, which sends nothing). A press that
    // waits for this frame becomes pending and runs at the next BetweenFrames, when the wait was short enough.
    void TransferEnded() {
        std::lock_guard lock(mutex_);
        EndFrameLocked(true, Clock::now());
    }
    // The worker gives the lane back after a frame. `decoded` is the time of a frame that was decoded, when there is one: then the frame
    // ended properly (as TransferEnded). Without it the transfer failed, and a press that waits for this frame is dropped.
    void EndFrame(std::optional<Clock::time_point> decoded) {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Frame && phase_ != Phase::FrameWaiting) return;
        if (decoded) last_frame_ = *decoded;
        EndFrameLocked(decoded.has_value(), Clock::now());
    }
    // The frame whose transfer ended was decoded at `decoded`: a press can be reserved while the newest decoded frame is fresh.
    void FrameDecoded(Clock::time_point decoded) {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Retired) last_frame_ = decoded;
    }
    // Called under the same session lock as the capture and settings decisions. Stop is sticky. Never waits: during a frame transfer the
    // press is noted as waiting for the END of that frame (one per camera) and the answer comes at once. The deadline counts from here.
    bool Reserve(LiveFocusAction action, bool capture, bool writing, Clock::time_point now) {
        std::lock_guard lock(mutex_);
        if ((phase_ != Phase::Idle && phase_ != Phase::Frame) || capture || writing || !ValidLiveFocusAction(action) ||
            !FreshLocked(now)) return false;
        phase_ = phase_ == Phase::Frame ? Phase::FrameWaiting : Phase::Pending;
        kind_ = Kind::Focus;
        action_ = action;
        last_action_ = action;
        last_.reset();
        pressed_ = now;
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
        snapshot.af_area = snapshot.running && kind_ == Kind::AfArea;
        snapshot.af_end = af_end_;
        snapshot.af_refused = af_refused_;
        return snapshot;
    }
    // Camera switch, stop and end: the turn is discarded. A press that waits is dropped and nothing is reserved again.
    void Retire() {
        std::lock_guard lock(mutex_);
        phase_ = Phase::Retired;
        af_then_focus_ = false;
    }
    // The move of the AF frame. Declared here, defined in wpd_product_live_af_area.hpp: a build that does not read that header and calls
    // either of them does not link. ReserveAfArea takes the same one place as Reserve (the same conditions); RunAfAreaReservation
    // is called by the worker of that build between two frames. run(spot, deadline, arm) makes the move and returns how it ended; it calls
    // arm() once, right before the request is built. An exception that leaves run before the request was sent ends the move as NotSent.
    bool ReserveAfArea(const ProductLiveAfAreaSpot& spot, bool capture, bool writing, Clock::time_point now);
    template<class Run, class StopPair>
    std::optional<ProductLiveAfAreaEnd> RunAfAreaReservation(Run run, StopPair stop_pair);
    // The second press of a double click on the merged picture (#442): after the move of the AF frame that was pressed at `first_press`
    // (the time its ReserveAfArea was given), one AF press, and only once that move is placed. Declared here, defined in
    // wpd_product_live_af_area_follow.hpp, which only the build with that press reads: a build that does not read it and calls this does not
    // link. It takes only a move of this turn that was reserved by that press, within kProductLiveAfAreaFollowWindow of it, and only once
    // per move; it sends nothing itself (the AF press is run by RunReserved and admitted by AdmitFocus, as any other).
    ProductLiveAfAreaFollow FollowAfAreaWithFocus(Clock::time_point first_press, bool capture, bool writing, Clock::time_point now);
    // Whether the camera refused a move of the AF frame at some time in the life of this turn. After a refusal this turn takes no move of the
    // AF frame (ReserveAfArea says no) until the Live View starts again, which makes a new turn. AF, near and far are not affected.
    bool AfAreaRefused() const {
        std::lock_guard lock(mutex_);
        return af_refused_;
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
            if (kind_ != Kind::Focus) {
                // A move of the AF frame is run by the AF step of the worker, not here. A worker without that step would leave it pending and
                // the frames would wait for it for ever: it is dropped at its deadline, as the AF step drops it.
                if (Clock::now() >= deadline_) {
                    phase_ = Phase::Idle;
                    af_end_ = ProductLiveAfAreaEnd::NotSent;
                    af_then_focus_ = false;
                }
                return {};
            }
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
    // FrameWaiting: the worker holds the lane for a frame transfer and a press waits for the END of that frame.
    // ArmedAfArea is Armed for the move of the AF frame: AdmitFocus does not take it, and AdmitAfArea takes nothing else.
    enum class Phase { Idle, Frame, FrameWaiting, Pending, Checking, Armed, ArmedAfArea, Consumed, Retired };
    enum class Kind { Focus, AfArea };
    bool BusyLocked() const {
        return phase_ == Phase::FrameWaiting || phase_ == Phase::Pending || phase_ == Phase::Checking || phase_ == Phase::Armed ||
            phase_ == Phase::ArmedAfArea || phase_ == Phase::Consumed || phase_ == Phase::Retired;
    }
    // The end of a frame transfer. A press that waits for it becomes pending only when the frame ended properly, within
    // kProductLiveFocusFrameWait of the press and before its deadline; otherwise it is dropped as cancelled and nothing is sent.
    void EndFrameLocked(bool ended_properly, Clock::time_point now) {
        if (phase_ == Phase::Frame) {
            phase_ = Phase::Idle;
            return;
        }
        if (phase_ != Phase::FrameWaiting) return;
        if (ended_properly && now >= pressed_ && now - pressed_ <= kProductLiveFocusFrameWait && now < deadline_) {
            phase_ = Phase::Pending;
            return;
        }
        phase_ = Phase::Idle;
        if (kind_ == Kind::AfArea) {
            af_end_ = ProductLiveAfAreaEnd::NotSent;
            af_then_focus_ = false;
            return;
        }
        last_ = LiveFocusOutcome{LiveFocusResult::Stopped};
    }
    bool FreshLocked(Clock::time_point now) const {
        return last_frame_ && now >= *last_frame_ && now - *last_frame_ < kProductLiveFocusFreshFrame;
    }
    mutable std::mutex mutex_;
    WpdProductLiveGate& gate_;
    Phase phase_{Phase::Idle};
    Kind kind_{Kind::Focus};
    ProductLiveAfAreaSpot spot_;
    bool af_refused_{};
    std::optional<ProductLiveAfAreaEnd> af_end_;
    // The second press of a double click on the merged picture (#442) arrived while this move of the AF frame was reserved or ran: when it
    // ends placed and before follow_deadline_, the turn goes on to one AF press (RunAfAreaReservation). Lowered by every end of the move.
    // Only FollowAfAreaWithFocus (wpd_product_live_af_area_follow.hpp) raises it.
    bool af_then_focus_{};
    Clock::time_point follow_deadline_{};
    LiveFocusAction action_{LiveFocusAction::AutoFocus};
    std::optional<LiveFocusAction> last_action_;
    std::optional<LiveFocusOutcome> last_;
    std::optional<Clock::time_point> last_frame_;
    Clock::time_point pressed_{};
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
        // A worker with the move of the AF frame runs a reservation of that kind first: RunReserved does not run it.
        if constexpr (requires { worker.AfAreaBetweenFrames(); }) worker.AfAreaBetweenFrames();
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
