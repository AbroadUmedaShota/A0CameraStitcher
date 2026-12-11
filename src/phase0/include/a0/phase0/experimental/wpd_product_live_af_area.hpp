#pragma once
// The move of the AF frame on the product Live View path (#426): the one request that moves the frame, the comparison that admits
// it at the send boundary, the two functions of the focus turn that reserve and run it, and the worker step that gives the turn its parts.
// Read only by the build of the Agent with the AF frame move (src/phase0/agent_live_focus/on_af) and by the camera-free tests. The standard
// build and the build with the focus press alone read none of this file: they declare the three entrances (WpdProductLiveGate::AdmitAfArea,
// ProductLiveFocusTurn::ReserveAfArea and ::RunAfAreaReservation) and never call them.
//
// The press of one click (ReserveProductLiveAfAreaOn) is here too, so that a camera-free test runs the entrance of the session on a real
// camera: it reads the click as the development window does (the newest header of the camera converts it), reserves one move, or says that
// the click was taken and nothing is sent, or says that it cannot be taken. The record of the red mark, the result and the sentence of the
// last click (ProductLiveAfAreaRecord) is here as well, so that the camera and the tests share one rule for them.
//
// The reservation is the one place of the focus press (wpd_product_live_focus.hpp): a move of the AF frame and a focus press exclude each
// other. The turn runs it in the order of a focus press: reserve (fresh frame, nothing else pending, no capture, no settings write) ->
// pending at the next BetweenFrames -> checking -> armed (ArmedAfArea) -> the one admission at the send port (AdmitAfArea, which spends it) ->
// the one send. Nothing is sent twice for one click, nothing is sent in manual focus, and a result that is not known retires the turn and
// stops both cameras. A move is followed by an AF press only when a person's second press of a double click on the merged picture asked for
// it (#442, wpd_product_live_af_area_follow.hpp): then, and only when the move ended placed, the turn becomes one AF press at the end of
// RunAfAreaReservation (the one branch that reads af_then_focus_). Nothing else ever raises that flag.
//
// BuildLiveAfAreaRequest and WpdProductLiveGate::AdmitAfArea are the only two places that write the operation code of the move. Their
// bodies use no macro: HRESULT{} is S_OK. The source check of the build with the move compares them with fixed texts once they are written
// into it; change a body and that text together.
#include "a0/phase0/experimental/live_af_area_operation.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include <algorithm>
#include <concepts>
#include <cstdint>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace a0::phase0::experimental {
// The request that moves the AF frame to (x, y) in the coordinate space of the frame header: the command without a data phase with two
// 32 bit values. The camera answers it with the code of the body; AF is not started by it.
inline WpdValues BuildLiveAfAreaRequest(DWORD x, DWORD y) {
    auto request = BuildWpdLiveViewOperation(WpdLiveViewOperation::Start);
    if (request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, 0x9205) != HRESULT{}) throw std::runtime_error("af area opcode");
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> args;
    if (request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &args) != HRESULT{}) throw std::runtime_error("af area args");
    PROPVARIANT value{};
    value.vt = VT_UI4;
    value.ulVal = x;
    if (args->Add(&value) != HRESULT{}) throw std::runtime_error("af area x");
    value.ulVal = y;
    if (args->Add(&value) != HRESULT{}) throw std::runtime_error("af area y");
    return request;
}

// This is the only comparison of the move of the AF frame at the product send boundary. It admits one thing: the request of the turn that
// is armed for the move, made from the position of that reservation. Every field is read at its actual type. A request that is refused
// here still spends the reservation. No pipe field supplies a number: the two values are those of the reservation.
inline bool WpdProductLiveGate::AdmitAfArea(ProductLiveFocusTurn& turn, IPortableDeviceValues* request, Clock::time_point now) {
    const auto refuse = [this] { ++rejected_; return false; };
    std::lock_guard lock(turn.mutex_);
    if (&turn.gate_ != this || turn.phase_ != ProductLiveFocusTurn::Phase::ArmedAfArea ||
        turn.worker_ != std::this_thread::get_id()) return refuse();
    turn.phase_ = ProductLiveFocusTurn::Phase::Consumed;
    if (state_ != State::Idle || !started_ || stopped_ || failed_ || now >= turn.deadline_ || !request) return refuse();
    if (turn.spot_.width < 1 || turn.spot_.height < 1 || turn.spot_.x >= turn.spot_.width || turn.spot_.y >= turn.spot_.height) return refuse();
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
    if (opcode != 0x9205 || count != 2) return refuse();
    const DWORD expected[]{turn.spot_.x, turn.spot_.y};
    for (DWORD i = 0; i < 2; ++i) {
        PROPVARIANT arg{};
        const bool ok = args->GetAt(i, &arg) == HRESULT{} && arg.vt == VT_UI4 && arg.ulVal == expected[i];
        PropVariantClear(&arg);
        if (!ok) return refuse();
    }
    ++admitted_;
    state_ = State::ExecutePending;
    return true;
}

