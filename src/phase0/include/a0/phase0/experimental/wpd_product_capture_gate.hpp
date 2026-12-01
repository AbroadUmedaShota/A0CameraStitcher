#pragma once

// Request gate for a product still-capture session (ADR-0039, decision 2).
// The owner checks the transaction deadline, lease, stop request and camera
// identity before every dispatch. This header opens no device and sends nothing.
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

struct ProductCaptureProperty {
    std::uint32_t code;
    std::size_t minimum_bytes;
    std::size_t maximum_bytes;
    std::optional<std::uint32_t> fixed_number;
    std::string_view fixed_text;
};

inline constexpr std::uint32_t kProductCaptureRecordingMediaCode = 0xd10bu;
inline constexpr std::array<ProductCaptureProperty, 11> kProductCaptureProperties{{
    {0xd1a2u, 1, 1, 0u, {}},        // Live View is off.
    {0x5004u, 1, 2, 2u, {}},        // JPEG Fine.
    {0x5003u, 1, 128, {}, "7360x4912"},
    {kProductCaptureRecordingMediaCode, 1, 1, 1u, {}}, // SDRAM.
    {0x500eu, 2, 2, 1u, {}},        // Manual exposure mode.
    {0xd054u, 1, 1, 0u, {}},        // Auto ISO is off.
    {0x500fu, 2, 2, {}, {}},        // ISO.
    {0x500du, 4, 4, {}, {}},        // Shutter speed.
    {0x5007u, 2, 2, {}, {}},        // Aperture.
    {0x5005u, 2, 2, {}, {}},        // White balance.
    {0x500bu, 2, 2, {}, {}},        // Metering.
}};

[[nodiscard]] constexpr const ProductCaptureProperty* FindProductCaptureProperty(std::uint32_t code) {
    for (const auto& property : kProductCaptureProperties) {
        if (property.code == code) return &property;
    }
    return nullptr;
}

// Values without a fixed value still need to match both cameras and the
// approved capture settings. The caller performs those comparisons.
[[nodiscard]] inline bool ProductCapturePropertyDataAllowed(
    std::uint32_t code, std::span<const unsigned char> bytes) {
    const auto* property = FindProductCaptureProperty(code);
    if (!property || bytes.size() < property->minimum_bytes || bytes.size() > property->maximum_bytes) return false;
    if (!property->fixed_text.empty()) {
        const auto text = property->fixed_text;
        const auto characters = text.size() + 1; // PTP string includes its UTF-16 terminator.
        if (bytes.size() != 1 + 2 * characters || bytes.front() != characters ||
            bytes[bytes.size() - 2] != 0 || bytes.back() != 0) return false;
        for (std::size_t index = 0; index < text.size(); ++index) {
            if (bytes[1 + 2 * index] != static_cast<unsigned char>(text[index]) || bytes[2 + 2 * index] != 0) {
                return false;
            }
        }
        return true;
    }
    if (!property->fixed_number) return true;
    std::uint32_t number = 0;
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        number |= static_cast<std::uint32_t>(bytes[index]) << (8 * index);
    }
    return number == *property->fixed_number;
}

enum class ProductCaptureOperation {
    DeviceReady, ReadEvents, ReadProperty, Shutter, ReadObjectInfo, ReadObject, ReadData, EndTransfer
};
enum class ProductCaptureSession { Preflight, Capture };

