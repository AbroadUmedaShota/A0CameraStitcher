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
// 0x90C1 (AF is not in the product Live View gate until its own decision is made),
// 0x90C2 and 0x90CB.
//
// Order inside one session: DeviceReady and property reads at any time before Stop,
// Start once, get frame only between Start and Stop, Stop once and only after Start.
// After Stop nothing is admitted. This gate does not reopen a session: a new Live View
// run takes a new session and a new gate.
//
// After the gate closes (a transport failure, a begin reply that names no transfer, an
// END that did not confirm) only cleanup is admitted, once each and never resent: the
// END of a transfer that is still open, and, when Start was sent in this session and
// Stop was not, one DeviceReady and one Stop within kProductLiveCleanupWindow of the
// moment the gate closed. This follows the idea of AdmitD810PreviewDispatch.
//
// One gate belongs to one open session of one camera and is used by one thread at a
// time (the caller serializes the camera's I/O). Every request that Admit let through
// must be followed by Observe (the reply) or TransportFailed (the transport threw).
// The time arguments are the only clock input; they carry no list, setting or switch.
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
        if (read) {
            DWORD wanted{};
            if (!ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, wanted) ||
                wanted == 0 || wanted > WpdLiveViewMaxChunkBytes) return {};
        }
        if (!ProductLiveString(request, WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, shape.context) || shape.context.empty()) return {};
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
// EndPending, Done (Stop was admitted and answered: nothing more) and Closed (after an
// ambiguous transport failure, a begin reply that does not name a transfer, or an END
// that did not close the transfer cleanly: cleanup only, see the top of this file).
class WpdProductLiveGate {
public:
    using Clock = std::chrono::steady_clock;
    bool Admit(IPortableDeviceValues* request, Clock::time_point now = Clock::now()) {
        const bool admitted = Decide(request, now);
        ++(admitted ? admitted_ : rejected_);
        return admitted;
    }
    // The reply to the request that Admit let through.
    void Observe(const WpdLiveViewExchange& reply, Clock::time_point now = Clock::now()) {
        switch (state_) {
        case State::ExecutePending:
            state_ = stopped_ ? State::Done : State::Idle;
            break;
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
                Close(now);
            }
            break;
        }
        case State::EndPending: {
            context_.clear();
            const auto end = InspectWpdLiveViewCommand(reply.status, reply.results.Get(), true);
            if (!failed_ && end.Ok()) state_ = State::Idle;
            else Close(now);
            break;
        }
        default: break; // the reply to a READ_DATA of the open transfer, or to a cleanup request
        }
    }
    // The transport threw: the request may or may not have reached the body. Cleanup only
    // from here on. The END of a transfer that is already open stays admitted (once), so
    // that the transfer is closed.
    void TransportFailed(Clock::time_point now = Clock::now()) {
        failed_ = true;
        if (state_ != State::ReadOpen && state_ != State::Done) Close(now);
    }
    bool Closed() const { return state_ == State::Closed; }
    // Stop was admitted: nothing more will be.
    bool Finished() const { return stopped_; }
    bool TransferOpen() const {
        return state_ == State::ReadOpen || state_ == State::BeginPending || state_ == State::EndPending;
    }
    std::size_t Admitted() const { return admitted_; }
    std::size_t Rejected() const { return rejected_; }
private:
    enum class State { Idle, ExecutePending, BeginPending, ReadOpen, EndPending, Done, Closed };
    void Close(Clock::time_point now) {
        if (!closed_) { closed_ = true; closed_at_ = now; }
        state_ = State::Closed;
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
                return true;
            }
            if (shape->operation == ProductLiveOperation::EndTransfer && shape->context == context_) {
                state_ = State::EndPending;
                return true;
            }
            return false;
        case State::Closed:
            // Cleanup of a Live View that Start may have opened: one DeviceReady and one Stop,
            // inside the window, never after a Stop, never resent.
            if (!started_ || stopped_ || now < closed_at_ || now - closed_at_ > kProductLiveCleanupWindow) return false;
            if (shape->operation == ProductLiveOperation::DeviceReady && !cleanup_ready_) {
                cleanup_ready_ = true;
                return true;
            }
            if (shape->operation == ProductLiveOperation::Stop) {
                stopped_ = true;
                return true;
            }
            return false;
        default: return false;
        }
    }
    State state_{State::Idle};
    std::wstring context_;
    std::size_t admitted_{}, rejected_{}, reads_{};
    bool failed_{};
    bool started_{}, stopped_{}, cleanup_ready_{};
    bool closed_{};
    Clock::time_point closed_at_{};
};
} // namespace a0::phase0::experimental