// The same conditions as the reservation of a focus press (Reserve), and a position that lies inside its own space.
inline bool ProductLiveFocusTurn::ReserveAfArea(const ProductLiveAfAreaSpot& spot, bool capture, bool writing, Clock::time_point now) {
    const auto fits = [](unsigned value) { return value >= 1 && value <= static_cast<unsigned>(D810AfMaxExtent); };
    std::lock_guard lock(mutex_);
    if (af_refused_) return false;
    if ((phase_ != Phase::Idle && phase_ != Phase::Frame) || capture || writing || !FreshLocked(now)) return false;
    if (!fits(spot.width) || !fits(spot.height) || spot.x >= spot.width || spot.y >= spot.height) return false;
    phase_ = phase_ == Phase::Frame ? Phase::FrameWaiting : Phase::Pending;
    kind_ = Kind::AfArea;
    spot_ = spot;
    af_end_.reset();
    af_then_focus_ = false;
    pressed_ = now;
    deadline_ = now + kProductLiveFocusDeadline;
    return true;
}

// The worker of the turn calls this between frames, in the place of the focus press. run(spot, deadline, arm) makes the move and says how
// it ended; arm() is the one step that readies the turn for the send. A reservation that is not pending, or that is a focus press, is
// not touched. An exception that leaves run is read from the turn: before the send was reached the move is NotSent, after it Uncertain.
template<class Run, class StopPair>
std::optional<ProductLiveAfAreaEnd> ProductLiveFocusTurn::RunAfAreaReservation(Run run, StopPair stop_pair) {
    ProductLiveAfAreaSpot spot;
    Clock::time_point deadline;
    {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Pending || kind_ != Kind::AfArea) return {};
        const auto now = Clock::now();
        if (now >= deadline_ || !FreshLocked(now)) {
            phase_ = Phase::Idle;
            af_end_ = ProductLiveAfAreaEnd::NotSent;
            af_then_focus_ = false;
            return af_end_;
        }
        phase_ = Phase::Checking;
        worker_ = std::this_thread::get_id();
        spot = spot_;
        deadline = deadline_;
    }
    const auto arm = [&] {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Checking || Clock::now() >= deadline) return false;
        phase_ = Phase::ArmedAfArea;
        return true;
    };
    auto end = ProductLiveAfAreaEnd::Uncertain;
    try {
        end = run(spot, deadline, arm);
    } catch (...) {
        std::lock_guard lock(mutex_);
        end = phase_ == Phase::Checking || phase_ == Phase::ArmedAfArea ? ProductLiveAfAreaEnd::NotSent : ProductLiveAfAreaEnd::Uncertain;
    }
    if (end == ProductLiveAfAreaEnd::Uncertain) stop_pair();
    {
        std::lock_guard lock(mutex_);
        worker_ = {};
        af_end_ = end;
        if (end == ProductLiveAfAreaEnd::Refused) af_refused_ = true;
        if (end == ProductLiveAfAreaEnd::Uncertain) phase_ = Phase::Retired;
        else if (phase_ != Phase::Retired) {
            // The one chain of the double click on the merged picture (#442): a move that ended placed, that the second press asked AF
            // to follow (af_then_focus_, which only FollowAfAreaWithFocus raises), within its time, becomes one AF press of this turn, with
            // no gap in which another press could be reserved. The AF press is run by RunReserved and admitted by AdmitFocus like any other.
            // Every other end goes idle. Nothing here sends.
            if (end == ProductLiveAfAreaEnd::Placed && af_then_focus_ && Clock::now() < follow_deadline_) {
                kind_ = Kind::Focus;
                action_ = LiveFocusAction::AutoFocus;
                last_action_ = LiveFocusAction::AutoFocus;
                last_.reset();
                deadline_ = follow_deadline_;
                phase_ = Phase::Pending;
            } else {
                phase_ = Phase::Idle;
            }
        }
        af_then_focus_ = false;
    }
    return end;
}

