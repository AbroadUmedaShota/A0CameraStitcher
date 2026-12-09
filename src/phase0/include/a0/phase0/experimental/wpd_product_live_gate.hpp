#pragma once
// Send gate of the product Live View channel (ADR-0036 decision 2, item 1-a).
//
// This is a gate of its own. AllowedD810PreviewRequest and the other development
// gates are not widened and are not used here. Nothing in this header opens a
// device, takes a lease or dispatches a request: it only decides whether a
// request may be sent, from the request alone and from what the body answered
// to the requests the gate itself admitted.
//
// Admitted, everything else refused before it is sent:
//   - Start 0x9201, Stop 0x9202 and DeviceReady 0x90C8: command kind "execute
//     without data phase", no arguments.
//   - Get frame 0x9203: command kind "execute with data to read", no arguments.
//   - GetDevicePropValue 0x1015: command kind "execute with data to read", exactly
//     one UINT32 argument, and only the property codes of kProductLivePropertyCodes.
//   - READ_DATA and END_DATA_TRANSFER, only for the transfer context that the body
//     returned for a request this gate admitted.
// Operation numbers and arguments are compared as full 32 bit values. Each
// operation is tied to one command kind. Not admitted among others: SetDevicePropValue
// 0x1016, the "with data to write" kind, WRITE_DATA, 0x90C0, 0x9204, 0x9205, 0x9207,
// 0x90C1 (the ordinary live entrance cannot send a focus drive),
// 0x90C2 and 0x90CB.
//
// Order inside one session: DeviceReady and property reads at any time before Stop,
// Start once, get frame only between Start and Stop, Stop once and only after Start.
// After a Stop the gate admits one thing only, to confirm that the Live View stopped:
// DeviceReady, one request at a time, for kProductLiveCleanupWindow from the moment Stop
// was admitted. This gate does not reopen a session: a new Live View run takes a new
// session and a new gate.
//
// After the gate closes (a transport failure, a reply that does not say whether the body
// did what was asked, a begin reply that names no transfer, an END that did not confirm)
// only cleanup is admitted. Nothing is resent, and Start, frame and property reads are
// never admitted again:
//   - the END of a transfer that is still open (once);
//   - when Start was sent in this session and Stop was not: DeviceReady (one request at a
//     time, as often as needed) and Stop (once). The window of kProductLiveCleanupWindow
//     opens at the first cleanup request that is admitted, not when the gate closed: the
//     time between the two is not bounded here, because the caller first has to wait for
//     the frame transfers of both cameras to end (a frame deadline and a cancel deadline).
//     After the cleanup Stop only DeviceReady remains, inside the same window.
// A Stop that was admitted before the gate closed is not repeated and nothing follows it.
// This follows the idea of AdmitD810PreviewDispatch.
//
// Promises of the caller: call Admit last, after the owner, stop-request and deadline checks,
// inside the camera's I/O lock, and send at once; one gate is used by the thread of its own
// worker only; every request that Admit let through is followed by Observe (the reply) or
// TransportFailed (the transport threw), also on an exception path. The time argument of Admit is
// the only clock input and carries no list, setting or switch: the product callers pass none.
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include <PortableDevice.h>
#include <WpdMtpExtensions.h>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace a0::phase0::experimental {
// GetDevicePropValue (0x1015) is admitted for these property codes only. A code that
// is not listed is refused. Do not add a code without a decision that names it.
inline constexpr std::array<std::uint32_t, 3> kProductLivePropertyCodes{0xd1a2u, 0xd1a4u, 0xd061u};

enum class ProductLiveOperation { DeviceReady, Start, Stop, Frame, ReadProperty, ReadData, EndTransfer };

struct ProductLiveRequestShape {
    ProductLiveOperation operation{ProductLiveOperation::DeviceReady};
    std::uint32_t property{}; // ReadProperty only
    std::wstring context;     // ReadData and EndTransfer only
    DWORD bytes{};            // ReadData only: the size asked for
};

