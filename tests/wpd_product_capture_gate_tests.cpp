#include "a0/phase0/experimental/wpd_product_capture_gate.hpp"

#include <array>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace a0::phase0::experimental;

namespace {

using Gate = WpdProductCaptureGate;
using Op = ProductCaptureOperation;
using Session = ProductCaptureSession;

constexpr std::array<unsigned char, 1> sdram{1};
constexpr std::array<unsigned char, 1> card{0};
constexpr std::array<unsigned char, 8> object_a{1, 0, 0x01, 0xc1, 0x34, 0x12, 0xff, 0x01};
constexpr std::array<unsigned char, 8> object_b{1, 0, 0x01, 0xc1, 0x78, 0x56, 0x00, 0x02};
constexpr std::uint32_t handle_a = 0x01ff1234;
constexpr std::uint32_t handle_b = 0x02005678;

void Check(bool condition, std::string_view what) {
    if (!condition) throw std::runtime_error(std::string(what));
}

void CheckCom(HRESULT result) {
    Check(result == S_OK, "could not construct an in-process WPD value");
}

enum class Kind { WithoutData, ToRead, ToWrite };

WpdValues RawRequest(Kind kind, DWORD operation, std::initializer_list<DWORD> arguments,
    VARTYPE parameter_type = VT_UI4) {
    auto request = BuildWpdLiveViewOperation(kind == Kind::ToRead ? WpdLiveViewOperation::Frame : WpdLiveViewOperation::Start);
    if (kind == Kind::ToWrite) {
        CheckCom(request->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID,
            WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_WRITE.pid));
    }
    CheckCom(request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, operation));
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    CheckCom(request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters));
    for (const DWORD argument : arguments) {
        PROPVARIANT value{};
        value.vt = parameter_type;
        if (parameter_type == VT_UI2) value.uiVal = static_cast<USHORT>(argument);
        else value.ulVal = argument;
        CheckCom(parameters->Add(&value));
    }
    return request;
}

WpdValues Reply() {
    WpdValues reply;
    CheckCom(CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&reply)));
    CheckCom(reply->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, S_OK));
    return reply;
}

WpdLiveViewExchange FinalReply(DWORD mtp = 0x2001) {
    auto reply = Reply();
    CheckCom(reply->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, mtp));
    return {S_OK, reply};
}

WpdLiveViewExchange BeginReply(const wchar_t* context, std::uint64_t bytes) {
    auto reply = Reply();
    CheckCom(reply->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, context));
    CheckCom(reply->SetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, bytes));
    CheckCom(reply->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64));
    return {S_OK, reply};
}

WpdLiveViewExchange ChunkReply(std::span<const unsigned char> bytes) {
    auto reply = Reply();
    std::vector<unsigned char> buffer(bytes.begin(), bytes.end());
    const auto count = static_cast<DWORD>(buffer.size());
    CheckCom(reply->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ, count));
    CheckCom(reply->SetBufferValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, buffer.data(), count));
    return {S_OK, reply};
}

bool Admit(Gate& gate, const WpdValues& request, bool owner_allows = true) {
    return gate.Admit(request.Get(), owner_allows);
}

bool Admit(Gate& gate, Op operation, std::uint32_t argument = 0) {
    return Admit(gate, BuildWpdProductCaptureRequest(operation, argument));
}

void CompleteRead(Gate& gate, Op operation, std::span<const unsigned char> bytes,
    const wchar_t* context, std::uint32_t argument = 0) {
    Check(Admit(gate, operation, argument), "read begin rejected");
    gate.Observe(BeginReply(context, bytes.size()));
    Check(Admit(gate, BuildWpdLiveViewRead(context, static_cast<DWORD>(bytes.size()))), "owned data read rejected");
    gate.Observe(ChunkReply(bytes));
    Check(Admit(gate, BuildWpdLiveViewEndTransfer(context)), "owned transfer END rejected");
    gate.Observe(FinalReply());
}

