#include "a0/phase0/experimental/wpd_recording_destination_probe_port.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
using Kind = SettingsCommandKind;
using Mode = RecordingDestinationSessionMode;

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

WpdValues MakeReply() {
    WpdValues reply;
    Check(CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&reply)) == S_OK,
        "could not create a synthetic reply");
    Check(reply->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, S_OK) == S_OK, "could not set the synthetic reply status");
    return reply;
}

struct Camera {
    BYTE live{};
    BYTE destination{};
    bool admitted{true};
    bool refuse_data{};
    bool lose_ownership_after_data{};
    std::array<int, 3> writes{};
    std::array<int, 3> reads{};
    std::wstring context;
    std::vector<BYTE> payload;
    bool writing{};
    bool data_seen{};
    bool wrong_request{};

    void RequireRequest(bool allowed, const char* message) {
        if (allowed) return;
        wrong_request = true;
        throw std::runtime_error(message);
    }

    WpdLiveViewExchange Dispatch(IPortableDeviceValues* request) {
        const auto shape = InspectSettingsRequest(request);
        RequireRequest(admitted && shape.has_value(), "a request arrived without verified ownership");
        auto reply = MakeReply();
        switch (shape->kind) {
        case Kind::ExecuteWithDataToRead: {
            RequireRequest(context.empty() && shape->arguments.size() == 1, "unexpected read begin");
            const auto property = shape->arguments.front();
            if (shape->opcode == 0x1015 && property == 0xd1a2) {
                ++reads[0];
                payload = {live};
            } else if (shape->opcode == 0x1015 && property == 0xd10b) {
                ++reads[1];
                payload = {destination};
            } else {
                RequireRequest(shape->opcode == 0x1014 && property == 0xd10b, "an unrelated property was read");
                ++reads[2];
                // Property, UInt8, writable, default/current, enum of Card and CameraMemory.
                payload = {0x0b, 0xd1, 0x02, 0, 1, 0, destination, 2, 2, 0, 0, 1};
            }
            context = L"read-" + std::to_wstring(reads[0] + reads[1] + reads[2]);
            Check(reply->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, context.c_str()) == S_OK &&
                reply->SetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, payload.size()) == S_OK,
                "could not construct the read begin reply");
            break;
        }
        case Kind::ReadData: {
            DWORD requested{};
            RequireRequest(!writing && !context.empty() && shape->context == context &&
                request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, &requested) == S_OK &&
                requested == payload.size(), "read does not belong to its transfer");
            Check(reply->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ, requested) == S_OK &&
                reply->SetBufferValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, payload.data(), requested) == S_OK,
                "could not construct the data reply");
            break;
        }
        case Kind::ExecuteWithDataToWrite: {
            ULONGLONG size{};
            RequireRequest(context.empty() && shape->opcode == 0x1016 && shape->arguments == std::vector<std::uint32_t>{0xd10b} &&
                request->GetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, &size) == S_OK &&
                size == 1 && live == 0 && destination == 0 && writes[0] == 0,
                "write begin must be one byte of recording destination and happen once");
            ++writes[0];
            writing = true;
            context = L"write-1";
            Check(reply->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, context.c_str()) == S_OK,
                "could not construct the write begin reply");
            break;
        }
        case Kind::WriteData: {
            DWORD size{};
            PROPVARIANT value{};
            const bool fixed_byte = request->GetValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, &value) == S_OK &&
                value.vt == (VT_VECTOR | VT_UI1) && value.caub.cElems == 1 && value.caub.pElems && value.caub.pElems[0] == 1;
            PropVariantClear(&value);
            RequireRequest(writing && shape->context == context && !data_seen && fixed_byte &&
                request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_WRITE, &size) == S_OK && size == 1,
                "write data must use its own context and the fixed camera-memory byte");
            ++writes[1];
            data_seen = true;
            if (lose_ownership_after_data) admitted = false;
            Check(reply->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_WRITTEN, refuse_data ? 0 : 1) == S_OK,
                "could not construct the write data reply");
            break;
        }
        case Kind::EndDataTransfer:
            RequireRequest(!context.empty() && shape->context == context, "END must use its own context once");
            if (writing) {
                ++writes[2];
                if (data_seen && !refuse_data) destination = 1;
                writing = false;
            }
            context.clear();
            Check(reply->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, 0x2001) == S_OK,
                "could not construct the end reply");
            break;
        default:
            RequireRequest(false, "an unrelated operation reached the synthetic camera");
        }
        return {S_OK, std::move(reply)};
    }

    WpdRecordingDestinationProbePort Port(Mode mode) {
        return WpdRecordingDestinationProbePort(
            [this](IPortableDeviceValues* request) { return Dispatch(request); },
            [this] { return admitted; }, mode);
    }
};

