// Contracts of the product Live View send gate (ADR-0036 decision 2, item 1-a).
// In-process WPD value objects only: no device, no camera, no transport.
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include "a0/phase0/experimental/d810_preview.hpp"
#include <chrono>
#include <initializer_list>
#include <iostream>
#include <string>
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
WpdLiveViewExchange ReadReply() { return {S_OK, Reply()}; }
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
    gate.Observe(FinalReply(), now);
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
    gate.Observe(BeginReply(context), t0);
    check(gate.TransferOpen() && !gate.Closed(), "open: transfer open");
}
// A started gate closed by a begin that names no transfer, at `when`.
void CloseStarted(WpdProductLiveGate& gate, Time when) {
    StartUp(gate, when);
    check(gate.Admit(Frame().Get(), when), "close: begin admitted");
    gate.Observe(NoTransferReply(0), when);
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
        gate.Observe(FinalReply(), t0);
        StartUp(gate);
        check(!gate.Closed() && !gate.TransferOpen() && gate.Admitted() == 2 && gate.Rejected() == 0, "no transfer after start");
    }
    {   // After Stop nothing is admitted.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Stop().Get(), t0), "stop");
        check(!gate.Admit(Ready().Get(), t0), "one request in flight");
        gate.Observe(FinalReply(), t0);
        check(gate.Finished() && !gate.Closed(), "finished after stop");
        for (const auto& request : {Start(), Stop(), Ready(), Frame(), Property(0xd1a2), ReadOf(L"c1"), EndOf(L"c1")})
            check(!gate.Admit(request.Get(), t0), "nothing after Stop");
        gate.TransportFailed(t0);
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
    const auto on_list = [](bool started, Kind kind, DWORD opcode, const Args& args) {
        if (args.values.empty()) {
            if (kind == Kind::WithoutData) return opcode == 0x90c8 || (started ? opcode == 0x9202 : opcode == 0x9201);
            return kind == Kind::ToRead && started && opcode == 0x9203;
        }
        return kind == Kind::ToRead && opcode == 0x1015 && args.values.size() == 1 &&
            (args.values[0] == 0xd1a2 || args.values[0] == 0xd1a4 || args.values[0] == 0xd061);
    };
    const auto start_request = Start();
    const auto start_reply = FinalReply();
    for (const bool started : {false, true}) {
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
                    if (started) {
                        gate.Admit(start_request.Get(), t0);
                        gate.Observe(start_reply, t0);
                    }
                    const bool admitted = gate.Admit(request.Get(), t0);
                    ++total;
                    if (admitted) ++admitted_count;
                    if (admitted != on_list(started, kind, opcode, args)) ++mismatches;
                }
            }
        }
        check(total == 3 * shapes.size() * 65536, "sweep covers every operation number");
        check(mismatches == 0, "only the list passes (full operation number sweep)");
        // Fresh: 0x9201 and 0x90c8 without arguments, 0x1015 with each of the three codes.
        // Started: 0x9202, 0x90c8, 0x9203 without arguments, 0x1015 with each of the three codes.
        check(admitted_count == (started ? 3u : 2u) + 3u, "the number of admitted requests is the size of the list");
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
    gate.Observe(BeginReply(L"c1"), t0);
    check(gate.TransferOpen() && !gate.Closed(), "open after the begin reply");
    // Only this transfer's steps.
    check(gate.Admit(ReadOf(L"c1").Get(), t0), "read 1");
    gate.Observe(ReadReply(), t0);
    check(gate.Admit(ReadOf(L"c1", 64 * 1024).Get(), t0), "read of the chunk limit");
    gate.Observe(ReadReply(), t0);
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
    gate.Observe(ReadReply(), t0);
    check(gate.Admit(EndOf(L"c1").Get(), t0), "END of the open transfer");
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "READ_DATA after END was admitted");
    check(!gate.Admit(EndOf(L"c1").Get(), t0), "second END");
    check(!gate.Admit(Frame().Get(), t0), "nothing before the END reply");
    gate.Observe(FinalReply(), t0);
    check(!gate.TransferOpen() && !gate.Closed(), "idle after a clean END");
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "stale context after END");
    check(!gate.Admit(EndOf(L"c1").Get(), t0), "stale END");
    // A new transfer under a new context.
    check(gate.Admit(Property(0xd1a4).Get(), t0), "0x1015 begin");
    gate.Observe(BeginReply(L"c2"), t0);
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "old context while c2 is open");
    check(gate.Admit(ReadOf(L"c2").Get(), t0), "new context");
    gate.Observe(ReadReply(), t0);
    check(gate.Admit(EndOf(L"c2").Get(), t0), "END c2");
    gate.Observe(FinalReply(), t0);
    // Operations without a transfer reopen after their reply.
    check(gate.Admit(Ready().Get(), t0), "device ready");
    check(!gate.Admit(Stop().Get(), t0), "one request in flight");
    gate.Observe(FinalReply(), t0);
    check(gate.Admit(Stop().Get(), t0), "stop");
    gate.Observe(FinalReply(), t0);
    check(!gate.Closed() && !gate.TransferOpen() && gate.Finished(), "ends finished");
}