void ConfirmShutter(Gate& gate) {
    CompleteRead(gate, Op::ReadProperty, sdram, L"session media", 0xd10b);
    Check(gate.ArmShutterOnce(sdram), "confirmed media failed to arm");
    Check(Admit(gate, Op::Shutter), "armed shutter was refused");
    gate.Observe(FinalReply());
    Check(gate.ShutterConfirmed(), "valid shutter acknowledgement was lost");
}

void PropertyTableAndWireShapes() {
    struct Width { std::uint32_t code; std::size_t minimum; std::size_t maximum; };
    constexpr std::array<Width, 11> expected{{
        {0xd1a2, 1, 1}, {0x5004, 1, 2}, {0x5003, 1, 128}, {0xd10b, 1, 1},
        {0x500e, 2, 2}, {0xd054, 1, 1}, {0x500f, 2, 2}, {0x500d, 4, 4},
        {0x5007, 2, 2}, {0x5005, 2, 2}, {0x500b, 2, 2},
    }};
    Check(kProductCaptureProperties.size() == expected.size(), "property table does not have eleven rows");
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const auto& row = kProductCaptureProperties[index];
        const auto& width = expected[index];
        Check(row.code == width.code && row.minimum_bytes == width.minimum && row.maximum_bytes == width.maximum,
            "property code or length changed");
        Gate gate(Session::Preflight);
        Check(Admit(gate, Op::ReadProperty, row.code), "listed property refused");
        gate.TransportFailed();
    }

    Gate gate(Session::Capture);
    for (const DWORD code : {0x1016u, 0x9207u, 0x90c2u, 0x9204u, 0x9205u, 0x90c1u, 0x90cbu, 0x100eu}) {
        Check(!Admit(gate, RawRequest(Kind::WithoutData, code, {})), "forbidden no-data command accepted");
        Check(!Admit(gate, RawRequest(Kind::ToRead, code, {1})), "forbidden read command accepted");
        Check(!Admit(gate, RawRequest(Kind::ToWrite, code, {1})), "write command accepted");
    }
    for (const DWORD property : {0x500au, 0x5001u, 0xd16au, 0xd100u, 0x10000u | 0x5004u}) {
        Check(!Admit(gate, RawRequest(Kind::ToRead, 0x1015, {property})), "unlisted property accepted");
    }
    Check(!Admit(gate, RawRequest(Kind::ToRead, 0x10000u | 0x1015u, {0x5004})), "high opcode bits ignored");
    Check(!Admit(gate, RawRequest(Kind::ToRead, 0x1015, {0x5004}, VT_UI2)), "wrong argument type accepted");
    Check(!Admit(gate, RawRequest(Kind::WithoutData, 0x1015, {0x5004})), "property read in wrong command accepted");
    Check(!Admit(gate, RawRequest(Kind::ToRead, 0x1015, {0x5004, 0})), "extra argument accepted");
    Check(!Admit(gate, RawRequest(Kind::ToRead, 0x90c8, {})), "DeviceReady with data accepted");
    Check(Admit(gate, Op::DeviceReady), "DeviceReady refused");
    gate.Observe(FinalReply());
    Check(!gate.Closed(), "DeviceReady closed the gate");
}