// Bounds of one transfer: the number of READ_DATA requests (the size of one request is
// bounded by WpdLiveViewMaxChunkBytes, 64 KiB), and the cleanup window after the gate closed.
inline constexpr std::size_t kProductLiveMaxReadsPerTransfer = 4096;
inline constexpr std::chrono::seconds kProductLiveCleanupWindow{10};

inline bool IsProductLivePropertyCode(std::uint32_t code) {
    for (const auto allowed : kProductLivePropertyCodes) if (allowed == code) return true;
    return false;
}

// The accessors of IPortableDeviceValues convert between types (a string such as "37377" is
// read as a number). The gate reads each field with its own type and refuses any other.
inline bool ProductLiveUnsigned32(IPortableDeviceValues* values, REFPROPERTYKEY key, DWORD& out) {
    PROPVARIANT value{};
    const bool ok = values->GetValue(key, &value) == S_OK && value.vt == VT_UI4;
    if (ok) out = value.ulVal;
    PropVariantClear(&value);
    return ok;
}
inline bool ProductLiveGuid(IPortableDeviceValues* values, REFPROPERTYKEY key, GUID& out) {
    PROPVARIANT value{};
    const bool ok = values->GetValue(key, &value) == S_OK && value.vt == VT_CLSID && value.puuid;
    if (ok) out = *value.puuid;
    PropVariantClear(&value);
    return ok;
}
inline bool ProductLiveString(IPortableDeviceValues* values, REFPROPERTYKEY key, std::wstring& out) {
    PROPVARIANT value{};
    const bool ok = values->GetValue(key, &value) == S_OK && value.vt == VT_LPWSTR && value.pwszVal;
    if (ok) out = value.pwszVal;
    PropVariantClear(&value);
    return ok;
}

// What a request is, when it is one of the admitted shapes in itself (context not
// yet compared with the open transfer). Nothing when it is not.
inline std::optional<ProductLiveRequestShape> ClassifyProductLiveRequest(IPortableDeviceValues* request) {
    if (!request) return {};
    GUID category{};
    DWORD id{};
    if (!ProductLiveGuid(request, WPD_PROPERTY_COMMON_COMMAND_CATEGORY, category) ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_COMMON_COMMAND_ID, id)) return {};
    const PROPERTYKEY command{category, id};
    ProductLiveRequestShape shape;
    if (IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_READ_DATA) ||
        IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER)) {
        const bool read = IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_READ_DATA);
        DWORD wanted{};
        if (read && (!ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, wanted) ||
            wanted == 0 || wanted > WpdLiveViewMaxChunkBytes)) return {};
        if (!ProductLiveString(request, WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, shape.context) || shape.context.empty()) return {};
        shape.bytes = wanted;
        shape.operation = read ? ProductLiveOperation::ReadData : ProductLiveOperation::EndTransfer;
        return shape;
    }
    const bool without_data = IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE);
    const bool to_read = IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ);
    if (!without_data && !to_read) return {};
    DWORD opcode{};
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    DWORD count{};
    if (!ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode) ||
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters) != S_OK ||
        !parameters || parameters->GetCount(&count) != S_OK) return {};
    if (without_data && count == 0) {
        switch (opcode) {
        case 0x90c8: shape.operation = ProductLiveOperation::DeviceReady; return shape;
        case 0x9201: shape.operation = ProductLiveOperation::Start; return shape;
        case 0x9202: shape.operation = ProductLiveOperation::Stop; return shape;
        default: return {};
        }
    }
    if (to_read && count == 0 && opcode == 0x9203) { shape.operation = ProductLiveOperation::Frame; return shape; }
    if (to_read && count == 1 && opcode == 0x1015) {
        PROPVARIANT value{};
        const bool typed = parameters->GetAt(0, &value) == S_OK && value.vt == VT_UI4;
        const std::uint32_t code = typed ? value.ulVal : 0;
        PropVariantClear(&value);
        if (!typed || !IsProductLivePropertyCode(code)) return {};
        shape.operation = ProductLiveOperation::ReadProperty;
        shape.property = code;
        return shape;
    }
    return {};
}

