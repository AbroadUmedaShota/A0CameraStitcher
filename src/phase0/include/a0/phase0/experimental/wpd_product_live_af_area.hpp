#pragma once
// The move of the AF frame on the product Live View path (#426): the one request that moves the frame, the comparison that admits
// it at the send boundary, the two functions of the focus turn that reserve and run it, and the worker step that gives the turn its parts.
// Read only by the build of the Agent with the AF frame move (src/phase0/agent_live_focus/on_af) and by the camera-free tests. The standard
// build and the build with the focus press alone read none of this file: they declare the three entrances (WpdProductLiveGate::AdmitAfArea,
// ProductLiveFocusTurn::ReserveAfArea and ::RunAfAreaReservation) and never call them.
//
// The reservation is the one place of the focus press (wpd_product_live_focus.hpp): a move of the AF frame and a focus press exclude each
// other. The turn runs it in the order of a focus press: reserve (fresh frame, nothing else pending, no capture, no settings write) ->
// pending at the next BetweenFrames -> checking -> armed (ArmedAfArea) -> the one admission at the send port (AdmitAfArea, which spends it) ->
// the one send. Nothing is sent twice for one click, nothing is sent in manual focus, and a result that is not known retires the turn and
// stops both cameras.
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
    if ((phase_ != Phase::Idle && phase_ != Phase::Frame) || capture || writing || !FreshLocked(now)) return false;
    if (!fits(spot.width) || !fits(spot.height) || spot.x >= spot.width || spot.y >= spot.height) return false;
    phase_ = phase_ == Phase::Frame ? Phase::FrameWaiting : Phase::Pending;
    kind_ = Kind::AfArea;
    spot_ = spot;
    af_end_.reset();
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
        else if (phase_ != Phase::Retired) phase_ = Phase::Idle;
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
// unknown, and `reject` says why), `request` the last accepted click, `newest` the newest frame stored and `result` with `end` the last move.
struct ProductLiveAfAreaKept {
    std::optional<D810AfHeader> frame;
    LiveAfClock::time_point frame_at{};
    D810AfReject reject{D810AfReject::ImageSize};
    std::optional<LiveAfMark> request;
    std::optional<ProductLiveAfAreaFrame> newest;
    std::optional<LiveAfResult> result;
    std::optional<ProductLiveAfAreaEnd> end;
};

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

// The position of a click, in the coordinate space of the header of the frame it was made on: `frame` is the camera's record of the frame
// that the press names, `width` x `height` the size that the press names for it and (x, y) the pixel of its JPEG. Nothing unless the record
// is that frame's (same size), its header is usable, it is younger than LiveAfBoundsMaxAge and the pixel lies inside the picture.
inline std::optional<ProductLiveAfAreaSpot> ProductLiveAfAreaSpotFromClick(const std::optional<ProductLiveAfAreaFrame>& frame, unsigned width,
    unsigned height, std::uint32_t x, std::uint32_t y, LiveAfClock::time_point now) {
    if (!frame || !frame->header || frame->width != width || frame->height != height) return std::nullopt;
    if (now < frame->at || now - frame->at >= LiveAfBoundsMaxAge) return std::nullopt;
    if (x >= width || y >= height) return std::nullopt;
    const auto point = LiveAfPointFromJpegPixel(width, height, static_cast<int>(x), static_cast<int>(y), *frame->header);
    if (!point) return std::nullopt;
    return ProductLiveAfAreaSpot{point->x, point->y, point->width, point->height};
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