void RecordingMediaAndFixedValues() {
    const std::array<unsigned char, 2> wide_sdram{1, 0};
    const std::array<unsigned char, 1> undocumented{2};
    const std::array<unsigned char, 1> all_ones{0xff};
    Check(ProductCapturePropertyDataAllowed(0xd10b, sdram), "one-byte SDRAM refused");
    for (const auto bytes : {std::span<const unsigned char>{}, std::span<const unsigned char>{wide_sdram},
            std::span<const unsigned char>{card}, std::span<const unsigned char>{undocumented},
            std::span<const unsigned char>{all_ones}}) {
        Check(!ProductCapturePropertyDataAllowed(0xd10b, bytes), "invalid recording medium accepted");
    }
    const std::array<unsigned char, 2> fine{2, 0};
    const std::array<unsigned char, 2> wrong_quality{2, 1};
    const std::array<unsigned char, 3> oversized_quality{2, 0, 0};
    Check(ProductCapturePropertyDataAllowed(0x5004, std::span(fine).first(1)) &&
            ProductCapturePropertyDataAllowed(0x5004, fine), "one- or two-byte JPEG Fine refused");
    Check(!ProductCapturePropertyDataAllowed(0x5004, wrong_quality) &&
            !ProductCapturePropertyDataAllowed(0x5004, oversized_quality), "wrong JPEG quality accepted");
    const std::array<unsigned char, 21> full_size{10, '7', 0, '3', 0, '6', 0, '0', 0, 'x', 0, '4', 0, '9', 0, '1', 0, '2', 0, 0, 0};
    auto wrong_size = full_size;
    wrong_size[17] = '3';
    Check(ProductCapturePropertyDataAllowed(0x5003, full_size), "documented image size refused");
    Check(!ProductCapturePropertyDataAllowed(0x5003, wrong_size) &&
            !ProductCapturePropertyDataAllowed(0x5003, std::span(full_size).first(20)), "invalid image size accepted");
    Check(ProductCapturePropertyDataAllowed(0xd1a2, card) && !ProductCapturePropertyDataAllowed(0xd1a2, sdram), "Live View off rule changed");
    Check(ProductCapturePropertyDataAllowed(0xd054, card) && !ProductCapturePropertyDataAllowed(0xd054, sdram), "ISO auto off rule changed");
    Check(ProductCapturePropertyDataAllowed(0x500e, wide_sdram) && !ProductCapturePropertyDataAllowed(0x500e, sdram), "manual exposure is two bytes");

    Gate changed(Session::Capture);
    CompleteRead(changed, Op::ReadProperty, sdram, L"media before change", 0xd10b);
    CompleteRead(changed, Op::ReadProperty, card, L"media before shutter", 0xd10b);
    Check(!changed.ArmShutterOnce(sdram) && !Admit(changed, Op::Shutter) && !changed.ShutterAttempted(),
        "SDRAM at preflight and card before shutter sent a shutter");

    Gate bad_preflight(Session::Capture);
    CompleteRead(bad_preflight, Op::ReadProperty, sdram, L"media restored after preflight", 0xd10b);
    Check(!bad_preflight.ArmShutterOnce(card) && !Admit(bad_preflight, Op::Shutter),
        "capture media bypassed an earlier card result");

    Gate stale_media(Session::Capture);
    constexpr std::array<unsigned char, 8> storage_changed{1, 0, 0x04, 0x40, 0, 0, 0, 0};
    CompleteRead(stale_media, Op::ReadProperty, sdram, L"old media proof", 0xd10b);
    CompleteRead(stale_media, Op::ReadEvents, storage_changed, L"storage changed");
    Check(!stale_media.ArmShutterOnce(sdram) && !Admit(stale_media, Op::Shutter),
        "storage change left a usable media result");
}