// States: Idle, ExecutePending (a request without a transfer was admitted, its reply
// not yet seen), BeginPending (a request that opens a transfer was admitted), ReadOpen
// (a transfer is open and the gate holds its context, taken from the begin reply),
// EndPending, Confirming (Stop was admitted and answered: only DeviceReady, to confirm that
// the Live View stopped) and Closed (after a transport failure, a reply that does not say
// whether the body did what was asked, a begin reply that does not name a transfer, or an
// END that did not close the transfer cleanly: cleanup only, see the top of this file).
class ProductLiveFocusTurn;
class WpdProductLiveGate {
public:
    using Clock = std::chrono::steady_clock;
    bool Admit(IPortableDeviceValues* request, Clock::time_point now = Clock::now()) {
        const bool admitted = Decide(request, now);
        ++(admitted ? admitted_ : rejected_);
        return admitted;
    }
    // Defined alongside the focus candidate's one-press state. The ordinary live send port
    // never calls this entrance. State and transfer ownership still belong to this gate.
    bool AdmitFocus(ProductLiveFocusTurn& turn, IPortableDeviceValues* request, Clock::time_point now);
    // The entrance of the AF frame move. Declared only: it is defined in wpd_product_live_af_area.hpp, which only the build with that
    // move reads. No other build defines it or calls it.
    bool AdmitAfArea(ProductLiveFocusTurn& turn, IPortableDeviceValues* request, Clock::time_point now);
    // The reply to the request that Admit let through.
    void Observe(const WpdLiveViewExchange& reply) {
        switch (state_) {
        case State::ExecutePending: {
            // Once Stop was admitted this is the reply to the Stop: the confirmation follows
            // whatever the reply was, since Stop is never resent.
            if (stopped_) { state_ = State::Confirming; break; }
            // A refusal code of the body is an answer. Anything else (the dispatch failed, no
            // result, no command status) does not say whether the request was done.
            const auto result = InspectWpdLiveViewCommand(reply.status, reply.results.Get(), false);
            state_ = (result.Ok() || result.error == WpdLiveViewResultError::MtpRejected) ? State::Idle : State::Closed;
            break;
        }
        case State::BeginPending: {
            const auto begin = InspectWpdLiveViewTransferBegin(reply.status, reply.results.Get());
            if (!begin.context.empty()) {
                // Kept even when the size hint was invalid, so that the transfer that
                // exists can still be ended exactly once.
                context_ = begin.context;
                reads_ = 0;
                state_ = State::ReadOpen;
            } else if (begin.result.error == WpdLiveViewResultError::MtpRejected) {
                // The body answered with a refusal code: no transfer was created.
                state_ = State::Idle;
            } else {
                // A transfer may exist that this gate cannot name.
                state_ = State::Closed;
            }
            break;
        }
        case State::ReadOpen:
            // A READ_DATA of the open transfer that did not give a readable chunk: no more
            // reads, the END still goes, and the gate closes after it.
            if (!InspectWpdLiveViewReadChunk(reply.status, reply.results.Get(), read_bytes_).result.Ok()) failed_ = true;
            break;
        case State::EndPending: {
            context_.clear();
            const auto end = InspectWpdLiveViewCommand(reply.status, reply.results.Get(), true);
            state_ = (!failed_ && end.Ok()) ? State::Idle : State::Closed;
            break;
        }
        case State::Confirming:
            confirm_pending_ = false;
            break;
        case State::Closed:
            cleanup_pending_ = false;
            break;
        default: break;
        }
    }
    // The transport threw: the request may or may not have reached the body. Cleanup only
    // from here on. The END of a transfer that is already open stays admitted (once), so
    // that the transfer is closed.
    void TransportFailed() {
        failed_ = true;
        if (state_ == State::Closed) cleanup_pending_ = false;
        else if (state_ != State::ReadOpen) state_ = State::Closed;
    }
    bool Closed() const { return state_ == State::Closed; }
    // Stop was admitted.
    bool Finished() const { return stopped_; }
    bool TransferOpen() const {
        return state_ == State::ReadOpen || state_ == State::BeginPending || state_ == State::EndPending;
    }
    std::size_t Admitted() const { return admitted_; }
    std::size_t Rejected() const { return rejected_; }
private:
    enum class State { Idle, ExecutePending, BeginPending, ReadOpen, EndPending, Confirming, Closed };
    static bool InWindow(Clock::time_point from, Clock::time_point now) {
        return now >= from && now - from <= kProductLiveCleanupWindow;
    }
    bool Decide(IPortableDeviceValues* request, Clock::time_point now) {
        const auto shape = ClassifyProductLiveRequest(request);
        if (!shape) return false;
        switch (state_) {
        case State::Idle:
            switch (shape->operation) {
            case ProductLiveOperation::DeviceReady:
                state_ = State::ExecutePending;
                return true;
            case ProductLiveOperation::Start:
                if (started_) return false;
                started_ = true;
                state_ = State::ExecutePending;
                return true;
            case ProductLiveOperation::Stop:
                if (!started_ || stopped_) return false;
                stopped_ = true;
                stop_at_ = now;
                state_ = State::ExecutePending;
                return true;
            case ProductLiveOperation::Frame:
                if (!started_) return false;
                state_ = State::BeginPending;
                return true;
            case ProductLiveOperation::ReadProperty:
                state_ = State::BeginPending;
                return true;
            default: return false; // READ_DATA and END need an open transfer
            }
        case State::ReadOpen:
            // The next step of this transfer, nothing else.
            if (shape->operation == ProductLiveOperation::ReadData && !failed_ && shape->context == context_ &&
                reads_ < kProductLiveMaxReadsPerTransfer) {
                ++reads_;
                read_bytes_ = shape->bytes;
                return true;
            }
            if (shape->operation == ProductLiveOperation::EndTransfer && shape->context == context_) {
                state_ = State::EndPending;
                return true;
            }
            return false;
        case State::Confirming:
            // The confirmation that the Live View stopped: DeviceReady, one request at a time.
            if (shape->operation != ProductLiveOperation::DeviceReady || confirm_pending_ || !InWindow(stop_at_, now)) return false;
            confirm_pending_ = true;
            return true;
        case State::Closed: {
            // Cleanup of a Live View that Start may have opened. A Stop that was admitted before the
            // gate closed is not repeated and nothing follows it.
            if (!started_ || (stopped_ && !cleanup_stop_) || cleanup_pending_) return false;
            const bool ready = shape->operation == ProductLiveOperation::DeviceReady;
            const bool stop = shape->operation == ProductLiveOperation::Stop && !stopped_;
            if (!ready && !stop) return false;
            // The window opens with the first cleanup request, not when the gate closed.
            if (cleanup_started_ && !InWindow(cleanup_at_, now)) return false;
            if (!cleanup_started_) { cleanup_started_ = true; cleanup_at_ = now; }
            if (stop) { stopped_ = true; cleanup_stop_ = true; }
            cleanup_pending_ = true;
            return true;
        }
        default: return false;
        }
    }
    State state_{State::Idle};
    std::wstring context_;
    std::size_t admitted_{}, rejected_{}, reads_{};
    DWORD read_bytes_{};
    bool failed_{};
    bool started_{}, stopped_{}, cleanup_stop_{};
    bool confirm_pending_{}, cleanup_pending_{}, cleanup_started_{};
    Clock::time_point stop_at_{}, cleanup_at_{};
};
} // namespace a0::phase0::experimental