void Prepare(WpdRecordingDestinationProbePort& port) {
    Check(port.ReadLiveActive() == false, "live state must be off");
    Check(port.ReadDestination() == RecordingDestination::Card, "the initial destination is card");
    Check(port.SupportsCameraMemoryWrite(), "the descriptor must support camera memory");
}

void FixedWriteAndReadback() {
    Camera camera;
    auto port = camera.Port(Mode::Prepare);
    Prepare(port);
    Check(port.SetCameraMemoryOnce(), "the exact write should complete");
    Check(port.ReadDestination() == RecordingDestination::CameraMemory, "readback sees the camera-memory value");
    Check(!port.SetCameraMemoryOnce() && !port.SupportsCameraMemoryWrite(), "the write cannot rearm");
    Check(camera.writes == std::array{1, 1, 1} && camera.reads == std::array{2, 3, 1} &&
        camera.context.empty() && !camera.wrong_request, "one bounded transfer after immediate rechecks");
}

void RefuseWhenWriteIsIneligible() {
    Camera camera;
    auto read_only = camera.Port(Mode::ReadOnly);
    Check(read_only.ReadLiveActive() == false && read_only.ReadDestination() == RecordingDestination::Card,
        "the read-only session observes the fixed properties");
    Check(!read_only.SupportsCameraMemoryWrite() && !read_only.SetCameraMemoryOnce() &&
        camera.reads == std::array{1, 1, 0} && camera.writes == std::array{0, 0, 0},
        "the read-only connection cannot prepare or send a write");

    camera = Camera{};
    camera.destination = 1;
    auto ready = camera.Port(Mode::Prepare);
    Check(ready.ReadLiveActive() == false && ready.ReadDestination() == RecordingDestination::CameraMemory &&
        !ready.SupportsCameraMemoryWrite() && !ready.SetCameraMemoryOnce() && camera.writes == std::array{0, 0, 0},
        "an existing camera-memory setting is not changed");

    camera = Camera{};
    auto active = camera.Port(Mode::Prepare);
    Prepare(active);
    camera.live = 1;
    Check(!active.SetCameraMemoryOnce() && camera.writes == std::array{0, 0, 0}, "live view on the final check prevents a write");
}

void FinishOnlyAnOwnedTransferAfterFailure() {
    Camera camera;
    camera.refuse_data = true;
    auto short_write = camera.Port(Mode::Prepare);
    Prepare(short_write);
    Check(!short_write.SetCameraMemoryOnce() && !short_write.ReadDestination() && !short_write.SetCameraMemoryOnce(),
        "an unconfirmed data write retires the connection without a retry");
    Check(camera.writes == std::array{1, 1, 1} && camera.context.empty() && !camera.wrong_request,
        "the failed write permits only one END of its own transfer");

    camera = Camera{};
    camera.lose_ownership_after_data = true;
    auto lost = camera.Port(Mode::Prepare);
    Prepare(lost);
    Check(!lost.SetCameraMemoryOnce() && camera.writes == std::array{1, 1, 0} && !camera.wrong_request,
        "no WPD request can run after loss of verified ownership");
}

struct Apartment {
    Apartment() { Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "could not initialize the fixture's COM apartment"); }
    ~Apartment() { CoUninitialize(); }
};

} // namespace

int main() {
    try {
        const Apartment apartment;
        FixedWriteAndReadback();
        RefuseWhenWriteIsIneligible();
        FinishOnlyAnOwnedTransferAfterFailure();
    } catch (const std::exception& error) {
        std::cerr << "WPD recording destination probe port contracts: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