// The header of one decoded frame, with the number the camera counted it by and the size of its JPEG. `header` is empty when the words
// of that frame cannot be used (D810PreviewAfFrame).
struct ProductLiveAfAreaFrame {
    std::uint64_t number{};
    unsigned width{}, height{};
    std::optional<D810AfHeader> header;
    LiveAfClock::time_point at{};
};
// What a camera keeps about the AF frame, in one piece, for the session's part. `frame` is the usable header of the newest frame (else
// unknown, and `reject` says why), `request` the red mark of the last accepted click, `newest` the newest frame stored, `result` with `end`
// the last move and `notice` the sentence of the last click that was taken but sent nothing (empty when there is none), made at `notice_at`.
struct ProductLiveAfAreaKept {
    std::optional<D810AfHeader> frame;
    LiveAfClock::time_point frame_at{};
    D810AfReject reject{D810AfReject::ImageSize};
    std::optional<LiveAfMark> request;
    std::optional<ProductLiveAfAreaFrame> newest;
    std::optional<LiveAfResult> result;
    std::optional<ProductLiveAfAreaEnd> end;
    std::wstring notice;
    LiveAfClock::time_point notice_at{};
};

// What a click replaced when it was marked, so that a click that is not reserved puts it back.
struct ProductLiveAfAreaMarked {
    LiveAfMark mark;
    std::optional<LiveAfMark> request;
    std::optional<LiveAfResult> result;
    std::optional<ProductLiveAfAreaEnd> end;
    std::wstring notice;
    LiveAfClock::time_point notice_at{};
};

// The red mark, the result and the sentence of the last click of one camera. The owner guards it with its own lock. The order is that of
// the development window (DevPreviewCamera::ApplyAfPoint and HandleAfPointClick): the mark is set before the move is reserved and given
// back when it is not reserved; it stays only while the move is placed, so every other end of a move forgets it.
struct ProductLiveAfAreaRecord {
    std::optional<LiveAfMark> request;
    std::optional<LiveAfResult> result;
    std::optional<ProductLiveAfAreaEnd> end;
    std::wstring notice;
    LiveAfClock::time_point notice_at{};

    // The click is about to be reserved: its mark takes the place of the last one, and the result and the sentence of the move before are
    // not this click's.
    ProductLiveAfAreaMarked Mark(const LiveAfPoint& point, LiveAfClock::time_point now) {
        ProductLiveAfAreaMarked saved{LiveAfMark{point.x, point.y, point.width, point.height, now}, request, result, end, notice, notice_at};
        request = saved.mark;
        result.reset();
        end.reset();
        notice.clear();
        notice_at = {};
        return saved;
    }
    // The click was not reserved: what it replaced comes back. A result or a sentence that arrived since is left as it is.
    void Unmark(const ProductLiveAfAreaMarked& saved) {
        if (request && request->x == saved.mark.x && request->y == saved.mark.y && request->width == saved.mark.width &&
            request->height == saved.mark.height && request->at == saved.mark.at) {
            request = saved.request;
        }
        if (!result && !end && notice.empty()) {
            result = saved.result;
            end = saved.end;
            notice = saved.notice;
            notice_at = saved.notice_at;
        }
    }
    // The click was taken and nothing is sent: the sentence says so, from `at` on (the row shows it for LiveAfRequestShown, as it shows the
    // red mark, and the next click replaces it). A click on a header that is old or of another size also forgets the mark (the development
    // window forgets it when the move does not end placed); a click on an unknown header leaves it.
    void Notice(const std::wstring& text, bool forget_request, LiveAfClock::time_point at = LiveAfClock::now()) {
        notice = text;
        notice_at = at;
        if (forget_request) request.reset();
    }
    // The move ended with `how`: only a placed move keeps its red mark.
    void Finished(const LiveAfResult& value, ProductLiveAfAreaEnd how) {
        result = value;
        end = how;
        if (how != ProductLiveAfAreaEnd::Placed) request.reset();
    }
    // The move left without a result of the flow after its request may have been sent: its result is not known.
    void Uncertain() {
        if (!result || result->outcome != LiveAfOutcome::Uncertain) result = LiveAfResult{LiveAfOutcome::Uncertain};
        end = ProductLiveAfAreaEnd::Uncertain;
        request.reset();
    }
};