void ReadLimit() {
    WpdProductLiveGate gate;
    OpenTransfer(gate, L"c1");
    for (std::size_t i = 0; i < kProductLiveMaxReadsPerTransfer; ++i) {
        if (!gate.Admit(ReadOf(L"c1").Get(), t0)) { check(false, "a read below the limit was refused"); break; }
        gate.Observe(ReadReply(), t0);
    }
    check(!gate.Admit(ReadOf(L"c1").Get(), t0), "the read past the limit is refused");
    check(!gate.Closed() && gate.TransferOpen(), "the limit does not close the transfer");
    check(gate.Admit(EndOf(L"c1").Get(), t0), "END after the limit");
    gate.Observe(FinalReply(), t0);
    // The count starts again with the next transfer.
    check(gate.Admit(Frame().Get(), t0), "next frame");
    gate.Observe(BeginReply(L"c2"), t0);
    check(gate.Admit(ReadOf(L"c2").Get(), t0), "the count starts again");
}

void BeginFailures() {
    {   // The body refuses the begin with an MTP code: no transfer, the gate stays usable.
        WpdProductLiveGate gate;
        check(gate.Admit(Property(0xd1a2).Get(), t0), "property read");
        gate.Observe({S_OK, Reply(true, 0x2005)}, t0);
        check(!gate.Closed() && !gate.TransferOpen(), "MTP refusal of the begin: idle");
        check(!gate.Admit(ReadOf(L"c1").Get(), t0), "no transfer after a refused begin");
        check(gate.Admit(Property(0xd1a2).Get(), t0), "a property can be asked again");
    }
    // A begin that names no transfer closes the gate. Before Start, nothing is admitted after that.
    for (int variant = 0; variant < 4; ++variant) {
        WpdProductLiveGate gate;
        check(gate.Admit(Property(0xd1a2).Get(), t0), "begin");
        gate.Observe(NoTransferReply(variant), t0);
        check(gate.Closed(), "a begin reply that names no transfer closes the gate");
        for (const auto& request : {Start(), Stop(), Ready(), Frame(), Property(0xd1a2), ReadOf(L"c1"), EndOf(L"c1")})
            check(!gate.Admit(request.Get(), t0), "closed gate before Start admits nothing");
    }
    {   // An invalid size hint keeps the context, so that the transfer that exists can be ended once.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Frame().Get(), t0), "frame");
        gate.Observe(BeginReply(L"c1", 0), t0);
        check(gate.TransferOpen() && !gate.Closed(), "context kept");
        check(gate.Admit(EndOf(L"c1").Get(), t0), "END of the kept context");
        gate.Observe(FinalReply(), t0);
        check(!gate.Closed(), "clean END after an invalid size");
    }
    {   // A reply with no admitted request pending changes nothing.
        WpdProductLiveGate gate;
        gate.Observe(BeginReply(L"c1"), t0);
        check(!gate.TransferOpen() && !gate.Closed(), "a stray reply opens nothing");
        check(!gate.Admit(ReadOf(L"c1").Get(), t0), "a stray reply gives no context");
    }
}

