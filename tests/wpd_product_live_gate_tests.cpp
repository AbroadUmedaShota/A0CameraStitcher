// Contracts of the product Live View send gate (ADR-0036 decision 2, item 1-a).
// In-process WPD value objects only: no device, no camera, no transport.
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area.hpp"
#include "a0/phase0/experimental/d810_preview.hpp"
#include "a0/phase0/experimental/preview_focus.hpp"
#include "a0/phase0/experimental/preview_af_point.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace a0::phase0::experimental;
namespace {
int failures = 0, checks = 0;
void check(bool value, const char* what = "") {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED check " << checks << " " << what << "\n";
    }
}
using Clock = WpdProductLiveGate::Clock;
using Time = Clock::time_point;
const Time t0 = Clock::now();
Time After(std::chrono::milliseconds offset) { return t0 + offset; }

enum class Kind { WithoutData, ToRead, ToWrite };

// An execute-style request of a given command kind with an operation and UINT32 arguments.
WpdValues Exec(Kind kind, DWORD opcode, std::initializer_list<DWORD> arguments) {
    auto request = BuildWpdLiveViewOperation(kind == Kind::ToRead ? WpdLiveViewOperation::Frame : WpdLiveViewOperation::Start);
    if (kind == Kind::ToWrite)
        request->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_WRITE.pid);
    request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode);
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters);
    for (const auto argument : arguments) {
        PROPVARIANT value{};
        value.vt = VT_UI4;
        value.ulVal = argument;
        parameters->Add(&value);
    }
    return request;
}
WpdValues ExecTyped(Kind kind, DWORD opcode, VARTYPE type, DWORD argument) {
    auto request = Exec(kind, opcode, {});
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
    request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters);
    PROPVARIANT value{};
    value.vt = type;
    value.ulVal = argument;
    parameters->Add(&value);
    return request;
}
WpdValues Start() { return Exec(Kind::WithoutData, 0x9201, {}); }
WpdValues Stop() { return Exec(Kind::WithoutData, 0x9202, {}); }
WpdValues Ready() { return Exec(Kind::WithoutData, 0x90c8, {}); }
WpdValues Frame() { return Exec(Kind::ToRead, 0x9203, {}); }
WpdValues Property(DWORD code) { return Exec(Kind::ToRead, 0x1015, {code}); }
WpdValues ReadOf(const wchar_t* context, DWORD bytes = 16) { return BuildWpdLiveViewRead(context, bytes); }
WpdValues EndOf(const wchar_t* context) { return BuildWpdLiveViewEndTransfer(context); }
WpdValues ReadWithBytes(const wchar_t* context, DWORD bytes) {
    auto request = ReadOf(context, 16);
    request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, bytes);
    return request;
}
WpdValues WithCommand(WpdValues request, const PROPERTYKEY& command) {
    request->SetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY, command.fmtid);
    request->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, command.pid);
    return request;
}

WpdValues Reply(bool final_reply = false, DWORD mtp = 0x2001) {
    WpdValues result;
    CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&result));
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, S_OK);
    if (final_reply) result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, mtp);
    return result;
}
WpdLiveViewExchange BeginReply(const wchar_t* context, std::uint64_t total = 8) {
    auto result = Reply();
    result->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, context);
    result->SetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, total);
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64);
    return {S_OK, result};
}
WpdLiveViewExchange FinalReply(DWORD mtp = 0x2001) { return {S_OK, Reply(true, mtp)}; }
// The reply to a READ_DATA that delivered `count` bytes (at most 16).
WpdLiveViewExchange ReadReply(DWORD count = 4) {
    static unsigned char bytes[16]{};
    auto result = Reply();
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ, count);
    result->SetBufferValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, bytes, count);
    return {S_OK, result};
}
WpdLiveViewExchange CommandFailedReply() {
    auto result = Reply();
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, E_FAIL);
    return {S_OK, result};
}
// The reply of a begin that names no transfer, in several shapes.
WpdLiveViewExchange NoTransferReply(int variant) {
    if (variant == 0) return CommandFailedReply();
    if (variant == 1) return {E_FAIL, nullptr};
    if (variant == 2) return {S_OK, Reply()}; // success without a context
    return {S_OK, nullptr};
}
// The reply of an execute-style request that does not say whether it was done, in several shapes.
WpdLiveViewExchange UnclearReply(int variant) {
    if (variant == 0) return CommandFailedReply();
    if (variant == 1) return {E_FAIL, nullptr};
    return {S_OK, nullptr};
}
// The reply of an END that does not confirm, in several shapes.
WpdLiveViewExchange UnconfirmedEndReply(int variant) {
    if (variant == 0) return FinalReply(0x2005);
    if (variant == 1) return CommandFailedReply();
    if (variant == 2) return {E_FAIL, nullptr};
    return {S_OK, Reply()}; // no MTP response code
}

bool Admits(const WpdValues& request) {
    WpdProductLiveGate gate;
    return gate.Admit(request.Get(), t0);
}
void StartUp(WpdProductLiveGate& gate, Time now = t0) {
    check(gate.Admit(Start().Get(), now), "start up: Start admitted");
    gate.Observe(FinalReply());
}
bool AdmitsStarted(const WpdValues& request) {
    WpdProductLiveGate gate;
    StartUp(gate);
    return gate.Admit(request.Get(), t0);
}
// A started gate with a transfer open under `context`.
void OpenTransfer(WpdProductLiveGate& gate, const wchar_t* context) {
    StartUp(gate);
    check(gate.Admit(Frame().Get(), t0), "open: begin admitted");
    gate.Observe(BeginReply(context));
    check(gate.TransferOpen() && !gate.Closed(), "open: transfer open");
}
// A started gate closed by a begin that names no transfer, at `when`.
void CloseStarted(WpdProductLiveGate& gate, Time when) {
    StartUp(gate, when);
    check(gate.Admit(Frame().Get(), when), "close: begin admitted");
    gate.Observe(NoTransferReply(0));
    check(gate.Closed(), "close: closed");
}

void AdmittedShapes() {
    check(Admits(Start()), "fresh: start 0x9201");
    check(Admits(Ready()), "fresh: device ready 0x90c8");
    for (const auto code : kProductLivePropertyCodes) check(Admits(Property(code)), "fresh: 0x1015 listed code");
    check(!Admits(Frame()), "fresh: frame needs Start");
    check(!Admits(Stop()), "fresh: stop needs Start");
    check(AdmitsStarted(Stop()), "started: stop 0x9202");
    check(AdmitsStarted(Ready()), "started: device ready");
    check(AdmitsStarted(Frame()), "started: frame 0x9203");
    for (const auto code : kProductLivePropertyCodes) check(AdmitsStarted(Property(code)), "started: 0x1015 listed code");
    check(!AdmitsStarted(Start()), "started: a second Start");
    check(kProductLivePropertyCodes.size() == 3 && IsProductLivePropertyCode(0xd1a2) && IsProductLivePropertyCode(0xd1a4) &&
        IsProductLivePropertyCode(0xd061), "the list is exactly D1A2 D1A4 D061");
    // Whatever the product gate admits at the shape level, the development gate admits too: the product list is
    // not wider than the development one.
    for (const auto& request : {Start(), Stop(), Ready(), Frame(), Property(0xd1a2), Property(0xd1a4), Property(0xd061)})
        check(AllowedD810PreviewRequest(request.Get()), "product shape is inside the development list");
    {
        WpdProductLiveGate gate;
        check(gate.Admit(Ready().Get(), t0), "ready");
        gate.Observe(FinalReply());
        StartUp(gate);
        check(!gate.Closed() && !gate.TransferOpen() && gate.Admitted() == 2 && gate.Rejected() == 0, "no transfer after start");
    }
    {   // After Stop only DeviceReady is admitted (the confirmation).
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Stop().Get(), t0), "stop");
        check(!gate.Admit(Ready().Get(), t0), "one request in flight");
        gate.Observe(FinalReply());
        check(gate.Finished() && !gate.Closed(), "finished after stop");
        for (const auto& request : {Start(), Stop(), Frame(), Property(0xd1a2), ReadOf(L"c1"), EndOf(L"c1"), Exec(Kind::WithoutData, 0x90c1, {})})
            check(!gate.Admit(request.Get(), t0), "nothing but DeviceReady after Stop");
        check(gate.Admit(Ready().Get(), t0), "the confirmation");
        gate.Observe(FinalReply());
        gate.TransportFailed();
        for (const auto& request : {Start(), Stop(), Ready(), Frame(), Property(0xd1a2)})
            check(!gate.Admit(request.Get(), t0), "nothing after Stop and a late failure");
    }
}

void RefusedOperations() {
    // Every refused operation, in every command kind, with and without arguments of the shapes that the admitted
    // operations use, for a fresh gate and for a started one.
    const std::vector<DWORD> refused{0x1016, 0x1014, 0x1017, 0x100e, 0x90c0, 0x9204, 0x9205, 0x9206, 0x9207, 0x90c1, 0x90c2,
        0x90c7, 0x90c9, 0x90cb, 0x9200, 0x9208, 0x0000, 0xffff, 0x00019201, 0x00019203, 0x00011015, 0x80009201, 0x000190c8,
        0xffff9202};
    std::size_t tried = 0;
    for (const auto opcode : refused) {
        for (const auto kind : {Kind::WithoutData, Kind::ToRead, Kind::ToWrite}) {
            const WpdValues requests[]{Exec(kind, opcode, {}), Exec(kind, opcode, {0}), Exec(kind, opcode, {1, 10}),
                Exec(kind, opcode, {0xd1a2}), Exec(kind, opcode, {0xd1a4}), Exec(kind, opcode, {2, 10}),
                Exec(kind, opcode, {0x500d, 0, 0})};
            for (const auto& request : requests) {
                for (const bool started : {false, true}) {
                    WpdProductLiveGate gate;
                    if (started) StartUp(gate);
                    const auto before = gate.Admitted();
                    check(!gate.Admit(request.Get(), t0), "refused operation");
                    check(!gate.Closed() && gate.Admitted() == before && gate.Rejected() == 1, "a refusal changes nothing");
                    ++tried;
                }
            }
        }
    }
    check(tried == refused.size() * 3 * 7 * 2, "sweep size");
    // Where the development gate admits the request, the product gate refuses it.
    check(AllowedD810PreviewRequest(Exec(Kind::WithoutData, 0x9204, {1, 10}).Get()) && !AdmitsStarted(Exec(Kind::WithoutData, 0x9204, {1, 10})), "0x9204 refused");
    check(AllowedD810PreviewRequest(Exec(Kind::WithoutData, 0x9204, {2, 10}).Get()) && !AdmitsStarted(Exec(Kind::WithoutData, 0x9204, {2, 10})), "0x9204 far refused");
    check(AllowedD810PreviewRequest(Exec(Kind::WithoutData, 0x90c1, {}).Get()) && !AdmitsStarted(Exec(Kind::WithoutData, 0x90c1, {})), "0x90c1 refused");
    check(AllowedD810PreviewRequest(ReadOf(L"unopened").Get()) && !Admits(ReadOf(L"unopened")), "READ_DATA without an open transfer refused");
    check(AllowedD810PreviewRequest(EndOf(L"unopened").Get()) && !Admits(EndOf(L"unopened")), "END without an open transfer refused");
    // Write-side commands.
    check(!Admits(WithCommand(ReadOf(L"c1"), WPD_COMMAND_MTP_EXT_WRITE_DATA)), "WRITE_DATA");
    {
        WpdProductLiveGate gate;
        OpenTransfer(gate, L"c1");
        check(!gate.Admit(WithCommand(ReadOf(L"c1"), WPD_COMMAND_MTP_EXT_WRITE_DATA).Get(), t0), "WRITE_DATA with the open context");
        check(gate.Admit(ReadOf(L"c1").Get(), t0), "the transfer is still usable after the refusal");
    }
    // A command that is not an admitted MTP extension command: other categories, and unknown ids of the MTP extension category.
    check(!Admits(WithCommand(Start(), WPD_COMMAND_OBJECT_ENUMERATION_START_FIND)), "enumeration command");
    check(!Admits(WithCommand(Start(), WPD_COMMAND_OBJECT_MANAGEMENT_DELETE_OBJECTS)), "delete command");
    check(!Admits(WithCommand(Start(), WPD_COMMAND_OBJECT_PROPERTIES_SET)), "property set command");
    check(!Admits(WithCommand(Start(), WPD_COMMAND_OBJECT_MANAGEMENT_WRITE_OBJECT_DATA)), "write object data command");
    check(!Admits(WithCommand(Start(), WPD_COMMAND_COMMON_RESET_DEVICE)), "reset command");
    check(!Admits(WithCommand(Start(), WPD_COMMAND_MTP_EXT_GET_SUPPORTED_VENDOR_OPCODES)), "MTP extension: supported opcodes");
    check(!Admits(WithCommand(Start(), WPD_COMMAND_MTP_EXT_GET_VENDOR_EXTENSION_DESCRIPTION)), "MTP extension: description");
    for (const DWORD id : {0u, 1u, 0xffffu, 0xffffffffu}) {
        PROPERTYKEY key{WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.fmtid, id};
        if (id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.pid) continue;
        check(!Admits(WithCommand(Start(), key)), "MTP extension category with an unknown id");
    }
    {   // The id of an admitted command under another category.
        PROPERTYKEY key{WPD_COMMAND_OBJECT_ENUMERATION_START_FIND.fmtid, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.pid};
        check(!Admits(WithCommand(Start(), key)), "an admitted id under another category");
    }
}