// Whether the red outline is shown: while the move runs, and after it was placed. A move that ended in any other way, or that was dropped
// before it ran (no end is kept for it), shows none, as the development window shows the mark of a placed move only.
inline bool ProductLiveAfAreaRequestShown(const ProductLiveAfAreaKept& kept, bool moving) {
    return kept.request && (moving || kept.end == ProductLiveAfAreaEnd::Placed);
}

// A rectangle of a picture of `width` x `height` pixels, cut to that picture: nothing when no pixel of it lies inside. The header's frame
// may reach past the edge of the JPEG (LiveAfFrameInJpeg does not cut it), and the answer to `afArea` only carries rectangles inside the frame.
inline std::optional<LiveAfRect> ProductLiveAfAreaClip(const std::optional<LiveAfRect>& rect, unsigned width, unsigned height) {
    if (!rect || rect->width < 1 || rect->height < 1) return std::nullopt;
    const long long left = std::max<long long>(rect->left, 0);
    const long long top = std::max<long long>(rect->top, 0);
    const long long right = std::min<long long>(static_cast<long long>(rect->left) + rect->width, width);
    const long long bottom = std::min<long long>(static_cast<long long>(rect->top) + rect->height, height);
    if (right <= left || bottom <= top) return std::nullopt;
    return LiveAfRect{static_cast<int>(left), static_cast<int>(top), static_cast<int>(right - left), static_cast<int>(bottom - top)};
}

// The fields of a MoveAfArea press as the pipe carried them: the frame that was clicked, its size and the clicked pixel of its JPEG. The
// number of the frame does not take part in the conversion: the development window converts a click with the newest header of the camera
// at the moment of the click, and so does the Agent.
struct ProductLiveAfAreaClick {
    std::uint32_t frame{}, width{}, height{}, x{}, y{};
};

enum class ProductLiveAfAreaClickKind {
    Position,      // the click is a position in the space of the newest header
    HeaderUnknown, // the newest frame has no usable header (the development window: "the position of the AF frame is unknown")
    Old,           // the click's picture is not the newest frame's size, or the newest header is older than LiveAfBoundsMaxAge (the flow's "old" sentence)
    Outside        // not a pixel of the picture, or no position can be made of it: the click is not taken
};
struct ProductLiveAfAreaClickReading {
    ProductLiveAfAreaClickKind kind{ProductLiveAfAreaClickKind::Outside};
    std::optional<ProductLiveAfAreaSpot> spot;       // Position only
    LiveAfNotSent not_sent{LiveAfNotSent::None};     // Old only: the reason the shared flow gives for the same state
};

// The click of the pipe, read the way the development window reads a click on its picture (HandleAfPointClick): the position is made with
// the header of the camera's newest frame, whatever frame the click names. `kept` is one snapshot of the camera (AfAreaView). The picture of
// the click must be that frame's JPEG (the same size), and the header must be younger than LiveAfBoundsMaxAge, which is the limit the shared
// flow gives a header again before it sends (LiveAfBoundsUsable); otherwise nothing can be sent for the click.
inline ProductLiveAfAreaClickReading ProductLiveAfAreaReadClick(const ProductLiveAfAreaKept& kept, unsigned width, unsigned height,
    std::uint32_t x, std::uint32_t y, LiveAfClock::time_point now) {
    ProductLiveAfAreaClickReading reading;
    if (width < 1 || height < 1 || x >= width || y >= height) return reading;
    const auto& frame = kept.newest;
    if (!frame || !frame->header) {
        reading.kind = ProductLiveAfAreaClickKind::HeaderUnknown;
        return reading;
    }
    if (frame->width != width || frame->height != height) {
        reading.kind = ProductLiveAfAreaClickKind::Old;
        reading.not_sent = LiveAfNotSent::BoundsChanged;
        return reading;
    }
    if (now < frame->at || now - frame->at >= LiveAfBoundsMaxAge) {
        reading.kind = ProductLiveAfAreaClickKind::Old;
        reading.not_sent = LiveAfNotSent::BoundsUnusable;
        return reading;
    }
    const auto point = LiveAfPointFromJpegPixel(width, height, static_cast<int>(x), static_cast<int>(y), *frame->header);
    if (!point) return reading;
    reading.kind = ProductLiveAfAreaClickKind::Position;
    reading.spot = ProductLiveAfAreaSpot{point->x, point->y, point->width, point->height};
    return reading;
}