namespace product_capture_detail {

inline constexpr std::uint32_t kShutterOpcode = 0x90c0u;
inline constexpr std::uint32_t kSdramArgument = 0xffffffffu;
inline constexpr std::size_t kMaxEventCount = 1024;
inline constexpr std::uint64_t kEventPayloadBytes = 2 + 6 * kMaxEventCount;
inline constexpr std::uint64_t kObjectInfoBytes = 4096;
inline constexpr std::size_t kReadsPerTransfer = 4096;

[[nodiscard]] constexpr bool ValidObjectHandle(std::uint32_t handle) {
    return handle != 0 && handle != 0xffffffffu;
}

struct RequestShape {
    ProductCaptureOperation operation;
    std::uint32_t argument{};
    std::wstring context;
    DWORD bytes{};
};

[[nodiscard]] inline std::optional<RequestShape> Classify(IPortableDeviceValues* request) {
    if (!request) return std::nullopt;
    GUID category{};
    DWORD id{};
    if (!ProductLiveGuid(request, WPD_PROPERTY_COMMON_COMMAND_CATEGORY, category) ||
        !ProductLiveUnsigned32(request, WPD_PROPERTY_COMMON_COMMAND_ID, id)) return std::nullopt;
    const PROPERTYKEY command{category, id};
    const bool read = IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_READ_DATA);
    if (read || IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER)) {
        RequestShape shape{read ? ProductCaptureOperation::ReadData : ProductCaptureOperation::EndTransfer, 0, {}, 0};
        if (!ProductLiveString(request, WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, shape.context) ||
            shape.context.empty() || shape.context.size() > WpdLiveViewMaxContextCharacters) return std::nullopt;
        if (read && (!ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, shape.bytes) ||
            shape.bytes == 0 || shape.bytes > WpdLiveViewMaxChunkBytes)) return std::nullopt;
        return shape;
    }

    const bool without_data = IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE);
    const bool to_read = IsEqualPropertyKey(command, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ);
    if (!without_data && !to_read) return std::nullopt;
    DWORD opcode{}, count{};
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> arguments;
    if (!ProductLiveUnsigned32(request, WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode) ||
        request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &arguments) != S_OK ||
        !arguments || arguments->GetCount(&count) != S_OK || count > 1) return std::nullopt;
    if (count == 0) {
        if (without_data && opcode == 0x90c8u) return RequestShape{ProductCaptureOperation::DeviceReady, 0, {}, 0};
        if (to_read && opcode == 0x90c7u) return RequestShape{ProductCaptureOperation::ReadEvents, 0, {}, 0};
        return std::nullopt;
    }

    PROPVARIANT value{};
    const bool typed = arguments->GetAt(0, &value) == S_OK && value.vt == VT_UI4;
    const std::uint32_t argument = typed ? value.ulVal : 0;
    PropVariantClear(&value);
    if (!typed) return std::nullopt;
    if (without_data && opcode == kShutterOpcode && argument == kSdramArgument) {
        return RequestShape{ProductCaptureOperation::Shutter, argument, {}, 0};
    }
    if (to_read && opcode == 0x1015u && FindProductCaptureProperty(argument)) {
        return RequestShape{ProductCaptureOperation::ReadProperty, argument, {}, 0};
    }
    if (to_read && ValidObjectHandle(argument)) {
        if (opcode == 0x1008u) return RequestShape{ProductCaptureOperation::ReadObjectInfo, argument, {}, 0};
        if (opcode == 0x1009u) return RequestShape{ProductCaptureOperation::ReadObject, argument, {}, 0};
    }
    return std::nullopt;
}

} // namespace product_capture_detail

// Use the same payload limit here and in the caller's transfer options.
[[nodiscard]] constexpr std::uint64_t ProductCapturePayloadLimit(
    ProductCaptureOperation operation, std::uint32_t property_code = 0) {
    using namespace product_capture_detail;
    switch (operation) {
    case ProductCaptureOperation::ReadEvents: return kEventPayloadBytes;
    case ProductCaptureOperation::ReadProperty: {
        const auto* property = FindProductCaptureProperty(property_code);
        return property ? property->maximum_bytes : 0;
    }
    case ProductCaptureOperation::ReadObjectInfo: return kObjectInfoBytes;
    case ProductCaptureOperation::ReadObject: return WpdStillImageMaxPayloadBytes;
    default: return 0;
    }
}

