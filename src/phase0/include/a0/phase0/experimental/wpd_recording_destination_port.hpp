#pragma once

#include "a0/phase0/experimental/recording_destination_preparation.hpp"
#include "a0/phase0/experimental/d810_settings.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include <PortableDevice.h>
#include <WpdMtpExtensions.h>
#include <algorithm>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// One port belongs to one verified connection. The caller owns the lease and
// watchdog. Only fixed recording destination requests reach its exchange.
class WpdRecordingDestinationPort {
public:
    using Exchange = std::function<WpdLiveViewExchange(IPortableDeviceValues*)>;

    WpdRecordingDestinationPort(Exchange exchange,
        std::function<bool()> may_continue, RecordingDestinationSessionMode mode)
        : exchange_(std::move(exchange)), may_continue_(std::move(may_continue)), mode_(mode) {
        if (!exchange_ || !may_continue_) throw std::invalid_argument("missing recording destination probe transport");
    }
    WpdRecordingDestinationPort(const WpdRecordingDestinationPort&) = delete;
    WpdRecordingDestinationPort& operator=(const WpdRecordingDestinationPort&) = delete;

    std::optional<bool> ReadLiveActive() {
        live_off_ = false;
        const auto payload = Read(ReadKind::Live);
        if (!payload || payload->size() != 1 || payload->front() > 1) {
            retired_ = true;
            return std::nullopt;
        }
        live_off_ = payload->front() == 0;
        if (!live_off_) retired_ = true;
        return !live_off_;
    }

    std::optional<RecordingDestination> ReadDestination() {
        destination_.reset();
        if (live_off_) {
            const auto payload = Read(ReadKind::Destination);
            if (payload && payload->size() == 1) {
                switch (payload->front()) {
                case kCard: destination_ = RecordingDestination::Card; break;
                case kCameraMemory: destination_ = RecordingDestination::CameraMemory; break;
                default: destination_ = RecordingDestination::Unknown; break;
                }
            }
        }
        if (!destination_ || destination_ == RecordingDestination::Unknown) retired_ = true;
        return destination_;
    }

    bool SupportsCameraMemoryWrite() {
        descriptor_allows_write_ = false;
        if (!MayPrepare()) return false;
        const auto payload = Read(ReadKind::Descriptor);
        if (!payload) return false;
        // The shared descriptor parser uses the code and type from this spec.
        // The diagnostic property is not added to the general settings table.
        constexpr D810SettingSpec spec{
            .id = D810SettingId{}, .code = kRecordingDestination, .type = D810ValueType::Uint8,
            .name = "Recording destination", .in_table = false,
        };
        const auto parsed = ParseD810PropDesc(*payload, spec);
        if (!parsed.Ok() || !parsed.desc.Writable() || parsed.desc.current_value != kCard) return false;
        const auto& desc = parsed.desc;
        if (desc.form_flag == 2) {
            descriptor_allows_write_ = std::ranges::find(desc.values, kCameraMemory) != desc.values.end();
        } else if (desc.form_flag == 1 && desc.range_min <= kCameraMemory && kCameraMemory <= desc.range_max) {
            descriptor_allows_write_ = (kCameraMemory - desc.range_min) % desc.range_step == 0;
        }
        return descriptor_allows_write_;
    }

    bool SetCameraMemoryOnce(const std::function<bool()>& may_write = {}) {
        if (!MayPrepare() || !descriptor_allows_write_) return false;
        write_attempted_ = true;
        descriptor_allows_write_ = false;
        // Observe both prerequisites immediately before the fixed command. An
        // unsolicited change between the previous observations refuses the write.
        if (ReadLiveActive() != std::optional<bool>(false) || ReadDestination() != RecordingDestination::Card) {
            retired_ = true;
            return false;
        }
        if (may_write && !may_write()) {
            retired_ = true;
            return false;
        }
        bool completed = false;
        try { completed = WriteCameraMemory(); }
        catch (...) {}
        if (!completed) retired_ = true;
        return completed;
    }

private:
    static constexpr std::uint16_t kRecordingDestination = 0xd10b;
    static constexpr unsigned char kCard = 0;
    static constexpr unsigned char kCameraMemory = 1;

    enum class ReadKind { Live, Destination, Descriptor };

    bool MayPrepare() const noexcept {
        return mode_ == RecordingDestinationSessionMode::Prepare && !retired_ &&
            live_off_ && destination_ == RecordingDestination::Card && !write_attempted_;
    }

    WpdLiveViewExchange Send(IPortableDeviceValues* request) {
        if (!may_continue_()) throw std::runtime_error("recording destination probe cannot access this session");
        return exchange_(request);
    }

    class ReadChannel final : public WpdLiveViewCommandChannel {
    public:
        explicit ReadChannel(WpdRecordingDestinationPort& port) : port_(port) {}
    private:
        WpdLiveViewExchange Dispatch(IPortableDeviceValues* request) override { return port_.Send(request); }
        WpdRecordingDestinationPort& port_;
    };