// What the press of a click comes to. Reserved: one move is reserved and the camera's worker runs it between two frames. NotSent: the click
// was taken and answered by a sentence of the camera (its notice), nothing is reserved and nothing will be sent. Refused: the click cannot
// be taken (manual focus or a mode that is not AF-S or AF-F, a press or a move already reserved or running, a retired turn, the settings
// write lease unknown, a pixel outside the picture, or a reservation the turn does not take); nothing changes.
enum class ProductLiveAfAreaPress { Reserved, NotSent, Refused };

// One MoveAfArea press for `camera`, in the order of the development window: the conditions of the click, the reading of the click, the red
// mark, the reservation, and the mark given back when nothing was reserved. `mode` is the focus mode word that the camera read and `now` is
// read once by the caller. Nothing is sent here, and no path leaves a reservation behind except Reserved.
// The camera gives FocusTurn(), AfAreaView(), AfAreaMark(point, now), AfAreaUnmark(marked) and AfAreaNotice(text, forget_request).
template<class Camera>
ProductLiveAfAreaPress ReserveProductLiveAfAreaOn(Camera& camera, DWORD mode, const ProductLiveAfAreaClick& click, bool owns_writer_lease,
    LiveAfClock::time_point now) {
    if (!owns_writer_lease || AdmitLiveFocusMode(LiveFocusAction::AutoFocus, mode) != LiveFocusAdmission::Allow) return ProductLiveAfAreaPress::Refused;
    auto& turn = camera.FocusTurn();
    if (turn.View(now).busy) return ProductLiveAfAreaPress::Refused;
    // A camera that refused a move of the AF frame takes no more of them until its Live View starts again: nothing is marked, said or sent.
    if (turn.AfAreaRefused()) return ProductLiveAfAreaPress::Refused;
    const auto reading = ProductLiveAfAreaReadClick(camera.AfAreaView(), click.width, click.height, click.x, click.y, now);
    switch (reading.kind) {
    case ProductLiveAfAreaClickKind::HeaderUnknown:
        camera.AfAreaNotice(LiveAfHeaderUnknownText(), false);
        return ProductLiveAfAreaPress::NotSent;
    case ProductLiveAfAreaClickKind::Old:
        camera.AfAreaNotice(LiveAfResultText(LiveAfResult{LiveAfOutcome::NotSent, reading.not_sent}), true);
        return ProductLiveAfAreaPress::NotSent;
    case ProductLiveAfAreaClickKind::Outside: return ProductLiveAfAreaPress::Refused;
    case ProductLiveAfAreaClickKind::Position: break;
    }
    const auto& spot = *reading.spot;
    const auto saved = camera.AfAreaMark(LiveAfPoint{static_cast<std::uint16_t>(spot.x), static_cast<std::uint16_t>(spot.y),
        static_cast<std::uint16_t>(spot.width), static_cast<std::uint16_t>(spot.height)}, now);
    if (turn.ReserveAfArea(spot, false, !owns_writer_lease, now)) return ProductLiveAfAreaPress::Reserved;
    camera.AfAreaUnmark(saved);
    return ProductLiveAfAreaPress::Refused;
}