void KindAndArguments() {
    // Each admitted operation is tied to its command kind.
    check(!Admits(Exec(Kind::ToRead, 0x9201, {})), "start as data-to-read");
    check(!AdmitsStarted(Exec(Kind::ToRead, 0x9202, {})), "stop as data-to-read");
    check(!AdmitsStarted(Exec(Kind::ToRead, 0x90c8, {})), "device ready as data-to-read");
    check(!AdmitsStarted(Exec(Kind::WithoutData, 0x9203, {})), "frame as without-data");
    check(!AdmitsStarted(Exec(Kind::WithoutData, 0x1015, {0xd1a2})), "0x1015 as without-data");
    for (const DWORD opcode : {0x9201u, 0x9202u, 0x90c8u, 0x9203u}) check(!AdmitsStarted(Exec(Kind::ToWrite, opcode, {})), "admitted opcode as data-to-write");
    check(!AdmitsStarted(Exec(Kind::ToWrite, 0x1015, {0xd1a2})), "0x1015 as data-to-write");
    // Argument count and value.
    check(!Admits(Exec(Kind::WithoutData, 0x9201, {0})), "start with an argument");
    check(!AdmitsStarted(Exec(Kind::WithoutData, 0x9202, {1})), "stop with an argument");
    check(!AdmitsStarted(Exec(Kind::WithoutData, 0x90c8, {0})), "device ready with an argument");
    check(!AdmitsStarted(Exec(Kind::ToRead, 0x9203, {0})), "frame with an argument");
    check(!AdmitsStarted(Exec(Kind::ToRead, 0x1015, {})), "0x1015 without an argument");
    check(!AdmitsStarted(Exec(Kind::ToRead, 0x1015, {0xd1a2, 0xd1a4})), "0x1015 with two arguments");
    check(!AdmitsStarted(Exec(Kind::ToRead, 0x1015, {0xd1a2, 0})), "0x1015 with a listed code and an extra argument");
    // Property codes the development path reads for diagnostics, and neighbours of the listed ones.
    for (const DWORD code : {0x5001u, 0x500au, 0x500du, 0x500eu, 0xd10bu, 0xd1a6u, 0xd1b2u, 0xd1f0u, 0xd1a1u, 0xd1a3u, 0xd1a5u, 0xd060u, 0xd062u,
             0x0000u, 0xffffu}) check(!AdmitsStarted(Property(code)), "0x1015 unlisted code");
    // Full 32 bit comparison of the argument and of the operation.
    for (const DWORD code : {0x0001d1a2u, 0xffffd1a2u, 0x8000d1a4u, 0x0001d061u, 0xd1a20000u}) check(!AdmitsStarted(Property(code)), "0x1015 code with high bits");
    check(!AdmitsStarted(Exec(Kind::ToRead, 0x00011015, {0xd1a2})), "operation with high bits (0x1015)");
    check(!AdmitsStarted(Exec(Kind::ToRead, 0x00019203, {})), "operation with high bits (0x9203)");
    check(!Admits(Exec(Kind::WithoutData, 0x00019201, {})), "operation with high bits (0x9201)");
    // The argument must be a UINT32.
    check(Admits(ExecTyped(Kind::ToRead, 0x1015, VT_UI4, 0xd1a2)), "typed control: UI4 admitted");
    for (const VARENUM type : {VT_UI2, VT_I4, VT_I2, VT_UI1, VT_R4, VT_BOOL}) check(!Admits(ExecTyped(Kind::ToRead, 0x1015, static_cast<VARTYPE>(type), 0xd1a2)), "0x1015 argument of another type");
    // A request that cannot be read in full.
    {
        WpdProductLiveGate gate;
        check(!gate.Admit(nullptr, t0), "null request");
        auto no_category = Start();
        no_category->RemoveValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY);
        check(!gate.Admit(no_category.Get(), t0), "no category");
        auto no_id = Start();
        no_id->RemoveValue(WPD_PROPERTY_COMMON_COMMAND_ID);
        check(!gate.Admit(no_id.Get(), t0), "no command id");
        auto no_opcode = Start();
        no_opcode->RemoveValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE);
        check(!gate.Admit(no_opcode.Get(), t0), "no operation code");
        auto no_params = Start();
        no_params->RemoveValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS);
        check(!gate.Admit(no_params.Get(), t0), "no parameter collection");
        auto wrong_category = Start();
        wrong_category->SetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY, GUID{0x12345678, 0x1234, 0x1234, {1, 2, 3, 4, 5, 6, 7, 8}});
        check(!gate.Admit(wrong_category.Get(), t0), "unknown category");
        auto bad_opcode_type = Start();
        bad_opcode_type->SetStringValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, L"37377");
        check(!gate.Admit(bad_opcode_type.Get(), t0), "operation code of another type");
        auto id_string = Start();
        id_string->SetStringValue(WPD_PROPERTY_COMMON_COMMAND_ID, L"1");
        check(!gate.Admit(id_string.Get(), t0), "command id of another type");
        auto category_string = Start();
        category_string->SetStringValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY, L"{12345678-1234-1234-0102-030405060708}");
        check(!gate.Admit(category_string.Get(), t0), "category of another type");
        auto size_string = ReadOf(L"x");
        size_string->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, L"16");
        check(!gate.Admit(size_string.Get(), t0), "READ_DATA size of another type");
        auto context_number = ReadOf(L"x");
        context_number->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, 7);
        check(!gate.Admit(context_number.Get(), t0), "context of another type");
        auto no_context = ReadOf(L"x");
        no_context->RemoveValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT);
        check(!gate.Admit(no_context.Get(), t0), "READ_DATA without a context");
        check(gate.Admitted() == 0 && gate.Rejected() == 12 && !gate.Closed(), "none admitted, none poisoned");
    }
}

// Every operation number 0x0000..0xFFFF, in each command kind, with several argument shapes. A request passes
// only when it is on the list. The expectation is written out here from the list of ADR-0036 1-a, not read
// from the gate.
void FullOpcodeSweep() {
    struct Args { std::vector<DWORD> values; };
    using Values = std::vector<DWORD>;
    const std::vector<Args> shapes{Args{Values{}}, Args{Values{0}}, Args{Values{0xd1a2}}, Args{Values{0xd1a4}}, Args{Values{0xd061}},
        Args{Values{0xd1a2, 0}}, Args{Values{0xd10b}}};
    // The states the sweep starts from: a new gate, a started gate, a gate after Stop (confirming) and a started
    // gate that closed (cleanup).
    enum Mode { Fresh, Started, Stopped, ClosedStarted };
    const auto on_list = [](Mode mode, Kind kind, DWORD opcode, const Args& args) {
        if (args.values.empty()) {
            if (kind == Kind::WithoutData) {
                switch (mode) {
                case Fresh: return opcode == 0x90c8 || opcode == 0x9201;
                case Started: return opcode == 0x90c8 || opcode == 0x9202;
                case Stopped: return opcode == 0x90c8;
                default: return opcode == 0x90c8 || opcode == 0x9202;
                }
            }
            return kind == Kind::ToRead && mode == Started && opcode == 0x9203;
        }
        return (mode == Fresh || mode == Started) && kind == Kind::ToRead && opcode == 0x1015 && args.values.size() == 1 &&
            (args.values[0] == 0xd1a2 || args.values[0] == 0xd1a4 || args.values[0] == 0xd061);
    };
    const auto start_request = Start();
    const auto stop_request = Stop();
    const auto frame_request = Frame();
    const auto ok_reply = FinalReply();
    const auto no_transfer_reply = NoTransferReply(0);
    for (const Mode mode : {Fresh, Started, Stopped, ClosedStarted}) {
        std::size_t admitted_count = 0, mismatches = 0, total = 0;
        for (const auto kind : {Kind::WithoutData, Kind::ToRead, Kind::ToWrite}) {
            for (const auto& args : shapes) {
                auto request = Exec(kind, 0, {});
                Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> parameters;
                request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters);
                for (const auto value : args.values) {
                    PROPVARIANT variant{};
                    variant.vt = VT_UI4;
                    variant.ulVal = value;
                    parameters->Add(&variant);
                }
                for (DWORD opcode = 0; opcode <= 0xffff; ++opcode) {
                    request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode);
                    WpdProductLiveGate gate;
                    if (mode != Fresh) {
                        gate.Admit(start_request.Get(), t0);
                        gate.Observe(ok_reply);
                    }
                    if (mode == Stopped) {
                        gate.Admit(stop_request.Get(), t0);
                        gate.Observe(ok_reply);
                    }
                    if (mode == ClosedStarted) {
                        gate.Admit(frame_request.Get(), t0);
                        gate.Observe(no_transfer_reply);
                    }
                    const bool admitted = gate.Admit(request.Get(), t0);
                    ++total;
                    if (admitted) ++admitted_count;
                    if (admitted != on_list(mode, kind, opcode, args)) ++mismatches;
                }
            }
        }
        check(total == 3 * shapes.size() * 65536, "sweep covers every operation number");
        check(mismatches == 0, "only the list passes (full operation number sweep)");
        // Fresh: 0x9201 and 0x90c8 without arguments, 0x1015 with each of the three codes.
        // Started: 0x9202, 0x90c8, 0x9203 without arguments, 0x1015 with each of the three codes.
        // Stopped: 0x90c8 only. Closed: 0x90c8 and 0x9202 only.
        const std::size_t expected = mode == Fresh ? 5 : mode == Started ? 6 : mode == Stopped ? 1 : 2;
        check(admitted_count == expected, "the number of admitted requests is the size of the list");
    }
}

void TransferFlow() {
    WpdProductLiveGate gate;
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "READ_DATA before any begin");
    check(!gate.Admit(EndOf(L"c1").Get(), t0), "END before any begin");
    StartUp(gate);
    check(gate.Admit(Frame().Get(), t0), "frame begin");
    check(gate.TransferOpen(), "begin pending counts as open");
    // One request in flight: nothing else until the reply is seen.
    for (const auto& request : {Frame(), Ready(), Start(), Stop(), Property(0xd1a2), ReadOf(L"c1"), EndOf(L"c1")})
        check(!gate.Admit(request.Get(), t0), "nothing while the begin reply is pending");
    gate.Observe(BeginReply(L"c1"));
    check(gate.TransferOpen() && !gate.Closed(), "open after the begin reply");
    // Only this transfer's steps.
    check(gate.Admit(ReadOf(L"c1").Get(), t0), "read 1");
    gate.Observe(ReadReply());
    check(gate.Admit(ReadOf(L"c1", 64 * 1024).Get(), t0), "read of the chunk limit");
    gate.Observe(ReadReply());
    check(!gate.Admit(ReadOf(L"c2").Get(), t0), "READ_DATA of another context");
    check(!gate.Admit(ReadOf(L"c").Get(), t0), "READ_DATA of a prefix of the context");
    check(!gate.Admit(ReadOf(L"c1 ").Get(), t0), "READ_DATA of the context plus a space");
    check(!gate.Admit(ReadOf(L"C1").Get(), t0), "READ_DATA of the context in other case");
    check(!gate.Admit(EndOf(L"c2").Get(), t0), "END of another context");
    check(!gate.Admit(ReadWithBytes(L"c1", 0).Get(), t0), "READ_DATA of 0 bytes");
    check(!gate.Admit(ReadWithBytes(L"c1", 64 * 1024 + 1).Get(), t0), "READ_DATA above the chunk limit");
    {
        auto no_size = ReadOf(L"c1");
        no_size->RemoveValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ);
        check(!gate.Admit(no_size.Get(), t0), "READ_DATA without a size");
    }
    for (const auto& request : {Frame(), Ready(), Start(), Stop(), Property(0xd1a2), Property(0xd061)})
        check(!gate.Admit(request.Get(), t0), "no new operation while a transfer is open");
    check(gate.Admit(ReadOf(L"c1").Get(), t0), "the open transfer is still readable");
    gate.Observe(ReadReply());
    check(gate.Admit(EndOf(L"c1").Get(), t0), "END of the open transfer");
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "READ_DATA after END was admitted");
    check(!gate.Admit(EndOf(L"c1").Get(), t0), "second END");
    check(!gate.Admit(Frame().Get(), t0), "nothing before the END reply");
    gate.Observe(FinalReply());
    check(!gate.TransferOpen() && !gate.Closed(), "idle after a clean END");
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "stale context after END");
    check(!gate.Admit(EndOf(L"c1").Get(), t0), "stale END");
    // A new transfer under a new context.
    check(gate.Admit(Property(0xd1a4).Get(), t0), "0x1015 begin");
    gate.Observe(BeginReply(L"c2"));
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "old context while c2 is open");
    check(gate.Admit(ReadOf(L"c2").Get(), t0), "new context");
    gate.Observe(ReadReply());
    check(gate.Admit(EndOf(L"c2").Get(), t0), "END c2");
    gate.Observe(FinalReply());
    // Operations without a transfer reopen after their reply.
    check(gate.Admit(Ready().Get(), t0), "device ready");
    check(!gate.Admit(Stop().Get(), t0), "one request in flight");
    gate.Observe(FinalReply());
    check(gate.Admit(Stop().Get(), t0), "stop");
    gate.Observe(FinalReply());
    check(!gate.Closed() && !gate.TransferOpen() && gate.Finished(), "ends finished");
}

void ReadLimit() {
    WpdProductLiveGate gate;
    OpenTransfer(gate, L"c1");
    for (std::size_t i = 0; i < kProductLiveMaxReadsPerTransfer; ++i) {
        if (!gate.Admit(ReadOf(L"c1").Get(), t0)) { check(false, "a read below the limit was refused"); break; }
        gate.Observe(ReadReply());
    }
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "the read past the limit is refused");
    check(!gate.Closed() && gate.TransferOpen(), "the limit does not close the transfer");
    check(gate.Admit(EndOf(L"c1").Get(), t0), "END after the limit");
    gate.Observe(FinalReply());
    // The count starts again with the next transfer.
    check(gate.Admit(Frame().Get(), t0), "next frame");
    gate.Observe(BeginReply(L"c2"));
    check(gate.Admit(ReadOf(L"c2").Get(), t0), "the count starts again");
}

void BeginFailures() {
    {   // The body refuses the begin with an MTP code: no transfer, the gate stays usable.
        WpdProductLiveGate gate;
        check(gate.Admit(Property(0xd1a2).Get(), t0), "property read");
        gate.Observe({S_OK, Reply(true, 0x2005)});
        check(!gate.Closed() && !gate.TransferOpen(), "MTP refusal of the begin: idle");
        check(!gate.Admit(ReadOf(L"c1").Get(), t0), "no transfer after a refused begin");
        check(gate.Admit(Property(0xd1a2).Get(), t0), "a property can be asked again");
    }
    // A begin that names no transfer closes the gate. Before Start, nothing is admitted after that.
    for (int variant = 0; variant < 4; ++variant) {
        WpdProductLiveGate gate;
        check(gate.Admit(Property(0xd1a2).Get(), t0), "begin");
        gate.Observe(NoTransferReply(variant));
        check(gate.Closed(), "a begin reply that names no transfer closes the gate");
        for (const auto& request : {Start(), Stop(), Ready(), Frame(), Property(0xd1a2), ReadOf(L"c1"), EndOf(L"c1")})
            check(!gate.Admit(request.Get(), t0), "closed gate before Start admits nothing");
    }
    {   // An invalid size hint keeps the context, so that the transfer that exists can be ended once.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Frame().Get(), t0), "frame");
        gate.Observe(BeginReply(L"c1", 0));
        check(gate.TransferOpen() && !gate.Closed(), "context kept");
        check(gate.Admit(EndOf(L"c1").Get(), t0), "END of the kept context");
        gate.Observe(FinalReply());
        check(!gate.Closed(), "clean END after an invalid size");
    }
    {   // A reply with no admitted request pending changes nothing.
        WpdProductLiveGate gate;
        gate.Observe(BeginReply(L"c1"));
        check(!gate.TransferOpen() && !gate.Closed(), "a stray reply opens nothing");
        check(!gate.Admit(ReadOf(L"c1").Get(), t0), "a stray reply gives no context");
    }
}