[[nodiscard]] inline WpdValues BuildWpdProductCaptureRequest(
    ProductCaptureOperation operation, std::uint32_t argument = 0) {
    using namespace product_capture_detail;
    std::uint32_t opcode{};
    bool read = true;
    bool has_argument = true;
    switch (operation) {
    case ProductCaptureOperation::DeviceReady:
        opcode = 0x90c8u;
        read = false;
        has_argument = false;
        break;
    case ProductCaptureOperation::ReadEvents:
        opcode = 0x90c7u;
        has_argument = false;
        break;
    case ProductCaptureOperation::ReadProperty:
        if (!FindProductCaptureProperty(argument)) throw std::invalid_argument("capture property is outside the table");
        opcode = 0x1015u;
        break;
    case ProductCaptureOperation::Shutter:
        if (argument != 0) throw std::invalid_argument("capture shutter has a fixed argument");
        opcode = kShutterOpcode;
        argument = kSdramArgument;
        read = false;
        break;
    case ProductCaptureOperation::ReadObjectInfo:
    case ProductCaptureOperation::ReadObject:
        if (!ValidObjectHandle(argument)) throw std::invalid_argument("capture object handle is invalid");
        opcode = operation == ProductCaptureOperation::ReadObjectInfo ? 0x1008u : 0x1009u;
        break;
    default:
        throw std::invalid_argument("capture operation is not an execute command");
    }
    if (!has_argument && argument != 0) throw std::invalid_argument("capture operation takes no argument");
    auto request = BuildWpdLiveViewOperation(read ? WpdLiveViewOperation::Frame : WpdLiveViewOperation::Start);
    if (request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode) != S_OK) {
        throw std::runtime_error("capture operation code could not be set");
    }
    if (has_argument) {
        Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> arguments;
        if (request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &arguments) != S_OK ||
            !arguments) throw std::runtime_error("capture arguments are unavailable");
        PROPVARIANT value{};
        value.vt = VT_UI4;
        value.ulVal = argument;
        if (arguments->Add(&value) != S_OK) throw std::runtime_error("capture argument could not be set");
    }
    return request;
}

// One gate belongs to one camera session and is used only by its serialized
// worker. The owner supplies the earlier preflight media bytes for this camera
// and verifies the remaining capture settings. The gate checks the capture
// session's own media reply before arming. Call
// Admit for the attempted dispatch even if the owner refuses it. Every admitted
// request is followed by Observe or TransportFailed before the next request.
class WpdProductCaptureGate final {
public:
    explicit WpdProductCaptureGate(ProductCaptureSession session) : session_(session) {}
    WpdProductCaptureGate(const WpdProductCaptureGate&) = delete;
    WpdProductCaptureGate& operator=(const WpdProductCaptureGate&) = delete;

    [[nodiscard]] bool ArmShutterOnce(std::span<const unsigned char> preflight_media) {
        if (session_ != ProductCaptureSession::Capture || std::exchange(arm_issued_, true)) return false;
        armed_ = state_ == State::Idle && capture_media_verified_ &&
            ProductCapturePropertyDataAllowed(kProductCaptureRecordingMediaCode, preflight_media);
        return armed_;
    }

    // The caller supplies the one object attributed by this camera's event
    // ledger. The gate independently matches it against this session's event
    // reply, after an acknowledged shutter and successful transfer END.
    [[nodiscard]] bool AuthorizeObject(std::uint32_t handle) {
        if (state_ != State::Idle || observed_handle_ != handle || object_handle_.has_value()) return false;
        object_handle_ = handle;
        return true;
    }

    [[nodiscard]] bool ShutterAttempted() const noexcept { return shutter_attempted_; }
    [[nodiscard]] bool ShutterConfirmed() const noexcept { return shutter_confirmed_; }
    [[nodiscard]] bool Closed() const noexcept { return state_ == State::Closed; }
    [[nodiscard]] bool CardImageReported() const noexcept { return card_image_reported_; }
    [[nodiscard]] bool PreShutterObjectReported() const noexcept { return pre_shutter_object_reported_; }
    [[nodiscard]] bool AdditionalObjectReported() const noexcept { return additional_object_reported_; }