void ShutterIsSingleUse() {
    Gate preflight(Session::Preflight);
    CompleteRead(preflight, Op::ReadProperty, sdram, L"preflight media", 0xd10b);
    Check(!preflight.ArmShutterOnce(sdram) && !Admit(preflight, Op::Shutter), "preflight sent a shutter");

    Gate unarmed(Session::Capture);
    Check(!Admit(unarmed, Op::Shutter), "unarmed shutter accepted");
    Check(!unarmed.ArmShutterOnce(sdram), "capture media read was bypassed");
    Check(!unarmed.AuthorizeObject(handle_a), "authorization preceded the shutter");

    Gate refused(Session::Capture);
    CompleteRead(refused, Op::ReadProperty, sdram, L"refused media", 0xd10b);
    Check(refused.ArmShutterOnce(sdram), "arm failed before refusal case");
    Check(!Admit(refused, BuildWpdProductCaptureRequest(Op::Shutter), false), "caller refusal was ignored");
    Check(!refused.ArmShutterOnce(sdram) && !Admit(refused, Op::Shutter) && !refused.ShutterAttempted(),
        "refused shutter left a reusable arm");

    Gate malformed(Session::Capture);
    CompleteRead(malformed, Op::ReadProperty, sdram, L"malformed media", 0xd10b);
    Check(malformed.ArmShutterOnce(sdram), "arm failed before malformed request");
    Check(!Admit(malformed, RawRequest(Kind::WithoutData, 0x90c0, {0xffff})), "truncated SDRAM argument accepted");
    Check(!Admit(malformed, Op::Shutter), "malformed request left a reusable arm");

    Gate confirmed(Session::Capture);
    ConfirmShutter(confirmed);
    Check(!confirmed.ArmShutterOnce(sdram) && !Admit(confirmed, Op::Shutter), "second shutter accepted");

    Gate uncertain(Session::Capture);
    CompleteRead(uncertain, Op::ReadProperty, sdram, L"uncertain media", 0xd10b);
    Check(uncertain.ArmShutterOnce(sdram) && Admit(uncertain, Op::Shutter), "shutter refused before failure case");
    uncertain.TransportFailed();
    Check(uncertain.ShutterAttempted() && !uncertain.ShutterConfirmed() && uncertain.Closed() &&
            !Admit(uncertain, Op::Shutter), "an uncertain shutter was eligible for retry");
}

void TransferContextsAndCleanup() {
    Gate gate(Session::Preflight);
    Gate peer(Session::Preflight);
    Check(!Admit(gate, BuildWpdLiveViewEndTransfer(L"old")), "END accepted without begin");
    Check(Admit(gate, Op::ReadEvents) && Admit(peer, Op::ReadEvents), "events begin refused");
    gate.Observe(BeginReply(L"owned", 2));
    peer.Observe(BeginReply(L"peer", 2));
    Check(!Admit(gate, BuildWpdLiveViewRead(L"peer", 2)) && !Admit(gate, BuildWpdLiveViewEndTransfer(L"peer")),
        "a peer's transfer context was accepted");
    auto empty = BuildWpdLiveViewRead(L"owned", 2);
    CheckCom(empty->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, L""));
    Check(!Admit(gate, empty), "empty context accepted");
    Check(!Admit(gate, BuildWpdLiveViewRead(L"owned", 3)), "read longer than the known transfer");
    Check(Admit(gate, BuildWpdLiveViewRead(L"owned", 2)), "own read was not accepted");
    Check(!Admit(gate, BuildWpdLiveViewRead(L"owned", 2)), "a read was admitted before its predecessor returned");
    constexpr std::array<unsigned char, 2> no_events{0, 0};
    gate.Observe(ChunkReply(no_events));
    Check(!Admit(gate, BuildWpdLiveViewRead(L"owned", 1)), "an extra read was accepted past the known total");
    Check(Admit(gate, BuildWpdLiveViewEndTransfer(L"owned")), "valid END refused");
    Check(!Admit(gate, BuildWpdLiveViewEndTransfer(L"owned")), "END was accepted twice");
    gate.Observe(FinalReply());
    Check(Admit(gate, Op::ReadEvents), "successfully closed transfer did not free the gate");
    gate.Observe(BeginReply(L"next", 2));
    Check(!Admit(gate, BuildWpdLiveViewRead(L"owned", 2)) && !Admit(gate, BuildWpdLiveViewEndTransfer(L"owned")),
        "the prior transfer context was accepted");

    Check(Admit(gate, BuildWpdLiveViewRead(L"next", 2)), "read not dispatched before failure");
    gate.TransportFailed();
    Check(!Admit(gate, BuildWpdLiveViewRead(L"next", 2)), "failed read could be retried");
    Check(!Admit(gate, BuildWpdLiveViewEndTransfer(L"next"), false), "cleanup bypassed owner");
    Check(Admit(gate, BuildWpdLiveViewEndTransfer(L"next")), "failed read could not finish cleanup");
    gate.Observe(FinalReply());
    Check(gate.Closed() && !Admit(gate, Op::ReadEvents), "failed transfer did not close the session gate");
}