// After a Stop that the gate admitted in the ordinary way: only DeviceReady, one request at a time, for the
// window from the moment Stop was admitted.
void Confirmation() {
    const auto ms = [](int n) { return std::chrono::milliseconds(n); };
    {
        WpdProductLiveGate gate;
        StartUp(gate, After(ms(0)));
        check(gate.Admit(Stop().Get(), After(ms(100))), "stop");
        check(!gate.Admit(Ready().Get(), After(ms(101))), "no DeviceReady before the Stop reply");
        gate.Observe(FinalReply());
        check(gate.Finished() && !gate.Closed(), "finished");
        check(!gate.Admit(Ready().Get(), After(ms(99))), "a time before the Stop");
        // Repeated as often as needed (the body answers busy for a while), one at a time.
        for (int i = 0; i < 50; ++i) {
            check(gate.Admit(Ready().Get(), After(ms(200 + i * 100))), "repeated DeviceReady");
            check(!gate.Admit(Ready().Get(), After(ms(200 + i * 100))), "one DeviceReady at a time");
            gate.Observe(FinalReply(0x2019)); // DeviceBusy
        }
        for (const auto& request : {Start(), Stop(), Frame(), Property(0xd1a2), Property(0xd061), ReadOf(L"c1"), EndOf(L"c1"),
                 Exec(Kind::WithoutData, 0x90c1, {}), Exec(Kind::WithoutData, 0x9204, {1, 10}), Exec(Kind::ToRead, 0x90c8, {})})
            check(!gate.Admit(request.Get(), After(ms(300))), "nothing but DeviceReady after Stop");
        const auto edge = After(ms(100)) + kProductLiveCleanupWindow;
        check(gate.Admit(Ready().Get(), edge), "DeviceReady at the end of the window");
        gate.Observe(FinalReply());
        check(!gate.Admit(Ready().Get(), edge + ms(1)), "DeviceReady after the window");
        check(!gate.Closed(), "the window does not close the gate");
    }
    for (int variant = 0; variant < 3; ++variant) {   // the Stop reply says nothing clear: Stop is not resent, the confirmation goes on
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Stop().Get(), t0), "stop");
        gate.Observe(UnclearReply(variant));
        check(!gate.Closed() && gate.Finished(), "not closed by the Stop reply");
        check(!gate.Admit(Stop().Get(), t0), "Stop is not resent");
        check(gate.Admit(Ready().Get(), t0), "the confirmation after an unclear Stop reply");
    }
    {   // The transport threw at Stop, or at a confirmation: nothing follows.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Stop().Get(), t0), "stop");
        gate.TransportFailed();
        check(gate.Closed(), "closed");
        check(!gate.Admit(Stop().Get(), t0) && !gate.Admit(Ready().Get(), t0), "nothing after a throw at Stop");
        WpdProductLiveGate other;
        StartUp(other);
        check(other.Admit(Stop().Get(), t0), "stop");
        other.Observe(FinalReply());
        check(other.Admit(Ready().Get(), t0), "confirmation");
        other.TransportFailed();
        check(!other.Admit(Stop().Get(), t0) && !other.Admit(Ready().Get(), t0) && !other.Admit(Frame().Get(), t0), "nothing after a throw at the confirmation");
    }
}

// Replies of execute-style requests that do not say whether the request was done close the gate. A refusal
// code of the body does not.
void ExecuteReplies() {
    for (int variant = 0; variant < 3; ++variant) {
        {   // DeviceReady before Start.
            WpdProductLiveGate gate;
            check(gate.Admit(Ready().Get(), t0), "ready");
            gate.Observe(UnclearReply(variant));
            check(gate.Closed(), "an unclear DeviceReady reply closes the gate");
            check(!gate.Admit(Start().Get(), t0) && !gate.Admit(Stop().Get(), t0), "nothing without a Start");
        }
        {   // Start.
            WpdProductLiveGate gate;
            check(gate.Admit(Start().Get(), t0), "start");
            gate.Observe(UnclearReply(variant));
            check(gate.Closed(), "an unclear Start reply closes the gate");
            check(!gate.Admit(Frame().Get(), t0) && !gate.Admit(Start().Get(), t0) && !gate.Admit(Property(0xd1a2).Get(), t0), "no frame, Start or property after it");
            check(gate.Admit(Stop().Get(), t0), "the cleanup Stop is admitted");
        }
    }
    for (const DWORD code : {0x2019u, 0x2005u, 0xa00bu}) {   // an explicit refusal code of the body
        WpdProductLiveGate gate;
        check(gate.Admit(Start().Get(), t0), "start");
        gate.Observe(FinalReply(code));
        check(!gate.Closed(), "a refusal code does not close the gate");
        check(gate.Admit(Ready().Get(), t0), "DeviceReady goes on (busy or refused)");
        gate.Observe(FinalReply(code));
        check(!gate.Closed() && gate.Admit(Stop().Get(), t0), "Stop goes on");
    }
    {   // A READ_DATA reply that is not a readable chunk: no more reads, the END goes, then the gate closes.
        for (int variant = 0; variant < 4; ++variant) {
            WpdProductLiveGate gate;
            OpenTransfer(gate, L"c1");
            check(gate.Admit(ReadOf(L"c1").Get(), t0), "read");
            if (variant == 0) gate.Observe(CommandFailedReply());
            else if (variant == 1) gate.Observe({E_FAIL, nullptr});
            else if (variant == 2) gate.Observe({S_OK, Reply()}); // no byte count, no data
            else gate.Observe(ReadReply()); // control: a readable chunk
            if (variant < 3) {
                check(gate.TransferOpen() && !gate.Closed(), "still open");
                check(!gate.Admit(ReadOf(L"c1").Get(), t0), "no read after an unreadable chunk");
                check(gate.Admit(EndOf(L"c1").Get(), t0), "END goes");
                gate.Observe(FinalReply());
                check(gate.Closed(), "closed after the END of a transfer with an unreadable chunk");
            } else {
                check(gate.Admit(ReadOf(L"c1").Get(), t0), "a readable chunk of the size asked for keeps reading");
            }
        }
        WpdProductLiveGate gate;   // more bytes than asked for is not a readable chunk either
        OpenTransfer(gate, L"c1");
        check(gate.Admit(ReadOf(L"c1", 4).Get(), t0), "read of 4");
        gate.Observe(ReadReply(8));
        check(!gate.Admit(ReadOf(L"c1", 4).Get(), t0), "a chunk longer than asked for stops the reads");
    }
}

// After the gate closed with Start sent and Stop not: DeviceReady (one request at a time, repeated) and one
// Stop inside the window that opens with the first cleanup request, and the END of an open transfer.
void Cleanup() {
    const auto ms = [](int n) { return std::chrono::milliseconds(n); };
    for (int variant = 0; variant < 4; ++variant) {   // closed by a begin that names no transfer
        WpdProductLiveGate gate;
        StartUp(gate, After(ms(0)));
        check(gate.Admit(Frame().Get(), After(ms(5))), "frame");
        gate.Observe(NoTransferReply(variant));
        check(gate.Closed() && !gate.Finished(), "closed");
        const auto at = After(ms(1000));
        for (const auto& request : {Start(), Frame(), Property(0xd1a2), Property(0xd061), ReadOf(L"c1"), EndOf(L"c1"),
                 Exec(Kind::WithoutData, 0x90c1, {}), Exec(Kind::WithoutData, 0x9204, {1, 10}), Exec(Kind::ToWrite, 0x9202, {})})
            check(!gate.Admit(request.Get(), at), "closed: only cleanup is admitted");
        check(gate.Admit(Ready().Get(), at), "closed: DeviceReady");
        check(!gate.Admit(Ready().Get(), at) && !gate.Admit(Stop().Get(), at), "closed: one request at a time");
        gate.Observe(FinalReply(0x2019));
        check(gate.Admit(Ready().Get(), at + ms(50)), "closed: DeviceReady again (the body was busy)");
        gate.Observe(FinalReply(0x2019));
        check(gate.Admit(Stop().Get(), at + ms(100)), "closed: one Stop");
        check(gate.Finished(), "finished");
        gate.Observe(CommandFailedReply());
        check(!gate.Admit(Stop().Get(), at + ms(150)), "closed: no second Stop, whatever the first reply was");
        check(gate.Admit(Ready().Get(), at + ms(200)), "closed: DeviceReady after the Stop");
        gate.Observe(FinalReply());
        for (const auto& request : {Start(), Stop(), Frame(), Property(0xd1a2), ReadOf(L"c1"), EndOf(L"c1")})
            check(!gate.Admit(request.Get(), at + ms(300)), "nothing but DeviceReady after the cleanup Stop");
    }
    {   // Stop without a DeviceReady first.
        WpdProductLiveGate gate;
        CloseStarted(gate, t0);
        check(gate.Admit(Stop().Get(), After(ms(1))), "Stop alone");
        check(!gate.Admit(Ready().Get(), After(ms(2))), "one request at a time");
        gate.Observe(FinalReply());
        check(gate.Admit(Ready().Get(), After(ms(3))), "DeviceReady after Stop");
    }
    {   // The window opens with the first cleanup request. How long the gate stayed closed before it is not limited.
        WpdProductLiveGate gate;
        CloseStarted(gate, After(ms(100)));
        const auto first = After(ms(100)) + std::chrono::seconds(60);
        check(gate.Admit(Ready().Get(), first), "first cleanup request long after the gate closed");
        gate.Observe(FinalReply(0x2019));
        check(!gate.Admit(Ready().Get(), first - ms(1)), "a time before the first cleanup request");
        check(gate.Admit(Ready().Get(), first + std::chrono::seconds(5)), "repeated inside the window");
        gate.Observe(FinalReply(0x2019));
        const auto edge = first + kProductLiveCleanupWindow;
        check(gate.Admit(Stop().Get(), edge), "Stop at the end of the window");
        gate.Observe(FinalReply());
        check(gate.Admit(Ready().Get(), edge), "DeviceReady at the end of the window");
        gate.Observe(FinalReply());
        check(!gate.Admit(Ready().Get(), edge + ms(1)), "DeviceReady after the window");
        check(gate.Closed() && gate.Finished(), "still closed and finished");
    }
    {   // A repeated DeviceReady and a Stop are refused outside the window.
        WpdProductLiveGate gate;
        CloseStarted(gate, t0);
        const auto first = After(ms(500));
        check(gate.Admit(Ready().Get(), first), "first cleanup request");
        gate.Observe(FinalReply());
        const auto late = first + kProductLiveCleanupWindow + ms(1);
        check(!gate.Admit(Ready().Get(), late), "a repeated DeviceReady outside the window");
        check(!gate.Admit(Stop().Get(), late), "Stop outside the window");
    }
    {   // The transport threw at Start: the Live View may be on, so one Stop is admitted.
        WpdProductLiveGate gate;
        check(gate.Admit(Start().Get(), t0), "start");
        gate.TransportFailed();
        check(gate.Closed(), "closed after a throw at Start");
        check(!gate.Admit(Start().Get(), t0) && !gate.Admit(Frame().Get(), t0), "no new Start and no frame");
        check(gate.Admit(Stop().Get(), After(std::chrono::seconds(5))), "cleanup Stop after a throw at Start");
        gate.TransportFailed(); // the Stop itself threw: it is not resent
        check(!gate.Admit(Stop().Get(), After(std::chrono::seconds(6))), "no second Stop");
        check(gate.Admit(Ready().Get(), After(std::chrono::seconds(6))), "DeviceReady after the Stop");
    }
    {   // The transport threw at Stop: no resend.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Stop().Get(), t0), "stop");
        gate.TransportFailed();
        check(gate.Closed() && gate.Finished(), "closed and finished");
        check(!gate.Admit(Stop().Get(), t0) && !gate.Admit(Ready().Get(), t0), "Stop is not resent after a throw");
    }
    {   // The transport threw at a frame begin.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Frame().Get(), t0), "frame");
        gate.TransportFailed();
        check(gate.Closed(), "closed after a throw at the begin");
        check(!gate.Admit(EndOf(L"c1").Get(), t0) && !gate.Admit(ReadOf(L"c1").Get(), t0), "no transfer to end");
        check(gate.Admit(Stop().Get(), t0), "cleanup Stop");
    }
    {   // Not started: a throw leaves nothing to clean up.
        WpdProductLiveGate gate;
        check(gate.Admit(Ready().Get(), t0), "ready");
        gate.TransportFailed();
        check(gate.Closed(), "closed");
        check(!gate.Admit(Stop().Get(), t0) && !gate.Admit(Ready().Get(), t0) && !gate.Admit(Start().Get(), t0), "nothing without a Start");
    }
    {   // The transport threw at a READ_DATA: no more reads, one END, then cleanup. The gap before the first
        // cleanup request is not limited.
        WpdProductLiveGate gate;
        OpenTransfer(gate, L"c1");
        check(gate.Admit(ReadOf(L"c1").Get(), t0), "read");
        gate.TransportFailed();
        check(!gate.Closed() && gate.TransferOpen(), "the open transfer stays endable");
        check(!gate.Admit(ReadOf(L"c1").Get(), t0), "no read after a throw");
        check(!gate.Admit(Frame().Get(), t0) && !gate.Admit(Stop().Get(), t0) && !gate.Admit(Ready().Get(), t0),
            "nothing but the END while the transfer is open");
        const auto end_at = After(std::chrono::seconds(30));
        check(gate.Admit(EndOf(L"c1").Get(), end_at), "END once");
        check(!gate.Admit(EndOf(L"c1").Get(), end_at), "END only once");
        gate.Observe(FinalReply());
        check(gate.Closed(), "closed after the END of a failed transfer");
        check(gate.Admit(Stop().Get(), end_at + std::chrono::seconds(60)), "Stop long after the END reply");
    }
    {   // The transport threw at the END.
        WpdProductLiveGate gate;
        OpenTransfer(gate, L"c1");
        check(gate.Admit(EndOf(L"c1").Get(), t0), "END");
        gate.TransportFailed();
        check(gate.Closed(), "closed after a throw at END");
        check(!gate.Admit(EndOf(L"c1").Get(), t0), "no second END");
        check(gate.Admit(Stop().Get(), t0), "cleanup Stop");
    }
    for (int variant = 0; variant < 4; ++variant) {   // END that did not confirm
        WpdProductLiveGate gate;
        OpenTransfer(gate, L"c1");
        check(gate.Admit(EndOf(L"c1").Get(), t0), "END");
        gate.Observe(UnconfirmedEndReply(variant));
        check(gate.Closed(), "an END that did not confirm closes the gate");
        check(!gate.Admit(Frame().Get(), t0) && !gate.Admit(EndOf(L"c1").Get(), t0) && !gate.Admit(ReadOf(L"c1").Get(), t0),
            "closed after an unconfirmed END");
        check(gate.Admit(Stop().Get(), t0), "cleanup Stop after an unconfirmed END");
    }
}