    [[nodiscard]] bool Admit(IPortableDeviceValues* request, bool owner_allows_dispatch) {
        const bool armed = std::exchange(armed_, false);
        if (!owner_allows_dispatch) return false;
        const auto shape = product_capture_detail::Classify(request);
        if (!shape) return false;
        if (state_ == State::ReadOpen) return AdmitTransferStep(*shape);
        if (state_ != State::Idle) return false;

        switch (shape->operation) {
        case ProductCaptureOperation::DeviceReady:
            state_ = State::ReadyPending;
            return true;
        case ProductCaptureOperation::Shutter:
            if (!armed || shutter_attempted_) return false;
            shutter_attempted_ = true;
            state_ = State::ShutterPending;
            return true;
        case ProductCaptureOperation::ReadObjectInfo:
            if (object_handle_ != shape->argument || std::exchange(object_info_started_, true)) return false;
            break;
        case ProductCaptureOperation::ReadObject:
            if (object_handle_ != shape->argument || !object_info_finished_ ||
                std::exchange(object_started_, true)) return false;
            break;
        case ProductCaptureOperation::ReadEvents:
            break;
        case ProductCaptureOperation::ReadProperty:
            if (shape->argument == kProductCaptureRecordingMediaCode) capture_media_verified_ = false;
            break;
        default:
            return false;
        }
        active_operation_ = shape->operation;
        active_property_ = shape->operation == ProductCaptureOperation::ReadProperty ? shape->argument : 0;
        evidence_.clear();
        transfer_limit_ = ProductCapturePayloadLimit(shape->operation, shape->argument);
        state_ = State::BeginPending;
        return true;
    }

    void Observe(const WpdLiveViewExchange& reply) {
        switch (state_) {
        case State::ReadyPending: {
            const auto result = InspectWpdLiveViewCommand(reply.status, reply.results.Get(), true);
            state_ = (result.Ok() || result.error == WpdLiveViewResultError::MtpRejected) ? State::Idle : State::Closed;
            break;
        }
        case State::ShutterPending:
            shutter_confirmed_ = InspectWpdLiveViewCommand(reply.status, reply.results.Get(), true).Ok();
            state_ = shutter_confirmed_ ? State::Idle : State::Closed;
            break;
        case State::BeginPending: {
            auto begin = InspectWpdLiveViewTransferBegin(reply.status, reply.results.Get(), transfer_limit_);
            context_ = std::move(begin.context);
            if (context_.empty()) {
                state_ = State::Closed;
                break;
            }
            reads_ = 0;
            received_ = 0;
            expected_ = begin.total_size_known ? std::optional{begin.total_bytes} : std::nullopt;
            chunk_size_ = begin.chunk_bytes;
            transfer_failed_ = !begin.result.Ok();
            transfer_complete_ = false;
            state_ = State::ReadOpen;
            break;
        }
        case State::ReadPending: {
            const auto chunk = InspectWpdLiveViewReadChunk(reply.status, reply.results.Get(), requested_);
            const auto size = chunk.bytes.size();
            transfer_failed_ = !chunk.result.Ok() || size > transfer_limit_ - received_ ||
                (expected_.has_value() && size == 0);
            if (!transfer_failed_) {
                received_ += size;
                if (active_operation_ == ProductCaptureOperation::ReadEvents ||
                    active_property_ == kProductCaptureRecordingMediaCode) {
                    evidence_.insert(evidence_.end(), chunk.bytes.begin(), chunk.bytes.end());
                }
                transfer_complete_ = expected_ ? received_ == *expected_ : size < requested_;
            }
            state_ = State::ReadOpen;
            break;
        }
        case State::EndPending: {
            const auto end = InspectWpdLiveViewCommand(reply.status, reply.results.Get(), true);
            context_.clear();
            if (transfer_failed_ || !transfer_complete_ || received_ == 0 || !end.Ok()) {
                state_ = State::Closed;
                break;
            }
            if (active_operation_ == ProductCaptureOperation::ReadEvents && !BindOwnEventObject()) {
                state_ = State::Closed;
                break;
            }
            if (active_property_ == kProductCaptureRecordingMediaCode) {
                capture_media_verified_ = ProductCapturePropertyDataAllowed(active_property_, evidence_);
            }
            if (active_operation_ == ProductCaptureOperation::ReadObjectInfo) object_info_finished_ = true;
            state_ = State::Idle;
            break;
        }
        default:
            break;
        }
    }