// What the worker of a camera gives the move of the AF frame. Each runs on that camera's worker thread, between two frames.
//   AfAreaReady(deadline)         DeviceReady until it is not busy; empty when stopping or the deadline passed (throws when it fails)
//   AfAreaMode(deadline)          the focus mode word, through the ordinary property read of the gate
//   AfAreaBounds()                the coordinate space of the newest usable frame header of this camera, with the time it was read
//   AfAreaDrive(request, deadline) the one send port with the turn: empty when the port refused before sending, else the reply
//   AfAreaFinished(result, end)   the camera keeps the result of the move and its sentence
//   AfAreaStopPair()              the common stop flag of both cameras, and the failure of this one; nothing restarts by itself
//   AfAreaStopping()              the pair is stopping
//   AfAreaBetweenFrames()         the step that ProductLiveFocusBetweenFrames calls first (ProductLiveAfAreaStep)
// It is a separate concept so that a camera that lacks AfAreaBetweenFrames is refused at compile time: the shared worker step would
// otherwise leave a reservation of this kind unrun and the frames would wait for it.
template<class Worker>
concept ProductLiveAfAreaWorker = ProductLiveFocusWorker<Worker> &&
    requires(Worker& worker, IPortableDeviceValues* request, WpdProductLiveGate::Clock::time_point deadline, const LiveAfResult& result,
        ProductLiveAfAreaEnd end) {
    { worker.AfAreaReady(deadline) } -> std::same_as<std::optional<DWORD>>;
    { worker.AfAreaMode(deadline) } -> std::convertible_to<DWORD>;
    { worker.AfAreaBounds() } -> std::same_as<std::optional<LiveAfBounds>>;
    { worker.AfAreaDrive(request, deadline) } -> std::same_as<std::optional<WpdLiveViewExchange>>;
    worker.AfAreaFinished(result, end);
    worker.AfAreaStopPair();
    { worker.AfAreaStopping() } -> std::convertible_to<bool>;
    worker.AfAreaBetweenFrames();
};

// How the flow's result ends the reservation. Blocked (manual focus, an unsupported mode) and NotSent leave nothing at the camera.
inline ProductLiveAfAreaEnd ProductLiveAfAreaEndOf(const LiveAfResult& result) {
    switch (result.outcome) {
    case LiveAfOutcome::Placed: return ProductLiveAfAreaEnd::Placed;
    case LiveAfOutcome::RefusedByBody: return ProductLiveAfAreaEnd::Refused;
    case LiveAfOutcome::Uncertain: return ProductLiveAfAreaEnd::Uncertain;
    case LiveAfOutcome::Blocked:
    case LiveAfOutcome::NotSent: break;
    }
    return ProductLiveAfAreaEnd::NotSent;
}

// The send port refused the request of a move before it reached the camera (the reservation was spent and nothing was sent).
struct ProductLiveAfAreaPortRefused {};

// The whole work of a camera for a reserved move of the AF frame, between two frames. It is the only caller of RunAfAreaReservation.
template<ProductLiveAfAreaWorker Worker>
std::optional<ProductLiveAfAreaEnd> ProductLiveAfAreaStep(ProductLiveFocusTurn& turn, Worker& worker) {
    return turn.RunAfAreaReservation(
        [&](const ProductLiveAfAreaSpot& spot, WpdProductLiveGate::Clock::time_point deadline, auto arm) {
            LiveAfHooks hooks;
            hooks.wait_ready = [&](DWORD* completion) {
                const auto done = worker.AfAreaReady(deadline);
                if (!done) return false;
                if (completion) *completion = *done;
                return true;
            };
            hooks.read_focus_mode = [&] { return static_cast<DWORD>(worker.AfAreaMode(deadline)); };
            hooks.bounds = [&] { return worker.AfAreaBounds(); };
            hooks.now = [] { return LiveAfClock::now(); };
            hooks.stopping = [&] { return worker.AfAreaStopping(); };
            hooks.arm = arm;
            hooks.build_request = [](DWORD x, DWORD y) { return BuildLiveAfAreaRequest(x, y); };
            hooks.send = [&](IPortableDeviceValues* request) -> WpdLiveViewExchange {
                auto reply = worker.AfAreaDrive(request, deadline);
                if (!reply) throw ProductLiveAfAreaPortRefused{};
                return std::move(*reply);
            };
            const LiveAfPoint point{static_cast<std::uint16_t>(spot.x), static_cast<std::uint16_t>(spot.y),
                static_cast<std::uint16_t>(spot.width), static_cast<std::uint16_t>(spot.height)};
            LiveAfResult result;
            try {
                result = RunLiveAfArea(point, hooks);
            } catch (const ProductLiveAfAreaPortRefused&) {
                // Nothing was sent and there is nothing to say: the result of an earlier move must not stay as this one's.
                result.outcome = LiveAfOutcome::NotSent;
                result.not_sent = LiveAfNotSent::Interrupted;
                worker.AfAreaFinished(result, ProductLiveAfAreaEnd::NotSent);
                return ProductLiveAfAreaEnd::NotSent;
            }
            const auto end = ProductLiveAfAreaEndOf(result);
            worker.AfAreaFinished(result, end);
            return end;
        },
        [&] { worker.AfAreaStopPair(); });
}
}