void MalformedFocusDrives() {
    for (int variant = 0; variant < 8; ++variant) {
        WpdProductLiveGate gate;
        StartUp(gate);
        ProductLiveFocusTurn turn(gate);
        const auto now = Clock::now();
        check(turn.BeginFrame(), "fresh frame");
        turn.EndFrame(now);
        check(turn.Reserve(LiveFocusAction::Near, false, false, now), "one near drive");
        const auto result = turn.RunReserved(
            [](Time) -> std::optional<DWORD> { return 0x2001; }, [](Time) { return 0U; },
            [&](const WpdValues& valid, Time deadline) -> std::optional<WpdLiveViewCommandResult> {
                auto changed = Exec(Kind::WithoutData, 0x9204, {1, 10});
                switch (variant) {
                case 0: changed = Exec(Kind::WithoutData, 0x9204, {2, 10}); break;
                case 1: changed = Exec(Kind::WithoutData, 0x9204, {1, 11}); break;
                case 2: changed = Exec(Kind::WithoutData, 0x9204, {1, 10, 0}); break;
                case 3: changed = Exec(Kind::ToWrite, 0x9204, {1, 10}); break;
                case 4: changed = Exec(Kind::WithoutData, 0x90c1, {}); break;
                case 5: changed = Exec(Kind::WithoutData, (1U << 16) | 0x9204U, {1, 10}); break;
                case 6: changed->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, 10); break;
                case 7: break; // the exact drive at its deadline
                }
                check(!gate.AdmitFocus(turn, changed.Get(), variant == 7 ? deadline : now), "malformed or expired drive is refused");
                check(!gate.AdmitFocus(turn, valid.Get(), now), "a failed admission cannot arm a second drive");
                return {};
            }, [] { check(false, "an unsent request has a known result"); });
        check(result && result->result == LiveFocusResult::Stopped, "local refusal sends nothing");
    }
    // The same for a press of AF: every request but the exact AF drive (0x90C1 without arguments, without a data phase) is refused,
    // so the comparison of the AF code is tested on its own and not only through the fine drive's.
    for (int variant = 0; variant < 6; ++variant) {
        WpdProductLiveGate gate;
        StartUp(gate);
        ProductLiveFocusTurn turn(gate);
        const auto now = Clock::now();
        check(turn.BeginFrame(), "fresh frame");
        turn.EndFrame(now);
        check(turn.Reserve(LiveFocusAction::AutoFocus, false, false, now), "one AF drive");
        const auto result = turn.RunReserved(
            [](Time) -> std::optional<DWORD> { return 0x2001; }, [](Time) { return 0U; },
            [&](const WpdValues& valid, Time) -> std::optional<WpdLiveViewCommandResult> {
                auto changed = Exec(Kind::WithoutData, 0x90c1, {});
                switch (variant) {
                case 0: changed = Exec(Kind::WithoutData, 0x90c0, {}); break;      // AF and capture
                case 1: changed = Exec(Kind::WithoutData, 0x9201, {}); break;      // another code without arguments
                case 2: changed = Exec(Kind::WithoutData, 0x90c1, {1}); break;     // one argument
                case 3: changed = Exec(Kind::WithoutData, 0x9204, {1, 10}); break; // the fine drive on an AF press
                case 4: changed = Exec(Kind::WithoutData, (1U << 16) | 0x90c1U, {}); break; // other upper bits
                case 5: changed = Exec(Kind::ToWrite, 0x90c1, {}); break;          // a command with a data phase
                }
                check(!gate.AdmitFocus(turn, changed.Get(), now), "a request other than the exact AF drive is refused on an AF press");
                check(!gate.AdmitFocus(turn, valid.Get(), now), "a failed AF admission cannot arm a second drive");
                return {};
            }, [] { check(false, "an unsent AF request has a known result"); });
        check(result && result->result == LiveFocusResult::Stopped, "local refusal of an AF press sends nothing");
    }
}

void FocusAdmissionRequiresChecksAndOwningWorker() {
    WpdProductLiveGate gate;
    StartUp(gate);
    ProductLiveFocusTurn turn(gate);
    const auto now = Clock::now();
    check(turn.BeginFrame(), "fresh frame");
    turn.EndFrame(now);
    check(turn.Reserve(LiveFocusAction::AutoFocus, false, false, now), "autofocus reserved");
    const auto drive = Exec(Kind::WithoutData, 0x90c1, {});
    const auto result = turn.RunReserved(
        [&](Time) -> std::optional<DWORD> {
            check(!gate.AdmitFocus(turn, drive.Get(), Clock::now()), "readiness does not arm the drive");
            return 0x2001;
        },
        [&](Time) {
            check(!gate.AdmitFocus(turn, drive.Get(), Clock::now()), "mode has not been approved");
            return 0U;
        },
        [&](const WpdValues&, Time) -> std::optional<WpdLiveViewCommandResult> {
            bool other_admitted = true;
            std::thread other([&] { other_admitted = gate.AdmitFocus(turn, drive.Get(), Clock::now()); });
            other.join();
            check(!other_admitted, "another thread cannot spend the worker's press");
            turn.Retire();
            check(!gate.AdmitFocus(turn, drive.Get(), Clock::now()), "stop before dispatch spends the press");
            return {};
        },
        [] { check(false, "stopping before dispatch leaves no uncertain drive"); });
    check(result && result->result == LiveFocusResult::Stopped, "stop between arming and dispatch sends nothing");
    check(!turn.BeginFrame() && !turn.Reserve(LiveFocusAction::AutoFocus, false, false, Clock::now()),
        "a retired lane does not reopen");
}

void FocusBetweenFrames() {
    using Action = LiveFocusAction;
    using Result = LiveFocusResult;
    for (const auto action : {Action::AutoFocus, Action::Near, Action::Far}) {
        for (const DWORD mode : {0U, 2U, 3U, 4U, 99U}) {
            WpdProductLiveGate gate, other;
            StartUp(gate);
            StartUp(other);
            ProductLiveFocusTurn turn(gate);
            const auto now = Clock::now();
            check(!turn.Reserve(action, false, false, now), "no first frame");
            check(turn.BeginFrame() && !turn.Reserve(action, false, false, now), "no focus during the first frame: nothing decoded yet");
            turn.EndFrame(now);
            // A press during a later frame waits for its end; a failed transfer drops it.
            check(turn.BeginFrame() && turn.Reserve(action, false, false, now) && turn.Busy() &&
                !turn.Reserve(action, false, false, now), "a press during a frame waits for its end, and only one");
            turn.EndFrame(std::nullopt);
            check(!turn.Busy(), "a failed transfer drops the press that waited");
            check(!turn.Reserve(action, true, false, now) && !turn.Reserve(action, false, true, now), "capture and writing block focus");
            check(!turn.Reserve(action, false, false, now + std::chrono::seconds(2)), "a stale frame blocks focus");
            check(turn.Reserve(action, false, false, now) && !turn.Reserve(action, false, false, now), "one press only");
            std::string order;
            int stops = 0;
            const auto result = turn.RunReserved(
                [&](Time) -> std::optional<DWORD> { order += "R"; return 0x2001; },
                [&](Time) { order += "M"; return mode; },
                [&](const WpdValues& request, Time) {
                    order += "D";
                    check(!other.AdmitFocus(turn, request.Get(), now), "a press belongs to one camera");
                    check(!gate.Admit(request.Get(), now), "the normal live port is closed");
                    check(gate.AdmitFocus(turn, request.Get(), now), "the armed command is admitted");
                    gate.Observe(FinalReply());
                    check(!gate.AdmitFocus(turn, request.Get(), now), "authorization was spent");
                    return InspectWpdLiveViewCommand(S_OK, FinalReply().results.Get(), true);
                }, [&] { ++stops; });
            const bool allowed = mode == 0 || (mode == 2 && action == Action::AutoFocus);
            check(result && order == (allowed ? "RMDR" : "RM"), "ready, mode, one drive, ready");
            check(result && (result->result == Result::Completed) == allowed && stops == 0, "only an allowed mode can complete");
            // The turn runs the shared flow of a press (RunLiveFocus) and nothing else around it. This compares the turn with that flow
            // run alone, not with the development window: the two windows are compared on the same fake body in
            // wpd_product_live_focus_camera_tests.cpp (DevelopmentWindowAndOperatorScreenAgree).
            std::string flow_order;
            const auto flow = RunLiveFocus(action,
                [&]() -> std::optional<DWORD> { flow_order += "R"; return 0x2001; },
                [&] { flow_order += "M"; return mode; }, [] { return true; },
                [&](Action drive) {
                    flow_order += "D";
                    check(AllowedD810PreviewRequest(BuildPreviewFocusRequest(drive).Get()),
                        "the development allowlist admits the fixed drive that the turn sends");
                    return InspectWpdLiveViewCommand(S_OK, FinalReply().results.Get(), true);
                });
            check(result && order == flow_order && LiveFocusText(action,*result) == LiveFocusText(action,flow),
                "the turn adds nothing to the shared flow of a press: the same order and the same result");
        }
    }
    for (int scenario = 0; scenario < 5; ++scenario) {
        WpdProductLiveGate gate, peer_gate;
        StartUp(gate);
        StartUp(peer_gate);
        ProductLiveFocusTurn turn(gate), peer(peer_gate);
        const auto now = Clock::now();
        check(turn.BeginFrame(), "frame starts"); turn.EndFrame(now);
        check(turn.Reserve(Action::Near, false, false, now), "near is reserved");
        check(peer.BeginFrame(), "the peer can continue frame transfers during a focus press");
        peer.EndFrame(now);
        int sends = 0, stops = 0, reads = 0;
        const auto result = turn.RunReserved(
            [&](Time) -> std::optional<DWORD> {
                if (++reads == 2 && scenario == 1) return {};
                return reads == 2 && scenario == 2 ? 0xa002U : 0x2001U;
            },
            [&](Time) { if (scenario == 3) turn.Retire(); return 0U; },
            [&](const WpdValues& request, Time) {
                check(gate.AdmitFocus(turn, request.Get(), now), "fixed fine step");
                ++sends;
                if (scenario == 0) {
                    gate.TransportFailed();
                    throw std::runtime_error("unknown completion");
                }
                const auto reply = FinalReply(scenario == 4 ? 0x2005U : 0x2001U);
                gate.Observe(reply);
                return InspectWpdLiveViewCommand(reply.status, reply.results.Get(), true);
            }, [&] { ++stops; turn.Retire(); peer.Retire(); });
        check(sends == (scenario == 3 ? 0 : 1), "no retry after refusal, stop or lost reply");
        check(result && result->result == (scenario < 2 ? Result::Uncertain : scenario == 3 ? Result::Stopped : Result::CameraRefused),
            "unknown, out of focus and stopped have distinct results");
        check(stops == (scenario < 2 ? 1 : 0), "unknown completion stops the pair");
        check(peer.BeginFrame() == (scenario >= 2), "the peer stops only when completion is uncertain");
    }
}

// ---- The move of the AF frame (#426, wpd_product_live_af_area.hpp) ------------------------------------------------------------------
// The request as the body would see it, in one string: the number of fields, whether the command is the one without a data phase, the
// operation code and every argument with its type. Two requests with the same string are the same request.
std::string DumpRequest(IPortableDeviceValues* request) {
    std::ostringstream out;
    DWORD fields{}, id{}, opcode{}, count{};
    GUID category{};
    request->GetCount(&fields);
    request->GetGuidValue(WPD_PROPERTY_COMMON_COMMAND_CATEGORY, &category);
    request->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &id);
    request->GetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, &opcode);
    out << "fields=" << fields << " without_data=" << (category == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.fmtid &&
        id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITHOUT_DATA_PHASE.pid) << " opcode=0x" << std::hex << opcode << std::dec;
    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> arguments;
    if (request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &arguments) == S_OK && arguments &&
        arguments->GetCount(&count) == S_OK) {
        for (DWORD index = 0; index < count; ++index) {
            PROPVARIANT value{};
            if (arguments->GetAt(index, &value) == S_OK) out << " arg" << index << "=" << value.vt << ":" << value.ulVal;
            PropVariantClear(&value);
        }
    }
    return out.str();
}