    // A failed read may still own an open transfer. Its END is allowed once
    // if the owner still allows cleanup. A failed END is never retried.
    void TransportFailed() {
        armed_ = false;
        if (state_ == State::ReadPending) {
            transfer_failed_ = true;
            state_ = State::ReadOpen;
        } else {
            context_.clear();
            state_ = State::Closed;
        }
    }

private:
    enum class State { Idle, ReadyPending, ShutterPending, BeginPending, ReadOpen, ReadPending, EndPending, Closed };

    // The capture core still interprets the full event ledger. This boundary
    // independently fences the object handle and rejects card indications.
    [[nodiscard]] bool BindOwnEventObject() {
        if (evidence_.size() < 2) return false;
        const std::size_t count = evidence_[0] | (static_cast<std::size_t>(evidence_[1]) << 8);
        if (count > product_capture_detail::kMaxEventCount || evidence_.size() != 2 + 6 * count) return false;
        // Inspect the full, completed batch so the hold still has any later
        // card/object indication when an earlier event stopped attribution.
        bool clean = true;
        for (std::size_t offset = 2; offset < evidence_.size(); offset += 6) {
            const auto code = evidence_[offset] | (static_cast<unsigned>(evidence_[offset + 1]) << 8);
            if (code == 0x4002u) {
                card_image_reported_ = true;
                clean = false;
            }
            if (code == 0x4004u || code == 0x4008u || code == 0xc10cu) capture_media_verified_ = false;
            if (code != 0xc101u) continue;
            if (!shutter_confirmed_) {
                pre_shutter_object_reported_ = true;
                clean = false;
                continue;
            }
            std::uint32_t handle = 0;
            for (unsigned octet = 0; octet < 4; ++octet) {
                handle |= static_cast<std::uint32_t>(evidence_[offset + 2 + octet]) << (8 * octet);
            }
            if (observed_handle_ || !product_capture_detail::ValidObjectHandle(handle)) {
                additional_object_reported_ = true;
                clean = false;
            } else {
                observed_handle_ = handle;
            }
        }
        return clean;
    }

    [[nodiscard]] bool AdmitTransferStep(const product_capture_detail::RequestShape& shape) {
        if (shape.context != context_) return false;
        if (shape.operation == ProductCaptureOperation::EndTransfer) {
            state_ = State::EndPending;
            return true;
        }
        if (shape.operation != ProductCaptureOperation::ReadData || transfer_failed_ || transfer_complete_ ||
            reads_ >= product_capture_detail::kReadsPerTransfer) return false;
        // For unknown length, one byte beyond the remaining capacity can
        // distinguish end-of-file from an oversized response.
        const auto remaining = expected_ ? *expected_ - received_ : transfer_limit_ - received_ + 1;
        if (shape.bytes > remaining || shape.bytes > chunk_size_) return false;
        ++reads_;
        requested_ = shape.bytes;
        state_ = State::ReadPending;
        return true;
    }

    ProductCaptureSession session_;
    State state_{State::Idle};
    ProductCaptureOperation active_operation_{ProductCaptureOperation::ReadEvents};
    std::uint32_t active_property_{};
    std::vector<unsigned char> evidence_;
    bool arm_issued_{}, armed_{}, shutter_attempted_{}, shutter_confirmed_{};
    bool capture_media_verified_{}, object_info_started_{}, object_info_finished_{}, object_started_{};
    bool card_image_reported_{}, pre_shutter_object_reported_{}, additional_object_reported_{};
    std::optional<std::uint32_t> observed_handle_, object_handle_;
    std::wstring context_;
    std::optional<std::uint64_t> expected_;
    std::uint64_t transfer_limit_{}, received_{};
    std::size_t reads_{};
    DWORD chunk_size_{}, requested_{};
    bool transfer_failed_{}, transfer_complete_{};
};

} // namespace a0::phase0::experimental