    std::optional<std::vector<unsigned char>> Read(ReadKind kind) {
        if (retired_) return std::nullopt;
        ReadChannel channel(*this);
        WpdLiveViewTransferOptions options;
        options.may_continue = may_continue_;
        options.may_cleanup = may_continue_;
        options.begin_request = [kind] {
            switch (kind) {
            case ReadKind::Live: return BuildPropertyCommand(WpdLiveViewOperation::Frame, 0x1015, kD810LiveStateCode);
            case ReadKind::Destination: return BuildPropertyCommand(WpdLiveViewOperation::Frame, 0x1015, kRecordingDestination);
            case ReadKind::Descriptor: return BuildPropertyCommand(WpdLiveViewOperation::Frame, 0x1014, kRecordingDestination);
            }
            throw std::invalid_argument("unknown recording destination probe read");
        };
        options.max_payload_bytes = kind == ReadKind::Descriptor ? kD810PropDescMaxBytes : 1;
        options.max_chunk_bytes = static_cast<DWORD>(options.max_payload_bytes);
        options.max_read_commands = kind == ReadKind::Descriptor ? 8 : 2;
        auto result = ReadWpdLiveViewPayload(channel, options);
        if (!result.Ok()) {
            retired_ = true;
            return std::nullopt;
        }
        return std::move(result.payload);
    }

    static WpdValues BuildPropertyCommand(WpdLiveViewOperation operation, DWORD opcode, DWORD property) {
        auto request = BuildWpdLiveViewOperation(operation);
        Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
        PROPVARIANT parameter{};
        parameter.vt = VT_UI4;
        parameter.ulVal = property;
        if (request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode) != S_OK ||
            request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters) != S_OK ||
            !parameters || parameters->Add(&parameter) != S_OK)
            throw std::runtime_error("cannot build the fixed recording destination property request");
        return request;
    }

    static WpdValues BuildWriteBegin() {
        auto request = BuildPropertyCommand(WpdLiveViewOperation::Start, 0x1016, kRecordingDestination);
        if (request->SetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_WRITE.fmtid) != S_OK ||
            request->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_WRITE.pid) != S_OK ||
            request->SetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, 1) != S_OK) {
            throw std::runtime_error("cannot build the fixed recording destination write");
        }
        return request;
    }

    static WpdValues BuildWriteData(const std::wstring& context) {
        WpdValues request;
        BYTE camera_memory = kCameraMemory;
        if (CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&request)) != S_OK ||
            request->SetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY, WPD_COMMAND_MTP_EXT_WRITE_DATA.fmtid) != S_OK ||
            request->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, WPD_COMMAND_MTP_EXT_WRITE_DATA.pid) != S_OK ||
            request->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, context.c_str()) != S_OK ||
            request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_WRITE, 1) != S_OK ||
            request->SetBufferValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, &camera_memory, 1) != S_OK) {
            throw std::runtime_error("cannot build the fixed recording destination payload");
        }
        return request;
    }

    static std::wstring WriteContext(const WpdLiveViewExchange& begin) {
        if (!InspectWpdLiveViewCommand(begin.status, begin.results.Get(), false).Ok()) return {};
        PROPVARIANT value{};
        std::wstring context;
        if (begin.results->GetValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, &value) == S_OK &&
            value.vt == VT_LPWSTR && value.pwszVal) {
            const auto length = wcsnlen_s(value.pwszVal, WpdLiveViewMaxContextCharacters + 1);
            if (length > 0 && length <= WpdLiveViewMaxContextCharacters) context.assign(value.pwszVal, length);
        }
        PropVariantClear(&value);
        return context;
    }

    static bool WriteDataAccepted(const WpdLiveViewExchange& reply) {
        if (!InspectWpdLiveViewCommand(reply.status, reply.results.Get(), false).Ok()) return false;
        PROPVARIANT value{};
        const bool accepted = reply.results->GetValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_WRITTEN, &value) == S_OK &&
            value.vt == VT_UI4 && value.ulVal == 1;
        PropVariantClear(&value);
        return accepted;
    }

    bool WriteCameraMemory() {
        const auto begin = Send(BuildWriteBegin().Get());
        const auto context = WriteContext(begin);
        if (context.empty()) return false;

        bool data_accepted = false;
        try { data_accepted = WriteDataAccepted(Send(BuildWriteData(context).Get())); }
        catch (...) {}
        // A known context permits one guarded END, including after a data error.
        // No other request is sent if the write or its completion is unconfirmed.
        const auto end = Send(BuildWpdLiveViewEndTransfer(context).Get());
        return InspectWpdLiveViewCommand(end.status, end.results.Get(), true).Ok() && data_accepted;
    }

    Exchange exchange_;
    std::function<bool()> may_continue_;
    RecordingDestinationSessionMode mode_;
    std::optional<RecordingDestination> destination_;
    bool live_off_{};
    bool descriptor_allows_write_{};
    bool write_attempted_{};
    bool retired_{};
};

} // namespace a0::phase0::experimental