// What the worker of a camera gives the move of the AF frame (ProductLiveAfAreaWorker), without a camera. It sends through the gate of its
// own turn, as the camera's send port does: AdmitAfArea right before the one send.
struct AfWorker {
    AfWorker(WpdProductLiveGate& gate_in, ProductLiveFocusTurn& turn_in) : gate(gate_in), turn(turn_in) {}
    WpdProductLiveGate& gate;
    ProductLiveFocusTurn& turn;
    DWORD mode{0};
    std::optional<LiveAfBounds> bounds;
    DWORD response{0x2001};
    bool transport_failure{}, port_refuses{}, stopping{}, throw_after_send{};
    unsigned fail_ready_at{}, throw_ready_at{};   // the n-th DeviceReady (counted from 1) answers empty / throws
    unsigned ready_calls{}, mode_reads{}, sends{}, stops{}, finished{}, focus_drives{};
    std::vector<std::string> sent;
    std::optional<LiveAfResult> result;
    std::optional<ProductLiveAfAreaEnd> end;
    // What a camera keeps about the AF frame (the newest frame stored and the record of the last click), and the surface of a camera that the
    // entrance of a press reads (ReserveProductLiveAfAreaOn).
    std::optional<ProductLiveAfAreaFrame> newest;
    ProductLiveAfAreaRecord record;
    ProductLiveFocusTurn& FocusTurn() { return turn; }
    ProductLiveAfAreaKept AfAreaView() {
        ProductLiveAfAreaKept kept;
        kept.newest = newest;
        if (newest) {
            kept.frame = newest->header;
            kept.frame_at = newest->at;
        }
        kept.request = record.request;
        kept.result = record.result;
        kept.end = record.end;
        kept.notice = record.notice;
        kept.notice_at = record.notice_at;
        return kept;
    }
    ProductLiveAfAreaMarked AfAreaMark(const LiveAfPoint& point, Time now) { return record.Mark(point, now); }
    void AfAreaUnmark(const ProductLiveAfAreaMarked& marked) { record.Unmark(marked); }
    void AfAreaNotice(const std::wstring& text, bool forget_request) { record.Notice(text, forget_request); }
    // ProductLiveFocusWorker
    std::optional<DWORD> FocusReady(Time) { return 0x2001; }
    DWORD FocusMode(Time) { return mode; }
    std::optional<WpdLiveViewCommandResult> FocusDrive(WpdValues, Time) {
        ++focus_drives;
        return {};
    }
    void FocusStopPair() { ++stops; }
    bool FocusStopping() const { return stopping; }
    // ProductLiveAfAreaWorker
    std::optional<DWORD> AfAreaReady(Time) {
        ++ready_calls;
        if (throw_ready_at == ready_calls) throw std::runtime_error("DeviceReady failed");
        if (fail_ready_at == ready_calls) return {};
        return 0x2001;
    }
    DWORD AfAreaMode(Time) {
        ++mode_reads;
        return mode;
    }
    std::optional<LiveAfBounds> AfAreaBounds() { return bounds; }
    std::optional<WpdLiveViewExchange> AfAreaDrive(IPortableDeviceValues* request, Time) {
        if (port_refuses || !gate.AdmitAfArea(turn, request, Clock::now())) return {};
        ++sends;
        sent.push_back(DumpRequest(request));
        if (throw_after_send) {
            gate.TransportFailed();
            throw std::runtime_error("transport failure");
        }
        const auto reply = transport_failure ? WpdLiveViewExchange{E_FAIL, nullptr} : FinalReply(response);
        gate.Observe(reply);
        return reply;
    }
    void AfAreaFinished(const LiveAfResult& value, ProductLiveAfAreaEnd how) {
        result = value;
        end = how;
        ++finished;
        record.Finished(value, how);
    }
    void AfAreaStopPair() {
        ++stops;
        record.Uncertain();
    }
    bool AfAreaStopping() const { return stopping; }
    void AfAreaBetweenFrames() { (void)ProductLiveAfAreaStep(turn, *this); }
};
// A worker with the focus press alone.
struct FocusOnlyWorker {
    unsigned drives{};
    std::optional<DWORD> FocusReady(Time) { return 0x2001; }
    DWORD FocusMode(Time) { return 0; }
    std::optional<WpdLiveViewCommandResult> FocusDrive(WpdValues, Time) {
        ++drives;
        return {};
    }
    void FocusStopPair() {}
    bool FocusStopping() const { return false; }
};
static_assert(ProductLiveFocusWorker<AfWorker> && ProductLiveAfAreaWorker<AfWorker>);
static_assert(ProductLiveFocusWorker<FocusOnlyWorker> && !ProductLiveAfAreaWorker<FocusOnlyWorker>);

const ProductLiveAfAreaSpot kSpot{600, 400, 1280, 852};
// The header of the newest frame of the rig: the picture 1280x852 in the space of the header, the AF frame 160x120 around (640, 426), and the
// JPEG of the frame is 640x426 pixels.
D810AfHeader RigHeader() {
    D810AfHeader header;
    header.image_width = 1280;
    header.image_height = 852;
    header.frame_width = 160;
    header.frame_height = 120;
    header.center_x = 640;
    header.center_y = 426;
    return header;
}
// A started gate, its turn with one decoded frame, and a worker whose header space is the spot's.
struct AfRig {
    AfRig() : worker(gate, turn) {
        StartUp(gate);
        worker.bounds = LiveAfBounds{kSpot.width, kSpot.height, Clock::now()};
        worker.newest = ProductLiveAfAreaFrame{5, 640, 426, RigHeader(), Clock::now()};
        check(turn.BeginFrame(), "a frame");
        turn.EndFrame(Clock::now());
    }
    bool Reserve(const ProductLiveAfAreaSpot& spot = kSpot) { return turn.ReserveAfArea(spot, false, false, Clock::now()); }
    // The shared worker step of the camera; the frame that it takes is finished at once, as the next BetweenFrames needs the place free.
    bool Step() {
        const bool taken = ProductLiveFocusBetweenFrames(turn, worker);
        if (taken) turn.EndFrame(Clock::now());
        return taken;
    }
    WpdProductLiveGate gate;
    ProductLiveFocusTurn turn{gate};
    AfWorker worker;
};

// T3: the request of the product and the request of the development window are the same request, and each side admits the other's.
void AfAreaRequestAndAdmission() {
    const DWORD points[][2]{{0, 0}, {600, 400}, {1279, 851}, {1, 0}, {0, 1}};
    for (const auto& p : points) {
        const auto product = BuildLiveAfAreaRequest(p[0], p[1]);
        const auto development = BuildPreviewAfPointRequest(p[0], p[1]);
        check(DumpRequest(product.Get()) == DumpRequest(development.Get()), "the product request is the development window's request");
        check(DumpRequest(product.Get()) == DumpRequest(Exec(Kind::WithoutData, 0x9205, {p[0], p[1]}).Get()),
            "and a command without a data phase with two UINT32 values");
        const auto now = Clock::now();
        check(AllowedPreviewAfPointRequest(product.Get(), PreviewAfBounds{1280, 852, now}, now),
            "the development window's gate admits the product's request");
        AfRig rig;
        check(rig.Reserve(ProductLiveAfAreaSpot{p[0], p[1], 1280, 852}), "reserved");
        const auto end = rig.turn.RunAfAreaReservation(
            [&](const ProductLiveAfAreaSpot&, Time, auto arm) -> ProductLiveAfAreaEnd {
                check(arm(), "armed");
                check(rig.gate.AdmitAfArea(rig.turn, development.Get(), Clock::now()), "the product gate admits the development window's request");
                rig.gate.Observe(FinalReply());
                return ProductLiveAfAreaEnd::Placed;
            },
            [] { check(false, "a known result stops nothing"); });
        check(end == ProductLiveAfAreaEnd::Placed, "placed");
    }
}

// What AdmitAfArea refuses: every request but the one of the reservation, and every other state of the turn. A refused request spends
// the reservation: a second request, even the right one, is refused.
void AfAreaAdmissionIsExact() {
    const auto valid = Exec(Kind::WithoutData, 0x9205, {kSpot.x, kSpot.y});
    for (int variant = 0; variant < 12; ++variant) {
        AfRig rig;
        check(rig.Reserve(), "reserved");
        const auto end = rig.turn.RunAfAreaReservation(
            [&](const ProductLiveAfAreaSpot&, Time deadline, auto arm) -> ProductLiveAfAreaEnd {
                check(arm(), "armed");
                auto changed = Exec(Kind::WithoutData, 0x9205, {kSpot.x, kSpot.y});
                Time at = Clock::now();
                switch (variant) {
                case 0: changed = Exec(Kind::WithoutData, 0x9205, {kSpot.x + 1, kSpot.y}); break;
                case 1: changed = Exec(Kind::WithoutData, 0x9205, {kSpot.x, kSpot.y + 1}); break;
                case 2: changed = Exec(Kind::WithoutData, 0x9205, {kSpot.x, kSpot.y, 0}); break;
                case 3: changed = Exec(Kind::WithoutData, 0x9205, {kSpot.x}); break;
                case 4: changed = Exec(Kind::ToWrite, 0x9205, {kSpot.x, kSpot.y}); break;
                case 5: changed = Exec(Kind::WithoutData, 0x9204, {kSpot.x, kSpot.y}); break;
                case 6: changed = Exec(Kind::WithoutData, 0x90c1, {}); break;
                case 7: changed = Exec(Kind::WithoutData, (1U << 16) | 0x9205U, {kSpot.x, kSpot.y}); break;
                case 8: {
                    changed = Exec(Kind::WithoutData, 0x9205, {});
                    Microsoft::WRL::ComPtr<IPortableDevicePropVariantCollection> arguments;
                    changed->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &arguments);
                    for (const unsigned number : {kSpot.x, kSpot.y}) {
                        PROPVARIANT value{};
                        value.vt = VT_I4;
                        value.lVal = static_cast<LONG>(number);
                        arguments->Add(&value);
                    }
                    break;
                }
                case 9: at = deadline; break;   // the exact request, at its deadline
                case 10: changed.Reset(); break;   // no request at all
                case 11: changed->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_TO_READ, 10); break;
                }
                check(!rig.gate.AdmitAfArea(rig.turn, changed.Get(), at), "a request other than the exact one is refused");
                check(!rig.gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()), "a failed admission spends the reservation");
                return ProductLiveAfAreaEnd::NotSent;
            },
            [] { check(false, "an unsent request has a known result"); });
        check(end == ProductLiveAfAreaEnd::NotSent && !rig.turn.AfAreaRefused(), "a local refusal sends nothing and is no refusal of the body");
    }
    {   // The turn must be armed for the move, by the thread of the worker, and for this gate only.
        AfRig rig;
        WpdProductLiveGate other_gate;
        StartUp(other_gate);
        check(!rig.gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()), "nothing is reserved");
        check(rig.Reserve(), "reserved");
        check(!rig.gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()), "a reservation that is not armed is not admitted");
        const auto end = rig.turn.RunAfAreaReservation(
            [&](const ProductLiveAfAreaSpot&, Time, auto arm) -> ProductLiveAfAreaEnd {
                check(!rig.gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()), "it is not admitted while it is checked");
                check(arm(), "armed");
                check(!rig.gate.AdmitFocus(rig.turn, valid.Get(), Clock::now()), "the entrance of the focus press does not take it");
                check(!other_gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()), "another camera's gate does not take it");
                bool other_thread = true;
                std::thread other([&] { other_thread = rig.gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()); });
                other.join();
                check(!other_thread, "another thread cannot spend the worker's reservation");
                check(rig.gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()), "the worker's armed move is admitted");
                rig.gate.Observe(FinalReply());
                check(!rig.gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()), "and only once");
                return ProductLiveAfAreaEnd::Placed;
            },
            [] { check(false, "a known result stops nothing"); });
        check(end == ProductLiveAfAreaEnd::Placed, "placed");
    }
    {   // A focus press that is armed is not taken by the entrance of the move.
        AfRig rig;
        check(rig.turn.Reserve(LiveFocusAction::AutoFocus, false, false, Clock::now()), "AF reserved");
        const auto drive = Exec(Kind::WithoutData, 0x90c1, {});
        const auto result = rig.turn.RunReserved(
            [](Time) -> std::optional<DWORD> { return 0x2001; }, [](Time) { return 0U; },
            [&](const WpdValues& request, Time) -> std::optional<WpdLiveViewCommandResult> {
                check(!rig.gate.AdmitAfArea(rig.turn, valid.Get(), Clock::now()), "the entrance of the move does not take a focus press");
                check(!rig.gate.AdmitAfArea(rig.turn, drive.Get(), Clock::now()), "not even with the request of the press");
                check(rig.gate.AdmitFocus(rig.turn, request.Get(), Clock::now()), "the press is admitted by its own entrance");
                rig.gate.Observe(FinalReply());
                return InspectWpdLiveViewCommand(S_OK, FinalReply().results.Get(), true);
            },
            [] { check(false, "a known result stops nothing"); });
        check(result && result->result == LiveFocusResult::Completed, "the press completes");
    }
}