// After the gate closed with Start sent and Stop not: one DeviceReady and one Stop inside the window, and
// the END of an open transfer. Nothing else.
void Cleanup() {
    for (int variant = 0; variant < 4; ++variant) {   // closed by a begin that names no transfer
        WpdProductLiveGate gate;
        StartUp(gate, After(std::chrono::milliseconds(0)));
        check(gate.Admit(Frame().Get(), After(std::chrono::milliseconds(5))), "frame");
        gate.Observe(NoTransferReply(variant), After(std::chrono::milliseconds(10)));
        check(gate.Closed() && !gate.Finished(), "closed");
        const auto at = After(std::chrono::milliseconds(1000));
        for (const auto& request : {Start(), Frame(), Property(0xd1a2), Property(0xd061), ReadOf(L"c1"), EndOf(L"c1"),
                 Exec(Kind::WithoutData, 0x90c1, {}), Exec(Kind::WithoutData, 0x9204, {1, 10}), Exec(Kind::ToWrite, 0x9202, {})})
            check(!gate.Admit(request.Get(), at), "closed: only cleanup is admitted");
        check(gate.Admit(Ready().Get(), at), "closed: one DeviceReady");
        gate.Observe(FinalReply(), at);
        check(!gate.Admit(Ready().Get(), at), "closed: no second DeviceReady");
        check(gate.Admit(Stop().Get(), at), "closed: one Stop");
        gate.Observe(CommandFailedReply(), at);
        check(gate.Finished(), "finished after the cleanup Stop");
        for (const auto& request : {Start(), Stop(), Ready(), Frame(), Property(0xd1a2), ReadOf(L"c1"), EndOf(L"c1")})
            check(!gate.Admit(request.Get(), at), "nothing after the cleanup Stop, whatever its reply was");
    }
    {   // Stop without a DeviceReady first.
        WpdProductLiveGate gate;
        CloseStarted(gate, t0);
        check(gate.Admit(Stop().Get(), After(std::chrono::milliseconds(1))), "Stop alone");
        check(!gate.Admit(Ready().Get(), After(std::chrono::milliseconds(2))), "no DeviceReady after Stop");
    }
    {   // The window: from the moment the gate closed, ten seconds.
        WpdProductLiveGate gate;
        CloseStarted(gate, After(std::chrono::milliseconds(100)));
        const auto edge = After(std::chrono::milliseconds(100)) + kProductLiveCleanupWindow;
        check(!gate.Admit(Stop().Get(), edge + std::chrono::milliseconds(1)), "Stop after the window");
        check(!gate.Admit(Ready().Get(), edge + std::chrono::milliseconds(1)), "DeviceReady after the window");
        check(!gate.Admit(Stop().Get(), t0), "a time before the gate closed");
        check(gate.Admit(Ready().Get(), edge), "DeviceReady at the end of the window");
        check(gate.Admit(Stop().Get(), edge), "Stop at the end of the window");
    }
    {   // The transport threw at Start: the Live View may be on, so one Stop is admitted.
        WpdProductLiveGate gate;
        check(gate.Admit(Start().Get(), t0), "start");
        gate.TransportFailed(t0);
        check(gate.Closed(), "closed after a throw at Start");
        check(!gate.Admit(Start().Get(), t0) && !gate.Admit(Frame().Get(), t0), "no new Start and no frame");
        check(gate.Admit(Stop().Get(), After(std::chrono::seconds(5))), "cleanup Stop after a throw at Start");
        check(!gate.Admit(Stop().Get(), After(std::chrono::seconds(5))), "no second Stop");
    }
    {   // The transport threw at Stop: no resend.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Stop().Get(), t0), "stop");
        gate.TransportFailed(t0);
        check(gate.Closed() && gate.Finished(), "closed and finished");
        check(!gate.Admit(Stop().Get(), t0) && !gate.Admit(Ready().Get(), t0), "Stop is not resent after a throw");
    }
    {   // The transport threw at a frame begin.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Frame().Get(), t0), "frame");
        gate.TransportFailed(t0);
        check(gate.Closed(), "closed after a throw at the begin");
        check(!gate.Admit(EndOf(L"c1").Get(), t0) && !gate.Admit(ReadOf(L"c1").Get(), t0), "no transfer to end");
        check(gate.Admit(Stop().Get(), t0), "cleanup Stop");
    }
    {   // Not started: a throw leaves nothing to clean up.
        WpdProductLiveGate gate;
        check(gate.Admit(Ready().Get(), t0), "ready");
        gate.TransportFailed(t0);
        check(gate.Closed(), "closed");
        check(!gate.Admit(Stop().Get(), t0) && !gate.Admit(Ready().Get(), t0) && !gate.Admit(Start().Get(), t0), "nothing without a Start");
    }
    {   // The transport threw at a READ_DATA: no more reads, one END, then the cleanup window starts at the END reply.
        WpdProductLiveGate gate;
        OpenTransfer(gate, L"c1");
        check(gate.Admit(ReadOf(L"c1").Get(), t0), "read");
        gate.TransportFailed(t0);
        check(!gate.Closed() && gate.TransferOpen(), "the open transfer stays endable");
        check(!gate.Admit(ReadOf(L"c1").Get(), t0), "no read after a throw");
        check(!gate.Admit(Frame().Get(), t0) && !gate.Admit(Stop().Get(), t0) && !gate.Admit(Ready().Get(), t0),
            "nothing but the END while the transfer is open");
        const auto end_at = After(std::chrono::seconds(30));
        check(gate.Admit(EndOf(L"c1").Get(), end_at), "END once");
        check(!gate.Admit(EndOf(L"c1").Get(), end_at), "END only once");
        gate.Observe(FinalReply(), end_at);
        check(gate.Closed(), "closed after the END of a failed transfer");
        check(!gate.Admit(Stop().Get(), end_at + kProductLiveCleanupWindow + std::chrono::milliseconds(1)), "the window starts at the END reply");
        check(gate.Admit(Stop().Get(), end_at + std::chrono::seconds(9)), "Stop inside that window");
    }
    {   // The transport threw at the END.
        WpdProductLiveGate gate;
        OpenTransfer(gate, L"c1");
        check(gate.Admit(EndOf(L"c1").Get(), t0), "END");
        gate.TransportFailed(t0);
        check(gate.Closed(), "closed after a throw at END");
        check(!gate.Admit(EndOf(L"c1").Get(), t0), "no second END");
        check(gate.Admit(Stop().Get(), t0), "cleanup Stop");
    }
    for (int variant = 0; variant < 4; ++variant) {   // END that did not confirm
        WpdProductLiveGate gate;
        OpenTransfer(gate, L"c1");
        check(gate.Admit(EndOf(L"c1").Get(), t0), "END");
        gate.Observe(UnconfirmedEndReply(variant), t0);
        check(gate.Closed(), "an END that did not confirm closes the gate");
        check(!gate.Admit(Frame().Get(), t0) && !gate.Admit(EndOf(L"c1").Get(), t0) && !gate.Admit(ReadOf(L"c1").Get(), t0),
            "closed after an unconfirmed END");
        check(gate.Admit(Stop().Get(), t0), "cleanup Stop after an unconfirmed END");
    }
    {   // A reply to a READ_DATA that fails does not change the state; the END still goes.
        WpdProductLiveGate gate;
        OpenTransfer(gate, L"c1");
        check(gate.Admit(ReadOf(L"c1").Get(), t0), "read");
        gate.Observe(CommandFailedReply(), t0);
        check(gate.TransferOpen() && !gate.Closed(), "still open");
        check(gate.Admit(EndOf(L"c1").Get(), t0), "END");
        gate.Observe(FinalReply(), t0);
        check(!gate.Closed() && !gate.TransferOpen(), "clean");
    }
    {   // After a normal Stop, a late failure opens nothing.
        WpdProductLiveGate gate;
        StartUp(gate);
        check(gate.Admit(Stop().Get(), t0), "stop");
        gate.Observe(FinalReply(), t0);
        gate.TransportFailed(t0);
        check(!gate.Admit(Stop().Get(), t0) && !gate.Admit(Ready().Get(), t0), "still nothing");
    }
}
} // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    AdmittedShapes();
    RefusedOperations();
    KindAndArguments();
    FullOpcodeSweep();
    TransferFlow();
    ReadLimit();
    BeginFailures();
    Cleanup();
    std::cout << "wpd_product_live_gate_tests: " << (checks - failures) << "/" << checks << " checks passed\n";
    CoUninitialize();
    return failures == 0 ? 0 : 1;
}