void ObjectAttributionAndTerminalEvents() {
    Gate before(Session::Preflight);
    CompleteRead(before, Op::ReadEvents, object_a, L"preflight object");
    Check(before.Closed() && !before.AuthorizeObject(handle_a), "pre-shutter object was accepted");

    Gate camera_a(Session::Capture);
    Gate camera_b(Session::Capture);
    ConfirmShutter(camera_a);
    ConfirmShutter(camera_b);
    Check(!Admit(camera_a, Op::ReadObjectInfo, handle_a) && !Admit(camera_a, Op::ReadObject, handle_a),
        "object reads preceded authorization");
    CompleteRead(camera_a, Op::ReadEvents, object_a, L"left event");
    CompleteRead(camera_b, Op::ReadEvents, object_b, L"right event");
    Check(!camera_a.AuthorizeObject(0) && !camera_a.AuthorizeObject(0xffffffffu), "reserved handle was authorized");
    Check(!camera_a.AuthorizeObject(handle_b) && !camera_b.AuthorizeObject(handle_a), "event moved between cameras");
    Check(camera_a.AuthorizeObject(handle_a) && !camera_a.AuthorizeObject(handle_a), "authorization was not single-use");
    Check(!Admit(camera_a, Op::ReadObjectInfo, handle_b), "foreign handle read accepted");
    Check(!Admit(camera_a, RawRequest(Kind::ToRead, 0x1008, {0})) &&
            !Admit(camera_a, RawRequest(Kind::ToRead, 0x1009, {0xffffffffu})), "reserved handle read accepted");
    Check(!Admit(camera_a, Op::ReadObject, handle_a), "object read preceded object info");
    constexpr std::array<unsigned char, 2> data{1, 2};
    CompleteRead(camera_a, Op::ReadObjectInfo, data, L"object info", handle_a);
    CompleteRead(camera_a, Op::ReadObject, data, L"object data", handle_a);
    Check(!Admit(camera_a, Op::ReadObjectInfo, handle_a) && !Admit(camera_a, Op::ReadObject, handle_a),
        "object transfer may be repeated");
    CompleteRead(camera_a, Op::ReadEvents, object_a, L"second object event");
    Check(camera_a.Closed() && !Admit(camera_a, Op::DeviceReady), "a second object event was not terminal");

    constexpr std::array<unsigned char, 14> card_and_object{
        2, 0, 0x02, 0x40, 0, 0, 0, 0, 0x01, 0xc1, 0x34, 0x12, 0xff, 0x01
    };
    Gate card_image(Session::Capture);
    ConfirmShutter(card_image);
    CompleteRead(card_image, Op::ReadEvents, card_and_object, L"unexpected card image");
    Check(card_image.Closed() && !card_image.AuthorizeObject(handle_a) && !Admit(card_image, Op::ReadObject, handle_a),
        "a card notification allowed object import");

    constexpr std::array<unsigned char, 14> two_objects{
        2, 0, 0x01, 0xc1, 0x34, 0x12, 0xff, 0x01, 0x01, 0xc1, 0x78, 0x56, 0x00, 0x02
    };
    Gate ambiguous(Session::Capture);
    ConfirmShutter(ambiguous);
    CompleteRead(ambiguous, Op::ReadEvents, two_objects, L"ambiguous object notification");
    Check(ambiguous.Closed() && !ambiguous.AuthorizeObject(handle_a) && !ambiguous.AuthorizeObject(handle_b),
        "two objects in a single reply allowed an import");
}

} // namespace

int main() {
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized)) return EXIT_FAILURE;
    int result = EXIT_SUCCESS;
    try {
        PropertyTableAndWireShapes();
        RecordingMediaAndFixedValues();
        ShutterIsSingleUse();
        TransferContextsAndCleanup();
        ObjectAttributionAndTerminalEvents();
    } catch (const std::exception& error) {
        std::cerr << "Product capture gate: " << error.what() << '\n';
        result = EXIT_FAILURE;
    }
    CoUninitialize();
    return result;
}