// The reservation: the conditions of a focus press, one place for both, a position inside its own space, and the order of the turn.
void AfAreaReservation() {
    AfRig rig;
    auto& turn = rig.turn;
    const auto now = Clock::now();
    check(!turn.ReserveAfArea(kSpot, true, false, now), "no move during a capture");
    check(!turn.ReserveAfArea(kSpot, false, true, now), "no move while a settings write may be running");
    check(!turn.ReserveAfArea(kSpot, false, false, now + std::chrono::seconds(2)), "no move on a stale frame");
    for (const auto& bad : {ProductLiveAfAreaSpot{0, 0, 0, 852}, ProductLiveAfAreaSpot{0, 0, 1280, 0}, ProductLiveAfAreaSpot{1280, 0, 1280, 852},
             ProductLiveAfAreaSpot{0, 852, 1280, 852}, ProductLiveAfAreaSpot{0, 0, 0x8000, 852}, ProductLiveAfAreaSpot{0, 0, 1280, 0x8000}}) {
        check(!turn.ReserveAfArea(bad, false, false, now), "a position outside its own space is not reserved");
    }
    check(turn.ReserveAfArea(kSpot, false, false, now) && turn.Busy(), "one move");
    const auto view = turn.View(now);
    check(view.running && view.af_area && !view.outcome && !view.action, "it is shown as running, as a move, and no focus result is made");
    check(!turn.ReserveAfArea(kSpot, false, false, now) && !turn.Reserve(LiveFocusAction::AutoFocus, false, false, now),
        "one place: nothing else is reserved behind it");
    // A focus press is not run by the turn's focus step, and its reservation stays.
    bool ran = false;
    const auto none = turn.RunReserved([&](Time) -> std::optional<DWORD> { ran = true; return 0x2001; }, [&](Time) { ran = true; return 0U; },
        [&](const WpdValues&, Time) -> std::optional<WpdLiveViewCommandResult> { ran = true; return {}; }, [&] { ran = true; });
    check(!none && !ran && turn.Busy(), "the focus step does not run a move and does not drop it");
    const auto end = turn.RunAfAreaReservation([&](const ProductLiveAfAreaSpot&, Time, auto) -> ProductLiveAfAreaEnd {
        return ProductLiveAfAreaEnd::Placed;
    }, [&] { ran = true; });
    check(end == ProductLiveAfAreaEnd::Placed && !ran && !turn.Busy(), "the move runs once and frees the place");
    check(turn.View(Clock::now()).af_end == ProductLiveAfAreaEnd::Placed && !turn.View(Clock::now()).af_area, "its end is kept");
    {   // And the step of the move does not run a focus press.
        AfRig focus;
        check(focus.turn.Reserve(LiveFocusAction::Near, false, false, Clock::now()), "a focus press");
        check(!focus.turn.ReserveAfArea(kSpot, false, false, Clock::now()), "no move behind a press");
        bool af_ran = false;
        const auto not_run = focus.turn.RunAfAreaReservation([&](const ProductLiveAfAreaSpot&, Time, auto) -> ProductLiveAfAreaEnd {
            af_ran = true;
            return ProductLiveAfAreaEnd::Placed;
        }, [&] { af_ran = true; });
        check(!not_run && !af_ran && focus.turn.Busy(), "the step of the move does not run a focus press");
    }
    {   // During a frame transfer the move waits for the END of that frame; a failed transfer drops it, and says nothing about focus.
        AfRig waiting;
        check(waiting.turn.BeginFrame() && waiting.Reserve() && waiting.turn.Busy(), "a move during a transfer waits");
        waiting.turn.EndFrame(std::nullopt);
        const auto dropped = waiting.turn.View(Clock::now());
        check(!dropped.busy && !dropped.outcome && dropped.af_end == ProductLiveAfAreaEnd::NotSent, "a failed transfer drops it: not sent, no focus result");
        AfRig kept;
        check(kept.turn.BeginFrame() && kept.Reserve(), "a move during a transfer");
        kept.turn.TransferEnded();
        check(kept.Step() && kept.worker.sends == 1 && kept.worker.end == ProductLiveAfAreaEnd::Placed,
            "it runs between that frame and the next, and the next frame can be taken");
    }
    {   // Past its deadline nothing is sent, not even DeviceReady.
        AfRig old;
        const auto past = Clock::now() - std::chrono::seconds(11);
        check(old.turn.BeginFrame(), "a frame");
        old.turn.EndFrame(past);
        check(old.turn.ReserveAfArea(kSpot, false, false, past), "reserved at the time of that frame");
        check(old.Step(), "the frame is taken");
        check(old.worker.ready_calls == 0 && old.worker.sends == 0 && old.turn.View(Clock::now()).af_end == ProductLiveAfAreaEnd::NotSent,
            "a move past its deadline sends nothing");
    }
    {   // The focus step leaves a move to the move's step, but a move past its deadline is dropped there as well: a worker without the step of
        // the move must not hold the frames for ever (M3). A move before its deadline stays; a focus press is judged as before.
        AfRig expired;
        const auto past = Clock::now() - std::chrono::seconds(11);
        expired.turn.FrameDecoded(past);
        check(expired.turn.ReserveAfArea(kSpot, false, false, past) && expired.turn.Busy(), "a move reserved at the time of a frame that is past");
        bool expired_ran = false;
        const auto expired_none = expired.turn.RunReserved([&](Time) -> std::optional<DWORD> { expired_ran = true; return 0x2001; },
            [&](Time) { expired_ran = true; return 0U; },
            [&](const WpdValues&, Time) -> std::optional<WpdLiveViewCommandResult> { expired_ran = true; return {}; }, [&] { expired_ran = true; });
        const auto expired_view = expired.turn.View(Clock::now());
        check(!expired_none && !expired_ran && !expired.turn.Busy() && expired_view.af_end == ProductLiveAfAreaEnd::NotSent && !expired_view.outcome,
            "the focus step drops a move past its deadline: nothing is run, it is not sent, and no focus result is made");
        expired.turn.FrameDecoded(Clock::now());
        check(expired.Reserve(), "and the place is free again");
    }
    {   // A retired turn takes no move and runs none.
        AfRig retired;
        check(retired.Reserve(), "reserved");
        retired.turn.Retire();
        check(!retired.Step() && retired.worker.sends == 0 && !retired.Reserve(), "a retired turn sends nothing and takes nothing");
    }
    {   // A worker without the step of the move still runs a focus press through the shared worker step.
        WpdProductLiveGate gate;
        StartUp(gate);
        ProductLiveFocusTurn focus_turn(gate);
        FocusOnlyWorker worker;
        check(focus_turn.BeginFrame(), "a frame");
        focus_turn.EndFrame(Clock::now());
        check(focus_turn.Reserve(LiveFocusAction::AutoFocus, false, false, Clock::now()), "a press");
        check(ProductLiveFocusBetweenFrames(focus_turn, worker) && worker.drives == 1, "the press runs and the frame is taken");
    }
}

// T4: the five ends of a move on the shared flow, and what each leaves behind. One request at most for one click, in every case.
void AfAreaFiveEnds() {
    const std::string expected_sent = DumpRequest(BuildPreviewAfPointRequest(kSpot.x, kSpot.y).Get());
    {   // Placed: DeviceReady, the mode, one request, DeviceReady.
        AfRig rig;
        auto& w = rig.worker;
        check(rig.Reserve(), "reserved");
        check(rig.Step(), "the frame is taken");
        check(w.end == ProductLiveAfAreaEnd::Placed && w.result && w.result->outcome == LiveAfOutcome::Placed, "placed");
        check(w.ready_calls == 2 && w.mode_reads == 1 && w.sends == 1 && w.sent.size() == 1 && w.sent[0] == expected_sent,
            "ready, mode, one request, ready; the request is the development window's");
        check(w.stops == 0 && !rig.turn.AfAreaRefused() && !rig.turn.Retired() && !rig.turn.Busy(), "nothing else happens");
        check(rig.Reserve(), "the next click is taken");
    }
    for (const DWORD code : {0xa00bU, 0xa004U, 0x2002U, 0x2019U}) {   // refused by the body, each with its own code kept
        AfRig rig;
        auto& w = rig.worker;
        w.response = code;
        check(rig.Reserve(), "a move that the body refuses");
        check(rig.Step(), "the frame is taken");
        check(w.end == ProductLiveAfAreaEnd::Refused && w.result && w.result->outcome == LiveAfOutcome::RefusedByBody &&
            w.result->command.mtp_response == code, "refused with its code");
        check(w.sends == 1 && w.ready_calls == 2 && w.stops == 0 && !rig.turn.Retired(), "one request, readiness settled, the pair runs on");
        check(rig.turn.AfAreaRefused() && rig.turn.View(Clock::now()).af_end == ProductLiveAfAreaEnd::Refused, "the refusal is kept as a record");
        // The camera that refused takes no more moves of the AF frame until its Live View starts again: nothing is reserved or sent.
        check(!rig.Reserve(), "after a refusal the next click is not taken");
        w.AfAreaBetweenFrames();
        check(w.sends == 1 && !rig.turn.Busy() && rig.turn.View(Clock::now()).af_refused, "and nothing is sent for it");
        check(!rig.turn.Retired() && w.stops == 0, "the turn is not retired and the pair runs on");
        // The other camera is not touched by it.
        AfRig other;
        check(other.Reserve(), "the other camera takes its click");
        other.worker.AfAreaBetweenFrames();
        check(other.worker.sends == 1, "and sends it");
        // A Live View that starts again makes a new turn: the move is taken and sent again.
        AfRig again;
        check(again.Reserve(), "a new turn takes the click");
        again.worker.AfAreaBetweenFrames();
        check(again.worker.sends == 1, "and sends it");
    }
    for (int variant = 0; variant < 4; ++variant) {   // not known: the pair stops, the turn is retired, nothing is sent again
        AfRig rig;
        auto& w = rig.worker;
        if (variant == 0) w.transport_failure = true;
        if (variant == 1) w.throw_after_send = true;
        if (variant == 2) w.fail_ready_at = 2;      // the completion cannot be established after the request was sent
        if (variant == 3) w.throw_ready_at = 2;
        check(rig.Reserve(), "a move whose result is not known");
        check(!rig.Step(), "the turn is retired: no frame is taken");
        check(w.end == ProductLiveAfAreaEnd::Uncertain || variant == 1 || variant == 3, "uncertain");
        check(w.sends == 1 && w.stops == 1, "one request and one stop of the pair");
        check(rig.turn.Retired() && rig.turn.View(Clock::now()).af_end == ProductLiveAfAreaEnd::Uncertain, "the turn is retired and says so");
        check(!rig.Reserve() && !rig.turn.BeginFrame(), "nothing is reserved again");
        w.AfAreaBetweenFrames();
        check(w.sends == 1, "and nothing is sent again");
    }
    for (const DWORD mode : {3U, 4U, 1U, 5U, 99U, 0xffffffffU}) {   // manual focus and every mode that is not AF-S or AF-F: no request
        AfRig rig;
        auto& w = rig.worker;
        w.mode = mode;
        check(rig.Reserve() && rig.Step(), "a move in a mode that is not AF-S or AF-F");
        check(w.end == ProductLiveAfAreaEnd::NotSent && w.result && w.result->outcome == LiveAfOutcome::Blocked && w.sends == 0 &&
            w.ready_calls == 1 && w.stops == 0, "blocked: nothing is sent");
        check(!rig.turn.Busy() && !rig.turn.Retired(), "the place is free again");
    }
    for (const DWORD mode : {0U, 2U}) {
        AfRig rig;
        rig.worker.mode = mode;
        check(rig.Reserve() && rig.Step() && rig.worker.sends == 1, "AF-S and AF-F send");
    }
    for (int variant = 0; variant < 7; ++variant) {   // not sent: the space changed, the header is too old, stop, the port, the DeviceReady
        AfRig rig;
        auto& w = rig.worker;
        if (variant == 0) w.bounds = LiveAfBounds{1024, 852, Clock::now()};
        if (variant == 1) w.bounds = LiveAfBounds{1280, 768, Clock::now()};
        if (variant == 2) w.bounds = LiveAfBounds{1280, 852, Clock::now() - std::chrono::seconds(3)};
        if (variant == 3) w.bounds.reset();
        if (variant == 4) w.stopping = true;
        if (variant == 5) w.port_refuses = true;
        if (variant == 6) w.fail_ready_at = 1;
        check(rig.Reserve(), "reserved");
        w.AfAreaBetweenFrames();
        check(w.sends == 0 && w.stops == 0 && !rig.turn.Retired() && !rig.turn.Busy(), "not sent, and the pair runs on");
        check(w.end == ProductLiveAfAreaEnd::NotSent, "not sent");
        check(rig.turn.View(Clock::now()).af_end == ProductLiveAfAreaEnd::NotSent, "the turn says so");
    }
    {   // An exception before the request is not an uncertain result.
        AfRig rig;
        rig.worker.throw_ready_at = 1;
        check(rig.Reserve(), "reserved");
        rig.worker.AfAreaBetweenFrames();
        check(rig.worker.sends == 0 && rig.worker.stops == 0 && !rig.turn.Retired() && !rig.turn.Busy(),
            "a failure before the request sends nothing and stops nothing");
    }
    {   // A hundred clicks are a hundred requests, one each, and every one is the request for its own position.
        AfRig rig;
        for (DWORD i = 0; i < 100; ++i) {
            check(rig.Reserve(ProductLiveAfAreaSpot{i, 99 - i, 1280, 852}), "reserved");
            rig.worker.AfAreaBetweenFrames();
        }
        check(rig.worker.sends == 100 && rig.worker.sent.size() == 100 && rig.worker.sent[7] == DumpRequest(BuildLiveAfAreaRequest(7, 92).Get()),
            "one request for each click");
    }
}

// T7 (camera-free half): the move through the turn and the move through the development window's flow, on the same fake body. The
// sentence, the order of the body's requests, the request and whether the pair stops are the same.
void AfAreaAgreesWithTheDevelopmentFlow() {
    struct Case {
        const char* name;
        DWORD mode{0};
        DWORD response{0x2001};
        bool transport_failure{}, completion_fails{}, bounds_changed{}, bounds_stale{};
    };
    const Case cases[]{{"placed"}, {"refused", 0, 0xa00b}, {"refused as busy", 0, 0x2019}, {"transport failure", 0, 0x2001, true},
        {"completion lost", 0, 0x2001, false, true}, {"refused and completion lost", 0, 0xa00b, false, true}, {"manual focus", 3},
        {"unsupported mode", 99}, {"space changed", 0, 0x2001, false, false, true}, {"header too old", 0, 0x2001, false, false, false, true},
        {"AF-F", 2}};
    for (const auto& c : cases) {
        const auto at = Clock::now();
        const LiveAfBounds bounds{c.bounds_changed ? 1024U : 1280U, 852, c.bounds_stale ? at - std::chrono::seconds(3) : at};
        // The development window.
        std::vector<std::string> dev_sent;
        unsigned dev_ready = 0, dev_modes = 0;
        PreviewAfPointHooks hooks;
        hooks.wait_ready = [&](DWORD* completion) {
            ++dev_ready;
            if (completion) *completion = 0x2001;
            return !(c.completion_fails && completion);
        };
        hooks.read_focus_mode = [&] { ++dev_modes; return c.mode; };
        hooks.bounds = [&] { return std::optional<LiveAfBounds>{bounds}; };
        hooks.now = [] { return LiveAfClock::now(); };
        hooks.stopping = [] { return false; };
        hooks.send = [&](IPortableDeviceValues* request) -> WpdLiveViewExchange {
            dev_sent.push_back(DumpRequest(request));
            if (c.transport_failure) return {E_FAIL, nullptr};
            return FinalReply(c.response);
        };
        const auto dev = RunPreviewAfPoint(PreviewAfPointRequest{static_cast<std::uint16_t>(kSpot.x), static_cast<std::uint16_t>(kSpot.y),
            static_cast<std::uint16_t>(kSpot.width), static_cast<std::uint16_t>(kSpot.height)}, hooks);
        // The operator screen.
        AfRig rig;
        auto& w = rig.worker;
        w.mode = c.mode;
        w.response = c.response;
        w.transport_failure = c.transport_failure;
        w.fail_ready_at = c.completion_fails ? 2 : 0;
        w.bounds = bounds;
        // The mark is set before the move is reserved, as the development window does.
        (void)w.AfAreaMark(LiveAfPoint{static_cast<std::uint16_t>(kSpot.x), static_cast<std::uint16_t>(kSpot.y),
            static_cast<std::uint16_t>(kSpot.width), static_cast<std::uint16_t>(kSpot.height)}, Clock::now());
        check(rig.Reserve(), c.name);
        w.AfAreaBetweenFrames();
        check(w.result.has_value(), c.name);
        if (!w.result) continue;
        check(w.result->outcome == dev.outcome && w.result->not_sent == dev.not_sent && w.result->admission == dev.admission,
            "the same outcome as the development window");
        check(LiveAfResultText(*w.result) == LiveAfResultText(dev), "the same sentence as the development window");
        check(w.sent == dev_sent, "the same requests, in the same bytes");
        check(w.ready_calls == dev_ready && w.mode_reads == dev_modes, "the same order on the body: DeviceReady, mode, request, DeviceReady");
        check((w.stops == 1) == (dev.outcome == LiveAfOutcome::Uncertain), "the pair stops exactly when the result is not known");
        check(rig.turn.AfAreaRefused() == (dev.outcome == LiveAfOutcome::RefusedByBody), "the refusal is recorded exactly when the body refused");
        // The red mark of the click stays only while the move is placed (DevPreviewCamera::ApplyAfPoint forgets it for every other outcome).
        const bool placed = dev.outcome == LiveAfOutcome::Placed;
        const auto kept = w.AfAreaView();
        check(kept.request.has_value() == placed, "the red mark stays exactly when the move was placed");
        check(ProductLiveAfAreaRequestShown(kept, false) == placed, "and is shown exactly then");
        check(ProductLiveAfAreaRequestShown(kept, true) == placed, "a move that did not end placed has no mark to show, running or not");
    }
}

// The red mark after a move that never ran: a reservation that the turn dropped is no placed move, so it shows nothing (the development
// window has no such drop; its mark is kept for a placed move only). A click that was not reserved gives back what it replaced.
void AfAreaRedMarkAfterADrop() {
    const LiveAfPoint point{static_cast<std::uint16_t>(kSpot.x), static_cast<std::uint16_t>(kSpot.y), static_cast<std::uint16_t>(kSpot.width),
        static_cast<std::uint16_t>(kSpot.height)};
    {   // Dropped by a failed frame transfer.
        AfRig rig;
        check(rig.turn.BeginFrame(), "a transfer");
        (void)rig.worker.AfAreaMark(point, Clock::now());
        check(rig.Reserve(), "the move waits for the END of the transfer");
        const auto running = rig.worker.AfAreaView();
        check(ProductLiveAfAreaRequestShown(running, rig.turn.View(Clock::now()).af_area), "the mark is shown while the move waits");
        rig.turn.EndFrame(std::nullopt);
        check(rig.turn.View(Clock::now()).af_end == ProductLiveAfAreaEnd::NotSent && rig.worker.finished == 0, "the transfer failed: dropped, nothing ran");
        check(!ProductLiveAfAreaRequestShown(rig.worker.AfAreaView(), rig.turn.View(Clock::now()).af_area), "a dropped move shows no mark");
    }
    {   // Dropped because the reservation was past its deadline when the worker came to it.
        AfRig old;
        const auto past = Clock::now() - std::chrono::seconds(11);
        check(old.turn.BeginFrame(), "a frame");
        old.turn.EndFrame(past);
        (void)old.worker.AfAreaMark(point, past);
        check(old.turn.ReserveAfArea(kSpot, false, false, past), "reserved at the time of that frame");
        check(old.Step() && old.worker.finished == 0, "dropped without a run");
        check(!ProductLiveAfAreaRequestShown(old.worker.AfAreaView(), false), "a move past its deadline shows no mark");
    }
    {   // A move that ended NotSent through the run itself (nothing was sent).
        AfRig rig;
        (void)rig.worker.AfAreaMark(point, Clock::now());
        check(rig.Reserve(), "reserved");
        const auto end = rig.turn.RunAfAreaReservation([&](const ProductLiveAfAreaSpot&, Time, auto) { return ProductLiveAfAreaEnd::NotSent; },
            [] { check(false, "a known result stops nothing"); });
        check(end == ProductLiveAfAreaEnd::NotSent && !ProductLiveAfAreaRequestShown(rig.worker.AfAreaView(), false), "a run that sent nothing shows no mark");
    }
    {   // Not reserved: the click gives back the mark, the result and the end that it replaced.
        AfRig rig;
        auto& w = rig.worker;
        const LiveAfPoint first{10, 20, 1280, 852}, second{30, 40, 1280, 852};
        (void)w.AfAreaMark(first, Clock::now());
        check(rig.Reserve(ProductLiveAfAreaSpot{10, 20, 1280, 852}), "the first click");
        w.AfAreaBetweenFrames();
        const auto before = w.AfAreaView();
        check(before.request && before.request->x == 10 && before.end == ProductLiveAfAreaEnd::Placed, "placed");
        const auto marked = w.AfAreaMark(second, Clock::now() + std::chrono::milliseconds(1));
        const auto during = w.AfAreaView();
        check(during.request && during.request->x == 30 && !during.result && !during.end, "the second click takes the mark and clears the result");
        w.AfAreaUnmark(marked);
        const auto after = w.AfAreaView();
        check(after.request && after.request->x == 10 && after.request->at == before.request->at && after.end == ProductLiveAfAreaEnd::Placed &&
            after.result && after.result->outcome == LiveAfOutcome::Placed, "not reserved: the mark, the result and the end come back");
        // A move that ended between the mark and the give back keeps its own result.
        const auto marked_again = w.AfAreaMark(second, Clock::now() + std::chrono::milliseconds(2));
        w.AfAreaFinished(LiveAfResult{LiveAfOutcome::RefusedByBody}, ProductLiveAfAreaEnd::Refused);
        w.AfAreaUnmark(marked_again);
        const auto late = w.AfAreaView();
        check(!late.request && late.end == ProductLiveAfAreaEnd::Refused && late.result && late.result->outcome == LiveAfOutcome::RefusedByBody,
            "a result that arrived since is not overwritten, and a refused move has no mark");
    }
}

using UnsignedPair = std::pair<std::uint32_t, std::uint32_t>;

// The development window's answer to a click whose header is old, or of another size: the shared flow finds the space unusable and sends
// nothing. Its sentence is what the operator screen must say too.
LiveAfResult DevelopmentNotSentFor(const LiveAfBounds& bounds) {
    PreviewAfPointHooks hooks;
    hooks.wait_ready = [](DWORD* completion) {
        if (completion) *completion = 0x2001;
        return true;
    };
    hooks.read_focus_mode = [] { return 0U; };
    hooks.bounds = [&] { return std::optional<LiveAfBounds>{bounds}; };
    hooks.now = [] { return LiveAfClock::now(); };
    hooks.stopping = [] { return false; };
    hooks.send = [](IPortableDeviceValues*) -> WpdLiveViewExchange {
        check(false, "the development window sends nothing for a header that is old or of another size");
        return {E_FAIL, nullptr};
    };
    return RunPreviewAfPoint(PreviewAfPointRequest{600, 400, 1280, 852}, hooks);
}

// H1: the press of one click on the camera's newest frame, as the development window reads a click: the newest header converts it, whatever
// frame number the click names; an old header, another size and an unknown header send nothing and give the window's sentence.
void AfAreaPressOfAClick() {
    const auto header = RigHeader();
    const auto point = LiveAfPointFromClick(LiveAfRect{0, 0, 640, 426}, 320, 213, header);   // the development window's position
    check(point.has_value(), "the development window's position for the click");
    const std::string expected = point ? DumpRequest(BuildPreviewAfPointRequest(point->x, point->y).Get()) : std::string{};
    // The click names any frame number: only the newest header and the size of the picture count.
    for (const std::uint32_t number : {0U, 1U, 5U, 6U, 4000000000U}) {
        AfRig rig;
        auto& w = rig.worker;
        const ProductLiveAfAreaClick click{number, 640, 426, 320, 213};
        check(ReserveProductLiveAfAreaOn(w, 0, click, true, Clock::now()) == ProductLiveAfAreaPress::Reserved, "reserved whatever frame is named");
        check(rig.turn.Busy() && w.AfAreaView().request.has_value(), "a move is reserved and the red mark is set");
        w.AfAreaBetweenFrames();
        check(w.sends == 1 && w.sent.size() == 1 && w.sent[0] == expected, "one request, the development window's, from the newest header");
        const auto kept = w.AfAreaView();
        check(w.end == ProductLiveAfAreaEnd::Placed && kept.request.has_value() && ProductLiveAfAreaRequestShown(kept, false),
            "placed: the red mark stays");
    }
    {   // The header of the newest frame converts the click: another header gives another position.
        AfRig rig;
        auto& w = rig.worker;
        auto other = header;
        other.image_width = 1290;
        w.newest = ProductLiveAfAreaFrame{3, 640, 426, other, Clock::now()};
        w.bounds = LiveAfBounds{1290, 852, Clock::now()};
        const auto other_point = LiveAfPointFromClick(LiveAfRect{0, 0, 640, 426}, 320, 213, other);
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 320, 213}, true, Clock::now()) == ProductLiveAfAreaPress::Reserved &&
            other_point, "reserved");
        w.AfAreaBetweenFrames();
        check(other_point && w.sent.size() == 1 && w.sent[0] == DumpRequest(BuildPreviewAfPointRequest(other_point->x, other_point->y).Get()) &&
            other_point->width == 1290, "converted with the newest header");
    }
    {   // The header is older than two seconds: taken, nothing reserved, nothing sent, the window's sentence; the red mark is forgotten.
        AfRig rig;
        auto& w = rig.worker;
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 320, 213}, true, Clock::now()) == ProductLiveAfAreaPress::Reserved, "a first move");
        w.AfAreaBetweenFrames();
        check(w.AfAreaView().request.has_value(), "placed, with its mark");
        const auto later = Clock::now() + std::chrono::seconds(3);
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 100, 100}, true, later) == ProductLiveAfAreaPress::NotSent, "taken, not sent");
        const auto window = DevelopmentNotSentFor(LiveAfBounds{1280, 852, LiveAfClock::now() - std::chrono::seconds(3)});
        check(window.outcome == LiveAfOutcome::NotSent && !LiveAfResultText(window).empty(), "the window's flow sends nothing for an old header");
        const auto kept = w.AfAreaView();
        check(kept.notice == LiveAfResultText(window), "the sentence is the window's");
        check(!rig.turn.Busy() && w.sends == 1 && !kept.request.has_value(), "nothing is reserved, nothing more is sent, the mark is forgotten");
        w.AfAreaBetweenFrames();
        check(w.sends == 1, "and nothing runs");
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 100, 100}, true, Clock::now()) == ProductLiveAfAreaPress::Reserved &&
            w.AfAreaView().notice.empty(), "the next click is taken, and the sentence of the earlier one is gone");
    }
    {   // The click is on a picture of another size.
        const auto window = DevelopmentNotSentFor(LiveAfBounds{1024, 852, LiveAfClock::now()});
        check(window.outcome == LiveAfOutcome::NotSent && window.not_sent == LiveAfNotSent::BoundsChanged, "the window's flow: the space is not the click's");
        for (const auto& size : {UnsignedPair{639, 426}, UnsignedPair{640, 425}, UnsignedPair{1280, 852}}) {
            AfRig rig;
            auto& w = rig.worker;
            const auto press = ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, size.first, size.second, 10, 10}, true, Clock::now());
            check(press == ProductLiveAfAreaPress::NotSent && w.AfAreaView().notice == LiveAfResultText(window), "taken, with the window's sentence");
            check(!rig.turn.Busy() && w.sends == 0 && !w.AfAreaView().request.has_value(), "nothing reserved or sent");
            w.AfAreaBetweenFrames();
            check(w.sends == 0 && w.ready_calls == 0, "and nothing reaches the body");
        }
    }
    {   // No usable header: the window's sentence for an unknown position; an earlier red mark is left.
        AfRig rig;
        auto& w = rig.worker;
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 320, 213}, true, Clock::now()) == ProductLiveAfAreaPress::Reserved, "a first move");
        w.AfAreaBetweenFrames();
        w.newest->header.reset();
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 10, 10}, true, Clock::now()) == ProductLiveAfAreaPress::NotSent, "taken, not sent");
        const auto kept = w.AfAreaView();
        check(kept.notice == LiveAfHeaderUnknownText() && kept.request.has_value() && !rig.turn.Busy() && w.sends == 1,
            "the window's sentence, the mark stays, nothing is reserved or sent");
        w.newest.reset();
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 10, 10}, true, Clock::now()) == ProductLiveAfAreaPress::NotSent &&
            w.AfAreaView().notice == LiveAfHeaderUnknownText(), "no frame at all is the same");
    }
    {   // A click that cannot be taken changes nothing: manual focus and other modes, a lease that is not ours, a pixel outside the picture.
        for (const DWORD mode : {3U, 4U, 1U, 99U, 0xffffffffU}) {
            AfRig rig;
            check(ReserveProductLiveAfAreaOn(rig.worker, mode, ProductLiveAfAreaClick{5, 640, 426, 10, 10}, true, Clock::now()) == ProductLiveAfAreaPress::Refused &&
                !rig.turn.Busy() && !rig.worker.record.request && rig.worker.record.notice.empty(), "a mode that is not AF-S or AF-F is refused and changes nothing");
        }
        AfRig rig;
        auto& w = rig.worker;
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 10, 10}, false, Clock::now()) == ProductLiveAfAreaPress::Refused &&
            !rig.turn.Busy() && !w.record.request, "a settings write lease that is not ours refuses");
        for (const auto& pixel : {UnsignedPair{640, 10}, UnsignedPair{10, 426}, UnsignedPair{4000000000U, 0}}) {
            check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, pixel.first, pixel.second}, true, Clock::now()) ==
                ProductLiveAfAreaPress::Refused && !rig.turn.Busy() && !w.record.request, "a pixel outside the picture is not taken");
        }
        // One at a time: a click behind a reservation changes neither the reservation nor its mark.
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 10, 10}, true, Clock::now()) == ProductLiveAfAreaPress::Reserved, "one move");
        const auto first = w.AfAreaView();
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 600, 400}, true, Clock::now()) == ProductLiveAfAreaPress::Refused, "no second move");
        const auto again = w.AfAreaView();
        check(first.request && again.request && first.request->x == again.request->x && first.request->y == again.request->y &&
            first.request->at == again.request->at, "the mark of the first is the one that stays");
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 1280, 852, 10, 10}, true, Clock::now()) == ProductLiveAfAreaPress::Refused,
            "even a click on a picture of another size is not answered while a move is reserved");
    }
    {   // A retired turn takes nothing; a turn that cannot take the reservation after the mark gives the mark back.
        AfRig retired;
        retired.turn.Retire();
        check(ReserveProductLiveAfAreaOn(retired.worker, 0, ProductLiveAfAreaClick{5, 640, 426, 10, 10}, true, Clock::now()) == ProductLiveAfAreaPress::Refused &&
            !retired.worker.record.request, "a retired turn refuses");
        AfRig stale;
        auto& w = stale.worker;
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 320, 213}, true, Clock::now()) == ProductLiveAfAreaPress::Reserved, "a first move");
        w.AfAreaBetweenFrames();
        const auto before = w.AfAreaView();
        check(stale.turn.BeginFrame(), "a frame");
        stale.turn.EndFrame(Clock::now() - std::chrono::seconds(3));   // the turn has no fresh frame, but the header of the rig is fresh
        check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, 640, 426, 100, 100}, true, Clock::now()) == ProductLiveAfAreaPress::Refused, "the turn does not take it");
        const auto after = w.AfAreaView();
        check(!stale.turn.Busy() && before.request && after.request && after.request->at == before.request->at && after.end == before.end &&
            after.result && after.result->outcome == LiveAfOutcome::Placed, "and the mark and the result of the move before are back");
    }
}

// T1 and T2: a click on the JPEG of the newest frame, in the space of that frame's header; and the frame cut to the picture.
void AfAreaClickAndRectangle() {
    D810AfHeader header;
    header.image_width = 1280;
    header.image_height = 852;
    header.frame_width = 160;
    header.frame_height = 120;
    header.center_x = 640;
    header.center_y = 426;
    const auto at = Clock::now();
    ProductLiveAfAreaKept kept;
    kept.newest = ProductLiveAfAreaFrame{5, 640, 426, header, at};
    const auto read = [&](unsigned width, unsigned height, std::uint32_t x, std::uint32_t y, Time now) {
        return ProductLiveAfAreaReadClick(kept, width, height, x, y, now);
    };
    const auto spot = [&](unsigned width, unsigned height, std::uint32_t x, std::uint32_t y, Time now) {
        return read(width, height, x, y, now).spot;
    };
    // The same position as the click on a picture drawn at the size of the JPEG, which the development window takes through the same two steps (the JPEG pixel is the clicked pixel there).
    const std::uint32_t pixels[][2]{{0, 0}, {320, 213}, {639, 425}, {10, 400}, {600, 5}};
    for (const auto& pixel : pixels) {
        const auto point = spot(640, 426, pixel[0], pixel[1], at);
        const auto one_step = LiveAfPointFromClick(LiveAfRect{0, 0, 640, 426}, static_cast<int>(pixel[0]), static_cast<int>(pixel[1]), header);
        check(point && one_step && point->x == one_step->x && point->y == one_step->y && point->width == 1280 && point->height == 852,
            "the click is the development window's position for the same pixel");
    }
    const auto top_left = spot(640, 426, 0, 0, at), bottom_right = spot(640, 426, 639, 425, at);
    check(top_left && top_left->x == 80 && top_left->y == 60 && bottom_right && bottom_right->x == 1200 && bottom_right->y == 792,
        "the corners are moved inside by half the frame");
    check(read(640, 426, 640, 10, at).kind == ProductLiveAfAreaClickKind::Outside && read(640, 426, 10, 426, at).kind == ProductLiveAfAreaClickKind::Outside &&
        read(0, 426, 0, 0, at).kind == ProductLiveAfAreaClickKind::Outside, "a pixel outside the picture is not a position, and is not an old picture either");
    // A picture of another size is not the newest frame's: nothing can be sent, and the shared flow's sentence for a changed space is the answer.
    const auto window_changed = DevelopmentNotSentFor(LiveAfBounds{1024, 852, LiveAfClock::now()});
    const auto window_old = DevelopmentNotSentFor(LiveAfBounds{1280, 852, LiveAfClock::now() - std::chrono::seconds(3)});
    check(LiveAfResultText(window_changed) == LiveAfResultText(window_old) && !LiveAfResultText(window_old).empty(), "the window says the same for both");
    for (const auto& size : {UnsignedPair{639, 426}, UnsignedPair{640, 425}, UnsignedPair{1280, 852}}) {
        const auto reading = read(size.first, size.second, 10, 10, at);
        check(reading.kind == ProductLiveAfAreaClickKind::Old && !reading.spot && reading.not_sent == LiveAfNotSent::BoundsChanged &&
            LiveAfResultText(LiveAfResult{LiveAfOutcome::NotSent, reading.not_sent}) == LiveAfResultText(window_changed),
            "a size other than the frame's is taken, sends nothing, and says what the development window says");
    }
    {
        const auto old = read(640, 426, 10, 10, at + std::chrono::seconds(2));
        const auto future = read(640, 426, 10, 10, at - std::chrono::milliseconds(1));
        check(old.kind == ProductLiveAfAreaClickKind::Old && !old.spot && old.not_sent == LiveAfNotSent::BoundsUnusable && future.kind == ProductLiveAfAreaClickKind::Old &&
            LiveAfResultText(LiveAfResult{LiveAfOutcome::NotSent, old.not_sent}) == LiveAfResultText(window_old),
            "a header older than two seconds, or from the future, is taken, sends nothing, and says what the development window says");
        check(read(640, 426, 10, 10, at + std::chrono::milliseconds(1999)).kind == ProductLiveAfAreaClickKind::Position, "one that is younger than two seconds is used");
    }
    {   // The number of the frame is not part of the reading, and a header of the newest frame is the one that converts.
        const auto a = ProductLiveAfAreaReadClick(kept, 640, 426, 320, 213, at);
        auto renumbered = kept;
        renumbered.newest->number = 4000000000ULL;
        const auto b = ProductLiveAfAreaReadClick(renumbered, 640, 426, 320, 213, at);
        check(a.spot && b.spot && a.spot->x == b.spot->x && a.spot->y == b.spot->y, "the frame number does not change the position");
    }
    {
        auto unusable = kept;
        unusable.newest->header.reset();
        const auto none = ProductLiveAfAreaReadClick(ProductLiveAfAreaKept{}, 640, 426, 10, 10, at);
        const auto unknown = ProductLiveAfAreaReadClick(unusable, 640, 426, 10, 10, at);
        check(unknown.kind == ProductLiveAfAreaClickKind::HeaderUnknown && none.kind == ProductLiveAfAreaClickKind::HeaderUnknown && !unknown.spot && !none.spot,
            "a frame without a usable header, or none, is taken as an unknown position (the window's sentence)");
    }
    // Every pixel gives a position that the reservation takes.
    {
        bool all = true;
        for (std::uint32_t x = 0; x < 640; x += 13) {
            for (std::uint32_t y = 0; y < 426; y += 13) {
                const auto point = spot(640, 426, x, y, at);
                AfRig rig;
                if (!point || !rig.Reserve(*point)) all = false;
            }
        }
        check(all, "every pixel of the picture is a position that can be reserved");
    }
    // The frame of the header in the pixels of the JPEG, cut to the JPEG.
    const auto inside = LiveAfFrameInJpeg(header, 640, 426);
    check(inside && inside->left == 280 && inside->top == 183 && inside->width == 80 && inside->height == 60, "the frame in the JPEG");
    const auto same = ProductLiveAfAreaClip(inside, 640, 426);
    check(same && inside && same->left == inside->left && same->top == inside->top && same->width == inside->width && same->height == inside->height,
        "a frame inside the picture is not changed");
    const int centers[][2]{{0, 0}, {1279, 851}, {0, 851}, {1279, 0}, {5, 600}, {640, 3}};
    for (const auto& center : centers) {
        auto edge = header;
        edge.center_x = center[0];
        edge.center_y = center[1];
        const auto raw = LiveAfFrameInJpeg(edge, 640, 426);
        const auto cut = ProductLiveAfAreaClip(raw, 640, 426);
        check(raw && cut && cut->width >= 1 && cut->height >= 1 && cut->left >= 0 && cut->top >= 0 && cut->left + cut->width <= 640 &&
            cut->top + cut->height <= 426, "a frame at the edge is cut to the picture");
        check(raw && cut && cut->left == std::max(raw->left, 0) && cut->top == std::max(raw->top, 0) &&
            cut->left + cut->width == std::min(raw->left + raw->width, 640) && cut->top + cut->height == std::min(raw->top + raw->height, 426),
            "and is the part of it that lies inside");
    }
    check(!ProductLiveAfAreaClip(LiveAfRect{640, 0, 10, 10}, 640, 426) && !ProductLiveAfAreaClip(LiveAfRect{-20, 0, 10, 10}, 640, 426) &&
        !ProductLiveAfAreaClip(LiveAfRect{0, 0, 0, 10}, 640, 426) && !ProductLiveAfAreaClip(std::nullopt, 640, 426),
        "a rectangle with no pixel inside, or none, gives nothing");
}

// T1: the click of the development window and the click of the operator screen are one position. The window converts a display click in two
// steps (PreviewAfPointFromDisplay: the display pixel -> the JPEG pixel that holds its middle -> the header's space); the operator screen sends
// that JPEG pixel and the product takes it from there (ProductLiveAfAreaReadClick, ReserveProductLiveAfAreaOn). For the same picture, the same
// header and the same click, the position and the space it is in, the red mark and the bytes of the request are equal, field by field.
void AfAreaWindowAndProductAgree() {
    struct Shown {
        const char* name;
        LiveAfRect picture;
        unsigned jpeg_width, jpeg_height;
    };
    const Shown pictures[]{
        {"drawn at the size of the JPEG", {12, 174, 640, 426}, 640, 426},
        {"twice the size", {0, 0, 1280, 852}, 640, 426},
        {"twice the size, origin moved", {100, 200, 1280, 852}, 640, 426},
        {"half the size", {12, 174, 320, 213}, 640, 426},
        {"a scale that does not divide", {7, 9, 1000, 700}, 640, 426},
        {"left of the window origin", {-30, -20, 447, 298}, 640, 426},
        {"a larger JPEG", {20, 30, 400, 266}, 1280, 852},
    };
    D810AfHeader other = RigHeader();
    other.image_width = 2000;
    other.image_height = 1331;
    other.frame_width = 300;
    other.frame_height = 200;
    const D810AfHeader headers[]{RigHeader(), other};
    unsigned compared = 0, outside = 0;
    for (const auto& header : headers) {
        for (const auto& shown : pictures) {
            const auto& p = shown.picture;
            // The four corners, the middle and the pixels on each side of it, a position on a third of each side, and the pixels just outside.
            const int offsets[][2]{{0, 0}, {p.width - 1, 0}, {0, p.height - 1}, {p.width - 1, p.height - 1}, {p.width / 2, p.height / 2},
                {p.width / 2 - 1, p.height / 2}, {p.width / 2, p.height / 2 - 1}, {p.width / 2 + 1, p.height / 2 + 1}, {p.width / 3, p.height / 3},
                {p.width - 2, 1}, {-1, p.height / 2}, {p.width, p.height / 2}, {p.width / 2, -1}, {p.width / 2, p.height}};
            for (const auto& offset : offsets) {
                const int click_x = p.left + offset[0], click_y = p.top + offset[1];
                const auto window = PreviewAfPointFromDisplay(p, click_x, click_y, shown.jpeg_width, shown.jpeg_height, header);
                const auto pixel = LiveAfJpegPixelFromDisplay(p, click_x, click_y, shown.jpeg_width, shown.jpeg_height);
                if (!pixel) {
                    ++outside;
                    check(!window, "a click outside the picture is not a position in the window either");
                    continue;
                }
                check(window.has_value(), shown.name);
                if (!window) continue;
                ++compared;
                const auto at = Clock::now();
                AfRig rig;
                auto& w = rig.worker;
                w.newest = ProductLiveAfAreaFrame{5, shown.jpeg_width, shown.jpeg_height, header, at};
                w.bounds = LiveAfBounds{static_cast<unsigned>(header.image_width), static_cast<unsigned>(header.image_height), at};
                const auto px = static_cast<std::uint32_t>(pixel->x), py = static_cast<std::uint32_t>(pixel->y);
                const auto reading = ProductLiveAfAreaReadClick(w.AfAreaView(), shown.jpeg_width, shown.jpeg_height, px, py, at);
                check(reading.kind == ProductLiveAfAreaClickKind::Position && reading.spot.has_value(), shown.name);
                if (!reading.spot) continue;
                check(reading.spot->x == window->x && reading.spot->y == window->y && reading.spot->width == window->width &&
                    reading.spot->height == window->height, "the position and its space are the window's, field by field");
                check(ReserveProductLiveAfAreaOn(w, 0, ProductLiveAfAreaClick{5, shown.jpeg_width, shown.jpeg_height, px, py}, true, Clock::now()) ==
                    ProductLiveAfAreaPress::Reserved, "the product takes the click");
                const auto mark = w.AfAreaView().request;
                check(mark && mark->x == window->x && mark->y == window->y && mark->width == window->width && mark->height == window->height,
                    "the red mark is the window's position");
                w.AfAreaBetweenFrames();
                check(w.sent.size() == 1 && w.sent[0] == DumpRequest(BuildPreviewAfPointRequest(window->x, window->y).Get()),
                    "the request is the same bytes as the one built for the window's position");
            }
        }
    }
    check(compared == 140 && outside == 56, "the sweep compared 140 positions and refused 56 outside ones");
    // The values of one click on each kind of picture, worked out by hand (the header 1280x852 with a 160x120 frame, JPEG 640x426). At twice the
    // size the display pixel (500, 300) of the picture is the JPEG pixel (250, 150), which is (501, 301) in the header's space; a single step on
    // the display pixel would have given (500, 300).
    const auto twice = PreviewAfPointFromDisplay(LiveAfRect{100, 200, 1280, 852}, 600, 500, 640, 426, RigHeader());
    check(twice && twice->x == 501 && twice->y == 301 && twice->width == 1280 && twice->height == 852, "twice the size: (501, 301)");
    const auto half = PreviewAfPointFromDisplay(LiveAfRect{12, 174, 320, 213}, 171, 280, 640, 426, RigHeader());
    check(half && half->x == 639 && half->y == 427 && half->width == 1280 && half->height == 852, "half the size: (639, 427)");
    const auto corner = PreviewAfPointFromDisplay(LiveAfRect{100, 200, 1280, 852}, 100, 200, 640, 426, RigHeader());
    check(corner && corner->x == 80 && corner->y == 60, "the corner is moved inside by half the frame");
    check(!PreviewAfPointFromDisplay(LiveAfRect{100, 200, 1280, 852}, 99, 200, 640, 426, RigHeader()) &&
        !PreviewAfPointFromDisplay(LiveAfRect{100, 200, 1280, 852}, 600, 500, 0, 426, RigHeader()), "outside the picture, or a JPEG with no size: no position");
}

} // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    MalformedFocusDrives();
    FocusAdmissionRequiresChecksAndOwningWorker();
    FocusBetweenFrames();
    AfAreaRequestAndAdmission();
    AfAreaAdmissionIsExact();
    AfAreaReservation();
    AfAreaFiveEnds();
    AfAreaAgreesWithTheDevelopmentFlow();
    AfAreaRedMarkAfterADrop();
    AfAreaPressOfAClick();
    AfAreaClickAndRectangle();
    AfAreaWindowAndProductAgree();
    AdmittedShapes();
    RefusedOperations();
    KindAndArguments();
    FullOpcodeSweep();
    TransferFlow();
    ReadLimit();
    BeginFailures();
    Confirmation();
    ExecuteReplies();
    Cleanup();
    std::cout << "wpd_product_live_gate_tests: " << (checks - failures) << "/" << checks << " checks passed\n";
    CoUninitialize();
    return failures == 0 ? 0 : 1;
}
