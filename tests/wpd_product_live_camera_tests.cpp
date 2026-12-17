// Contracts of the camera of the product camera agent (ProductLiveCamera) and of what the common core gives it.
// The body is a fake IPortableDevice that implements SendCommand only: no device is opened, no camera is used, and the test is not linked
// into any product or agent binary. The fake answers in the shapes of the bodies' replies (see wpd_product_live_gate_tests.cpp).
//
// Fixed here: the send order (the I/O lock is held while the body is called, only an admitted request is sent, the reply reaches the gate,
// an exception reaches the gate), a request from another thread is not sent, a request that the gate refuses is not sent, the confirmation
// after Stop asks DeviceReady one request at a time, and the cleanup Stop after a failure is sent once.
#include "a0/phase0/phase0.hpp"
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/wpd_transport.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;
// The core keeps functions that this test does not call (it opens no device).
#pragma warning(disable : 4505)
namespace {
std::mutex log_mutex;
std::vector<std::string> log_lines;
void Log(const std::string& value) {
    std::lock_guard lock(log_mutex);
    log_lines.push_back(value);
}
#include "a0/phase0/experimental/wpd_live_camera_core.hpp"
#include "a0/phase0/experimental/wpd_product_live_camera.hpp"

int failures = 0, checks = 0;
void check(bool value, const char* what = "") {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED check " << checks << " " << what << "\n";
    }
}

enum class Kind { WithoutData, ToRead, ToWrite };
WpdValues Exec(Kind kind, DWORD opcode, std::initializer_list<DWORD> arguments) {
    auto request = BuildWpdLiveViewOperation(kind == Kind::ToRead ? WpdLiveViewOperation::Frame : WpdLiveViewOperation::Start);
    if (kind == Kind::ToWrite)
        request->SetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_WRITE.pid);
    request->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, opcode);
    ComPtr<IPortableDevicePropVariantCollection> parameters;
    request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters);
    for (const auto argument : arguments) {
        PROPVARIANT value{};
        value.vt = VT_UI4;
        value.ulVal = argument;
        parameters->Add(&value);
    }
    return request;
}
WpdValues ReqStart() { return Exec(Kind::WithoutData, 0x9201, {}); }
WpdValues ReqStop() { return Exec(Kind::WithoutData, 0x9202, {}); }
WpdValues ReqReady() { return Exec(Kind::WithoutData, 0x90c8, {}); }
WpdValues ReqFrame() { return Exec(Kind::ToRead, 0x9203, {}); }
WpdValues ReqProperty(DWORD code) { return Exec(Kind::ToRead, 0x1015, {code}); }
WpdValues ReqRead(const wchar_t* context) { return BuildWpdLiveViewRead(context, 16); }
WpdValues ReqEnd(const wchar_t* context) { return BuildWpdLiveViewEndTransfer(context); }

WpdValues ResultValues(bool final_reply = false, DWORD mtp = 0x2001) {
    WpdValues result;
    CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&result));
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, S_OK);
    if (final_reply) result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, mtp);
    return result;
}
WpdLiveViewExchange FinalReply(DWORD mtp = 0x2001) { return {S_OK, ResultValues(true, mtp)}; }
WpdLiveViewExchange BeginReply(const wchar_t* context) {
    auto result = ResultValues();
    result->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, context);
    result->SetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, 8);
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64);
    return {S_OK, result};
}
WpdLiveViewExchange ReadReply() {
    static unsigned char bytes[16]{};
    auto result = ResultValues();
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ, 4);
    result->SetBufferValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, bytes, 4);
    return {S_OK, result};
}
// A reply that does not say whether the request was done (the command itself failed).
WpdLiveViewExchange CommandFailedReply() {
    auto result = ResultValues();
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, E_FAIL);
    return {S_OK, result};
}

// What a request is, in a word.
std::string Describe(IPortableDeviceValues* request) {
    const auto shape = ClassifyProductLiveRequest(request);
    if (!shape) return "other";
    switch (shape->operation) {
    case ProductLiveOperation::DeviceReady: return "ready";
    case ProductLiveOperation::Start: return "start";
    case ProductLiveOperation::Stop: return "stop";
    case ProductLiveOperation::Frame: return "frame";
    case ProductLiveOperation::ReadProperty: return "property";
    case ProductLiveOperation::ReadData: return "read";
    case ProductLiveOperation::EndTransfer: return "end";
    }
    return "other";
}
WpdLiveViewExchange DefaultReply(const std::string& what) {
    if (what == "frame" || what == "property") return BeginReply(L"ctx1");
    if (what == "read") return ReadReply();
    return FinalReply();
}

// A body that has SendCommand only. Every other method answers E_NOTIMPL, so a camera that used any of them would show.
class FakeDevice final : public IPortableDevice {
public:
    std::vector<std::string> sent;
    std::function<WpdLiveViewExchange(const std::string&)> handler;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IPortableDevice)) {
            *out = static_cast<IPortableDevice*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references_;
        if (left == 0) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE Open(LPCWSTR, IPortableDeviceValues*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SendCommand(const DWORD, IPortableDeviceValues* request, IPortableDeviceValues** results) override {
        const auto what = Describe(request);
        sent.push_back(what);
        const auto reply = handler ? handler(what) : DefaultReply(what);
        if (results) {
            *results = reply.results.Get();
            if (*results) (*results)->AddRef();
        }
        return reply.status;
    }
    HRESULT STDMETHODCALLTYPE Content(IPortableDeviceContent**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Capabilities(IPortableDeviceCapabilities**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Cancel() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Close() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Advise(const DWORD, IPortableDeviceEventCallback*, IPortableDeviceValues*, LPWSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Unadvise(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPnPDeviceID(LPWSTR*) override { return E_NOTIMPL; }
private:
    std::atomic<ULONG> references_{1};
};

// One camera of a pair of one, with the shared flags it reads and a fake body that it has open.
struct Rig {
    std::atomic<bool> stop_flag{}, end_observed{};
    std::atomic<unsigned> ready{};
    std::mutex io;
    PreviewShutdownStages stages;
    LivePairShared shared{stop_flag, end_observed, ready, 1, io, stages};
    ProductLiveCamera camera{shared, "CAM-A", L"fake-body"};
    FakeDevice* fake{};
    ComPtr<IPortableDevice> keep;
    Rig() {
        fake = new FakeDevice;
        keep.Attach(fake);
        camera.device = keep;
        camera.opened = true;
    }
    int Count(const char* what) const { return static_cast<int>(std::count(fake->sent.begin(), fake->sent.end(), what)); }
    // True when the request was sent and answered.
    bool Sends(const WpdValues& request) {
        try {
            camera.Send(request.Get());
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }
    // True when Send threw and the body saw nothing.
    bool Refuses(const WpdValues& request) {
        const auto before = fake->sent.size();
        const bool threw = !Sends(request);
        return threw && fake->sent.size() == before;
    }
};
int LogCount(const char* needle) {
    std::lock_guard lock(log_mutex);
    int count = 0;
    for (const auto& line : log_lines) if (line.find(needle) != std::string::npos) ++count;
    return count;
}

void TypeShape() {
    static_assert(std::is_final_v<ProductLiveCamera>, "the product camera is final");
    static_assert(std::is_base_of_v<LiveCameraCore<ProductLiveCamera>, ProductLiveCamera>);
    static_assert(!std::is_copy_constructible_v<ProductLiveCamera> && !std::is_move_constructible_v<ProductLiveCamera>);
    check(true, "type shape is fixed at compile time");
}

// The lock, the admission, the send and the reply, in this order, for every kind of request.
void SendOrder() {
    {
        std::lock_guard lock(log_mutex);
        log_lines.clear();
    }
    Rig r;
    int calls = 0;
    bool every_call_held_the_lock = true, every_call_was_busy = true;
    r.fake->handler = [&](const std::string& what) {
        ++calls;
        // Another thread cannot take the I/O lock while the body is being called.
        bool lock_was_free = false;
        std::thread probe([&] {
            lock_was_free = r.io.try_lock();
            if (lock_was_free) r.io.unlock();
        });
        probe.join();
        every_call_held_the_lock = every_call_held_the_lock && !lock_was_free;
        every_call_was_busy = every_call_was_busy && r.camera.busy;
        return DefaultReply(what);
    };
    check(r.Sends(ReqReady()), "ready is sent");
    check(r.Sends(ReqStart()), "start is sent");
    check(!r.camera.busy && !r.camera.frame_dispatched, "idle after a reply, no frame yet");
    check(LogCount("transport_control_dispatch_begin=1 opcode=0x9201") == 1, "start dispatch is logged once");
    check(r.Sends(ReqFrame()), "frame is sent");
    check(r.camera.frame_dispatched, "frame dispatch is recorded");
    check(calls == 3 && every_call_held_the_lock, "the I/O lock is held while the body is called");
    check(every_call_was_busy && !r.camera.busy, "busy is set while the body is called and cleared after");
    // The reply reached the gate: the transfer that the begin reply opened can be read and ended, and no other can.
    check(r.Refuses(ReqRead(L"other")) && r.Refuses(ReqEnd(L"other")), "a context that the body did not return is refused");
    check(r.Refuses(ReqFrame()) && r.Refuses(ReqProperty(0xd1a2)), "while a transfer is open nothing else is sent");
    check(r.Sends(ReqRead(L"ctx1")) && r.Sends(ReqRead(L"ctx1")), "reads of the open transfer are sent");
    check(r.Sends(ReqEnd(L"ctx1")), "the end of the open transfer is sent");
    check(r.Refuses(ReqRead(L"ctx1")), "no read after the end");
    check(r.Sends(ReqProperty(0xd1a2)) && r.Sends(ReqRead(L"ctx1")) && r.Sends(ReqEnd(L"ctx1")), "a listed property read is a transfer of its own");
    check(r.Sends(ReqStop()) && LogCount("transport_control_dispatch_begin=1 opcode=0x9202") == 1, "stop is sent and logged once");
    check(r.Count("start") == 1 && r.Count("stop") == 1, "start and stop reached the body once each");
}

// The send throws: the gate is told, so only the cleanup remains, and the busy mark does not stay set.
void TransportException() {
    {   // A frame request whose send threw.
        Rig r;
        check(r.Sends(ReqStart()), "start");
        r.fake->handler = [](const std::string& what) -> WpdLiveViewExchange {
            if (what == "frame") throw std::runtime_error("injected transport failure");
            return DefaultReply(what);
        };
        bool threw = false;
        try { r.camera.Send(ReqFrame().Get()); } catch (const std::runtime_error&) { threw = true; }
        check(threw, "the exception of the transport reaches the caller");
        check(!r.camera.busy, "busy is cleared after an exception");
        check(r.Refuses(ReqFrame()) && r.Refuses(ReqStart()) && r.Refuses(ReqProperty(0xd1a2)), "after the exception nothing but cleanup is sent");
        check(r.Sends(ReqReady()), "cleanup: DeviceReady");
        check(r.Sends(ReqStop()), "cleanup: Stop once");
        check(r.Refuses(ReqStop()), "cleanup: no second Stop");
        check(r.Sends(ReqReady()), "after the cleanup Stop only DeviceReady remains");
        check(r.Refuses(ReqFrame()) && r.Refuses(ReqStart()), "no Start and no frame after the cleanup Stop");
        check(r.Count("stop") == 1, "one Stop reached the body");
    }
    {   // The Start itself threw: whether it was done is not known, so the cleanup Stop is still sent once.
        Rig r;
        r.fake->handler = [](const std::string& what) -> WpdLiveViewExchange {
            if (what == "start") throw std::runtime_error("injected transport failure");
            return DefaultReply(what);
        };
        check(!r.Sends(ReqStart()), "the Start threw");
        check(r.Refuses(ReqStart()) && r.Refuses(ReqFrame()), "no second Start and no frame");
        check(r.Sends(ReqReady()) && r.Sends(ReqStop()) && r.Refuses(ReqStop()), "cleanup after an unknown Start: DeviceReady and one Stop");
        check(r.Count("start") == 1 && r.Count("stop") == 1, "Start and Stop reached the body once each");
    }
    {   // The Stop itself threw: it is not repeated and nothing follows it.
        Rig r;
        check(r.Sends(ReqStart()), "start");
        r.fake->handler = [](const std::string& what) -> WpdLiveViewExchange {
            if (what == "stop") throw std::runtime_error("injected transport failure");
            return DefaultReply(what);
        };
        check(!r.Sends(ReqStop()), "the Stop threw");
        check(r.Refuses(ReqStop()) && r.Refuses(ReqReady()) && r.Refuses(ReqFrame()), "nothing is sent after a Stop that threw");
        check(r.Count("stop") == 1, "the Stop was not repeated");
    }
    {   // The body is not there: the call returns a failure instead of throwing.
        Rig r;
        r.fake->handler = [](const std::string& what) -> WpdLiveViewExchange {
            if (what == "ready") return {HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED), nullptr};
            return DefaultReply(what);
        };
        check(r.Sends(ReqReady()), "a failed call returns its reply");
        check(r.Refuses(ReqStart()) && r.Refuses(ReqFrame()), "a reply that does not say whether it was done closes the gate");
    }
}

// Only the thread of the camera's worker sends. The first sender is the worker.
void OtherThread() {
    Rig r;
    check(r.Sends(ReqReady()), "the first sender is the worker");
    const auto sent_before = r.fake->sent.size();
    bool threw = false, sent_by_other = false;
    std::thread other([&] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        try {
            r.camera.Send(ReqStart().Get());
            sent_by_other = true;
        } catch (const std::runtime_error&) {
            threw = true;
        }
        CoUninitialize();
    });
    other.join();
    check(threw && !sent_by_other, "a request from another thread throws");
    check(r.fake->sent.size() == sent_before, "a request from another thread is not sent");
    check(r.Sends(ReqStart()), "the gate was not touched by the other thread: Start is still admitted");
    // The other way round: the first sender stays the worker even when it is not the creating thread.
    Rig s;
    bool first_ok = false;
    std::thread first([&] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        first_ok = s.Sends(ReqReady());
        CoUninitialize();
    });
    first.join();
    check(first_ok, "the first sender is the worker, whichever thread it is");
    check(s.Refuses(ReqReady()), "the creating thread is refused once the worker is known");
}

// What the camera checks before the gate, and what the gate refuses after it.
void Refusals() {
    {   // Not an admitted shape: never sent, whatever the state.
        Rig r;
        check(r.Sends(ReqStart()), "start");
        check(r.Refuses(Exec(Kind::WithoutData, 0x90c0, {})), "0x90c0 (capture)");
        check(r.Refuses(Exec(Kind::WithoutData, 0x9205, {})), "0x9205 (AF frame)");
        check(r.Refuses(Exec(Kind::WithoutData, 0x9204, {1, 10})), "0x9204 (focus drive)");
        check(r.Refuses(Exec(Kind::WithoutData, 0x90c1, {})), "0x90c1 (AF)");
        check(r.Refuses(Exec(Kind::ToWrite, 0x1016, {0xd1a2})), "0x1016 (property write)");
        check(r.Refuses(Exec(Kind::ToRead, 0x1015, {0xd10b})), "0x1015 of a property that is not listed");
        check(r.Refuses(Exec(Kind::ToRead, 0x1015, {})), "0x1015 without its argument");
        check(r.Refuses(Exec(Kind::WithoutData, 0x00019201, {})), "an opcode that only ends like Start");
        check(!r.Sends(WpdValues{}), "no request at all");
        check(r.Sends(ReqFrame()), "an admitted request is still sent after the refusals");
    }
    {   // A request of an admitted shape that the order of the session refuses.
        Rig r;
        check(r.Refuses(ReqFrame()) && r.Refuses(ReqStop()), "frame and Stop before Start");
        check(!r.camera.admission_cancelled, "a refusal without a stop request does not cancel the admission");
        check(r.Sends(ReqStart()) && r.Refuses(ReqStart()), "a second Start");
        check(r.Refuses(ReqRead(L"ctx1")) && r.Refuses(ReqEnd(L"ctx1")), "read and end without an open transfer");
        check(r.Count("start") == 1 && r.Count("frame") == 0 && r.Count("stop") == 0, "none of them reached the body");
    }
    {   // A session that is not open.
        Rig r;
        r.camera.opened = false;
        check(r.Refuses(ReqReady()), "not opened");
        r.camera.opened = true;
        r.camera.closed = true;
        check(r.Refuses(ReqReady()) && r.Refuses(ReqStop()) && r.Refuses(ReqEnd(L"ctx1")), "closed: nothing, cleanup included");
        r.camera.closed = false;
        r.camera.device.Reset();
        check(r.Refuses(ReqReady()), "no body");
        r.camera.device = r.keep;
        check(r.Sends(ReqReady()), "the same camera sends again once the session is open");
    }
    {   // A stop request: no new Start or frame; the transfer in flight and the cleanup go on.
        Rig r;
        check(r.Sends(ReqStart()), "start");
        r.stop_flag = true;
        check(r.Refuses(ReqFrame()), "frame after a stop request");
        check(r.camera.admission_cancelled, "a refusal during a stop request cancels the admission");
        check(r.Sends(ReqReady()) && r.Sends(ReqProperty(0xd1a2)) && r.Sends(ReqRead(L"ctx1")) && r.Sends(ReqEnd(L"ctx1")),
            "DeviceReady, a property read and its transfer go on");
        check(r.Sends(ReqStop()), "Stop goes on");
        Rig s;
        s.stop_flag = true;
        check(s.Refuses(ReqStart()), "Start after a stop request");
        check(s.Count("start") == 0, "not sent");
    }
    {   // A deadline that has passed: only the end of a transfer and Stop are still sent.
        Rig r;
        check(r.Sends(ReqStart()) && r.Sends(ReqFrame()), "start and begin");
        r.camera.send_deadline = Clock::now() - std::chrono::seconds(1);
        check(r.Refuses(ReqReady()) && r.Refuses(ReqProperty(0xd1a2)) && r.Refuses(ReqRead(L"ctx1")), "DeviceReady, a property read and a read after the deadline");
        check(r.Sends(ReqEnd(L"ctx1")), "the end of the open transfer after the deadline");
        check(r.Sends(ReqStop()), "Stop after the deadline");
        check(r.Refuses(ReqReady()), "DeviceReady after the deadline, even after Stop");
    }
}

// The way the core stops a camera, with the replies of a body that is well: DeviceReady, Stop, and the confirmation.
void StopThroughTheCore() {
    Rig r;
    r.camera.Control(WpdLiveViewOperation::Start);
    check((r.fake->sent == std::vector<std::string>{"ready", "start", "ready"}), "Start: ready, start, ready");
    r.fake->sent.clear();
    r.camera.Control(WpdLiveViewOperation::Stop);
    check((r.fake->sent == std::vector<std::string>{"ready", "stop", "ready"}), "Stop: ready, stop, then the confirmation");
    // After Stop only DeviceReady, one request at a time.
    check(r.Sends(ReqReady()) && r.Sends(ReqReady()), "the confirmation may ask DeviceReady again");
    check(r.Refuses(ReqStart()) && r.Refuses(ReqStop()) && r.Refuses(ReqFrame()) && r.Refuses(ReqProperty(0xd1a2)), "nothing but DeviceReady after Stop");
    check(r.Refuses(ReqRead(L"ctx1")) && r.Refuses(ReqEnd(L"ctx1")), "no transfer step after Stop");
    // A confirmation that fails closes everything.
    r.fake->handler = [](const std::string&) -> WpdLiveViewExchange { throw std::runtime_error("injected transport failure"); };
    check(!r.Sends(ReqReady()), "the confirmation threw");
    r.fake->handler = nullptr;
    check(r.Refuses(ReqReady()) && r.Refuses(ReqStop()) && r.Refuses(ReqFrame()), "nothing after a confirmation that threw");
    check(r.Count("stop") == 1, "one Stop in all");
}

// The cleanup Stop: after the gate closed, the core's Stop reaches the body once, and a second one does not.
void CleanupStopOnce() {
    Rig r;
    r.camera.Control(WpdLiveViewOperation::Start);
    r.fake->handler = [](const std::string& what) -> WpdLiveViewExchange {
        if (what == "frame") return CommandFailedReply();   // a begin that names no transfer: the gate closes
        return DefaultReply(what);
    };
    check(r.Sends(ReqFrame()), "the failed begin returns its reply");
    check(r.Refuses(ReqFrame()) && r.Refuses(ReqProperty(0xd1a2)) && r.Refuses(ReqStart()), "closed: no frame, no property read, no Start");
    r.fake->sent.clear();
    r.camera.Control(WpdLiveViewOperation::Stop);
    check((r.fake->sent == std::vector<std::string>{"ready", "stop", "ready"}), "the cleanup Stop is ready, stop, ready");
    bool second_threw = false;
    try { r.camera.Control(WpdLiveViewOperation::Stop); } catch (const std::exception&) { second_threw = true; }
    check(second_threw, "a second Stop through the core throws");
    check(r.Count("stop") == 1, "the Stop reached the body once");
    check(r.Refuses(ReqStart()) && r.Refuses(ReqFrame()) && r.Refuses(ReqProperty(0xd1a2)), "still no Start, frame or property read");
}

// A new camera (a new session) has a new gate.
void NewSessionNewGate() {
    Rig first;
    check(first.Sends(ReqStart()) && first.Sends(ReqStop()), "first session: start, stop");
    check(first.Refuses(ReqStart()), "first session: no second Start");
    Rig second;
    check(second.Sends(ReqStart()), "second session: Start is admitted again");
}

void IdentityMapLocation() {
    const auto path = AgentIdentityMapPath();
    check(path.is_absolute() && path.filename() == L"camera-map-wpd.json" && path.parent_path().filename() == L"phase0" &&
        path.parent_path().parent_path().filename() == L"A0CameraStitcher", "the map is <known folder>\\A0CameraStitcher\\phase0\\camera-map-wpd.json");
    // The environment does not move it.
    wchar_t* saved = nullptr;
    size_t length = 0;
    _wdupenv_s(&saved, &length, L"LOCALAPPDATA");
    _wputenv_s(L"LOCALAPPDATA", L"Z:\\not-the-known-folder");
    const auto with_other_environment = AgentIdentityMapPath();
    if (saved) {
        _wputenv_s(L"LOCALAPPDATA", saved);
        free(saved);
    }
    check(with_other_environment == path, "the environment variable does not move the map");
    Rig r;
    check(r.camera.IdentityMapPath() == path, "the camera gives AgentIdentityMapPath");
    check(!r.camera.RunCleanupOnly(), "the product camera never runs the cleanup-only path");
}

// The camera keeps the JPEG bytes that the decoder was given, with the frame number, and hands them on only as a copy.
void KeepsDecodedJpeg() {
    Rig r;
    check(!r.camera.LatestJpeg().has_value(), "no frame, no JPEG");
    std::vector<unsigned char> payload(384, 0x11);
    const std::vector<unsigned char> jpeg{0xff, 0xd8, 0x01, 0x02, 0x03, 0xff, 0xd9};
    payload.insert(payload.end(), jpeg.begin(), jpeg.end());
    Pixels pixels;
    pixels.width = 16;
    pixels.height = 12;
    // The worker's order: the decode, OnFrame, the count (under the lock), OnFrameStored.
    r.camera.OnFrame(payload, pixels);
    check(!r.camera.LatestJpeg().has_value(), "the kept bytes are not published before the frame is counted");
    {
        std::lock_guard lock(r.camera.mutex);
        ++r.camera.frames;
    }
    r.camera.OnFrameStored(std::nullopt);
    auto first = r.camera.LatestJpeg();
    check(first && first->bytes == jpeg, "the bytes are the part of the payload after the 384-byte prefix");
    check(first && first->number == 1 && first->width == 16 && first->height == 12, "number and size come with the bytes");
    first->bytes.assign(3, 0);
    auto again = r.camera.LatestJpeg();
    check(again && again->bytes == jpeg, "the caller gets a copy");
    // A second frame replaces the first and carries its own number.
    std::vector<unsigned char> second_payload(384, 0x22);
    const std::vector<unsigned char> second_jpeg{0xff, 0xd8, 0x09, 0xff, 0xd9};
    second_payload.insert(second_payload.end(), second_jpeg.begin(), second_jpeg.end());
    r.camera.OnFrame(second_payload, pixels);
    check(r.camera.LatestJpeg()->bytes == jpeg, "until the next frame is counted the older frame stays");
    {
        std::lock_guard lock(r.camera.mutex);
        ++r.camera.frames;
    }
    r.camera.OnFrameStored(std::nullopt);
    const auto second = r.camera.LatestJpeg();
    check(second && second->bytes == second_jpeg && second->number == 2, "the newest frame and its number");
    // A payload that is not a D810 preview is not kept (the core would not have decoded it either).
    bool threw = false;
    try { r.camera.OnFrame(std::vector<unsigned char>(100, 0), pixels); } catch (const std::runtime_error&) { threw = true; }
    check(threw, "a payload without the JPEG envelope is not kept");
}

void MatchBodies() {
    const std::vector<std::pair<std::string, std::string>> map{{"CAM-A", "id-a"}, {"CAM-B", "id-b"}};
    const std::vector<FoundCamera> both{{L"dev-1", "id-b"}, {L"dev-2", "id-a"}};
    const auto matched = MatchRegisteredCameras(map, both);
    check(matched.size() == 2 && matched[0].alias == "CAM-A" && matched[0].id == L"dev-2" && matched[1].alias == "CAM-B" && matched[1].id == L"dev-1",
        "every alias gets its own body, in map order");
    const auto single = MatchRegisteredCameras({{"CAM-A", "id-a"}}, {{L"dev-2", "id-a"}});
    check(single.size() == 1 && single[0].alias == "CAM-A", "one registered body is enough: the pair is not fixed at two");
    const auto refuses = [](const std::vector<std::pair<std::string, std::string>>& registered, const std::vector<FoundCamera>& found) {
        try { MatchRegisteredCameras(registered, found); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    check(refuses({}, both), "no registered alias");
    check(refuses(map, {{L"dev-2", "id-a"}}), "a registered alias without a body");
    check(refuses(map, {{L"dev-1", "id-b"}, {L"dev-2", "id-a"}, {L"dev-3", "id-c"}}), "a body that no alias names");
    check(refuses(map, {{L"dev-1", "id-b"}, {L"dev-2", "id-a"}, {L"dev-3", "id-a"}}), "two bodies with one identity");
    check(refuses({{"CAM-A", "id-a"}, {"CAM-B", "id-a"}}, {{L"dev-2", "id-a"}}), "two aliases with one identity");
    check(refuses({{"CAM-A", ""}}, {{L"dev-2", ""}}), "an empty identity");
    check(refuses(map, {}), "no body at all");
}

// The pairing of a Live that goes on with the bodies that are found (#460, #462): a registered body that is not on the bus is left out, and
// so is a D810 that no alias names; the other refusals of the strict pairing stay, each with its fixed word. The strict pairing is not
// changed (MatchBodies above).
void MatchBodiesPresent() {
    const std::vector<std::pair<std::string, std::string>> map{{"CAM-A", "id-a"}, {"CAM-B", "id-b"}};
    const auto both = MatchRegisteredCamerasPresent(map, {{L"dev-1", "id-b"}, {L"dev-2", "id-a"}});
    check(both.size() == 2 && both[0].alias == "CAM-A" && both[0].id == L"dev-2" && both[1].alias == "CAM-B" && both[1].id == L"dev-1",
        "both bodies: the same answer as the strict pairing, in map order");
    const auto strict = MatchRegisteredCameras(map, {{L"dev-1", "id-b"}, {L"dev-2", "id-a"}});
    check(strict.size() == both.size() && strict[0].alias == both[0].alias && strict[0].id == both[0].id && strict[1].alias == both[1].alias &&
              strict[1].id == both[1].id, "with both bodies there the two functions agree");
    const auto only_a = MatchRegisteredCamerasPresent(map, {{L"dev-2", "id-a"}});
    check(only_a.size() == 1 && only_a[0].alias == "CAM-A" && only_a[0].id == L"dev-2", "only the first body: its alias and id");
    const auto only_b = MatchRegisteredCamerasPresent(map, {{L"dev-1", "id-b"}});
    check(only_b.size() == 1 && only_b[0].alias == "CAM-B" && only_b[0].id == L"dev-1", "only the second body: its alias and id");
    const auto one_registered = MatchRegisteredCamerasPresent({{"CAM-A", "id-a"}}, {{L"dev-2", "id-a"}});
    check(one_registered.size() == 1 && one_registered[0].alias == "CAM-A", "one registered body with its body");
    const auto refuses = [](const std::vector<std::pair<std::string, std::string>>& registered, const std::vector<FoundCamera>& found) {
        try { MatchRegisteredCamerasPresent(registered, found); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    // The refusal of a look, as its fixed word. A refusal that is not a LiveLookRefused says "other".
    const auto reason_of = [](const std::vector<std::pair<std::string, std::string>>& registered, const std::vector<FoundCamera>& found) {
        try { MatchRegisteredCamerasPresent(registered, found); }
        catch (const LiveLookRefused& refused) { return std::string(LiveLookRefusalWord(refused.reason)); }
        catch (const std::exception&) { return std::string("other"); }
        return std::string("accepted");
    };
    check(refuses(map, {}) && reason_of(map, {}) == "none-found", "no body at all is refused: none-found");
    check(refuses({}, {{L"dev-2", "id-a"}}) && reason_of({}, {{L"dev-2", "id-a"}}) == "registration", "no registered alias is refused: registration");
    check(refuses(map, {{L"dev-2", "id-a"}, {L"dev-3", "id-a"}}) && reason_of(map, {{L"dev-2", "id-a"}, {L"dev-3", "id-a"}}) == "duplicate",
        "two bodies with one registered identity is refused even when the other alias has none: duplicate");
    check(reason_of(map, {{L"dev-2", "id-a"}, {L"dev-3", "id-a"}, {L"dev-1", "id-b"}}) == "duplicate", "two bodies with one registered identity and the other body there: duplicate");
    check(refuses({{"CAM-A", "id-a"}, {"CAM-B", "id-a"}}, {{L"dev-2", "id-a"}}) &&
              reason_of({{"CAM-A", "id-a"}, {"CAM-B", "id-a"}}, {{L"dev-2", "id-a"}}) == "registration", "two aliases with one identity is refused: registration");
    check(refuses({{"CAM-A", ""}}, {{L"dev-2", ""}}) && reason_of({{"CAM-A", ""}}, {{L"dev-2", ""}}) == "registration", "an empty identity is refused: registration");
    check(refuses({{"CAM-A", "id-a"}, {"CAM-B", ""}}, {{L"dev-2", "id-a"}}) &&
              reason_of({{"CAM-A", "id-a"}, {"CAM-B", ""}}, {{L"dev-2", "id-a"}}) == "registration",
        "an empty registered identity is refused even when the body of the other alias is there: registration");
    // A D810 that no alias names is left out (#462): it is not in the result, it is not an error, and it never hides a registered body.
    const auto with_other_a = MatchRegisteredCamerasPresent(map, {{L"dev-2", "id-a"}, {L"dev-3", "id-c"}});
    check(with_other_a.size() == 1 && with_other_a[0].alias == "CAM-A" && with_other_a[0].id == L"dev-2", "A and a D810 that no alias names: A only");
    const auto with_other_b = MatchRegisteredCamerasPresent(map, {{L"dev-3", "id-c"}, {L"dev-1", "id-b"}});
    check(with_other_b.size() == 1 && with_other_b[0].alias == "CAM-B" && with_other_b[0].id == L"dev-1", "B and a D810 that no alias names: B only");
    const auto with_other_both = MatchRegisteredCamerasPresent(map, {{L"dev-3", "id-c"}, {L"dev-1", "id-b"}, {L"dev-4", "id-d"}, {L"dev-2", "id-a"}});
    check(with_other_both.size() == 2 && with_other_both[0].alias == "CAM-A" && with_other_both[0].id == L"dev-2" && with_other_both[1].alias == "CAM-B" &&
              with_other_both[1].id == L"dev-1", "A, B and two D810 that no alias names: A and B, in map order, and nothing of the others");
    check(refuses(map, {{L"dev-3", "id-c"}}) && reason_of(map, {{L"dev-3", "id-c"}}) == "none-found", "only a D810 that no alias names: none-found");
    check(reason_of(map, {{L"dev-3", "id-c"}, {L"dev-4", "id-d"}}) == "none-found", "two D810 that no alias names: none-found");
    // A body whose identity is empty matches no alias, whatever the registered identities are.
    const auto with_empty = MatchRegisteredCamerasPresent(map, {{L"dev-5", ""}, {L"dev-2", "id-a"}});
    check(with_empty.size() == 1 && with_empty[0].alias == "CAM-A" && with_empty[0].id == L"dev-2", "a body with an empty identity is skipped; A is found");
    check(reason_of(map, {{L"dev-5", ""}}) == "none-found", "only a body with an empty identity: none-found");
    check(reason_of(map, {{L"dev-5", ""}, {L"dev-6", ""}}) == "none-found", "two bodies with an empty identity are not a duplicate: none-found");
    // Only a body whose identity is a registered one is ever in the result.
    for (const auto& answer : {with_other_a, with_other_b, with_other_both, with_empty}) {
        for (const auto& camera : answer) check(camera.id != L"dev-3" && camera.id != L"dev-4" && camera.id != L"dev-5", "a skipped body is never in the result");
    }
    // The fixed words are one set, and the text of a refusal is its word.
    check(std::string(LiveLookRefusalWord(LiveLookRefusal::NoneFound)) == "none-found" && std::string(LiveLookRefusalWord(LiveLookRefusal::Duplicate)) == "duplicate" &&
              std::string(LiveLookRefusalWord(LiveLookRefusal::Registration)) == "registration" && std::string(LiveLookRefusalWord(LiveLookRefusal::Bus)) == "bus" &&
              std::string(LiveLookRefusalWord(LiveLookRefusal::Placement)) == "placement" && std::string(LiveLookRefusalWord(LiveLookRefusal::Other)) == "other",
        "the words of the refusals");
    check(std::string(LiveLookRefused(LiveLookRefusal::Duplicate).what()) == "duplicate", "the text of a refusal is its word and nothing else");
    // The strict pairing still refuses what the new one lets through.
    const auto strict_refuses = [](const std::vector<std::pair<std::string, std::string>>& registered, const std::vector<FoundCamera>& found) {
        try { MatchRegisteredCameras(registered, found); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    check(strict_refuses(map, {{L"dev-2", "id-a"}}) && strict_refuses(map, {{L"dev-1", "id-b"}}), "the strict pairing still refuses a missing body");
    check(strict_refuses(map, {{L"dev-2", "id-a"}, {L"dev-1", "id-b"}, {L"dev-3", "id-c"}}) &&
              strict_refuses(map, {{L"dev-2", "id-a"}, {L"dev-3", "id-c"}}), "the strict pairing still refuses a D810 that no alias names");
    bool strict_text_is_not_a_word = false;
    try { MatchRegisteredCameras(map, {{L"dev-2", "id-a"}, {L"dev-1", "id-b"}, {L"dev-3", "id-c"}}); }
    catch (const LiveLookRefused&) { strict_text_is_not_a_word = false; }
    catch (const std::runtime_error&) { strict_text_is_not_a_word = true; }
    check(strict_text_is_not_a_word, "the strict pairing is not given the refusal of the Live look: it keeps its own error");
}

// The look of a Live leaves out a D810 that cannot be read (#462) and closes every handle that it opened. The handle is a counter here: the
// WPD is not called, so the look over the system's device list itself is not run by this test.
struct FakeBodyHandle { int token = 0; };
struct BodyReadCounts { int opens = 0, reads = 0, closes = 0; };
enum class FakeIdentity { Value, Throws, Empty };
std::optional<std::string> ReadFakeBody(bool open_throws, FakeIdentity identity, bool close_throws, BodyReadCounts& counts) {
    return ReadLiveBodyIdentity<FakeBodyHandle>(
        [&] {
            ++counts.opens;
            if (open_throws) throw std::runtime_error("open failed");
            return FakeBodyHandle{1};
        },
        [&](FakeBodyHandle&) {
            ++counts.reads;
            if (identity == FakeIdentity::Throws) throw std::runtime_error("identity failed");
            return std::string(identity == FakeIdentity::Empty ? "" : "id-a");
        },
        [&](FakeBodyHandle&) {
            ++counts.closes;
            if (close_throws) throw std::runtime_error("close failed");
        });
}

void UnreadableBodies() {
    BodyReadCounts ok;
    const auto good = ReadFakeBody(false, FakeIdentity::Value, false, ok);
    check(good && *good == "id-a" && ok.opens == 1 && ok.reads == 1 && ok.closes == 1, "a body that is read gives its identity, opened and closed once");
    BodyReadCounts not_opened;
    const auto no_open = ReadFakeBody(true, FakeIdentity::Value, false, not_opened);
    check(!no_open && not_opened.opens == 1 && not_opened.reads == 0 && not_opened.closes == 0,
        "a body that cannot be opened is left out: no read, and nothing to close");
    BodyReadCounts no_identity;
    const auto unreadable = ReadFakeBody(false, FakeIdentity::Throws, false, no_identity);
    check(!unreadable && no_identity.reads == 1 && no_identity.closes == 1, "a body whose identity cannot be read is left out, and its handle is closed");
    BodyReadCounts empty_identity;
    const auto empty = ReadFakeBody(false, FakeIdentity::Empty, false, empty_identity);
    check(!empty && empty_identity.reads == 1 && empty_identity.closes == 1, "a body whose identity is empty is left out, and its handle is closed");
    BodyReadCounts close_fails;
    const auto closed_badly = ReadFakeBody(false, FakeIdentity::Value, true, close_fails);
    check(!closed_badly && close_fails.closes == 1, "a body whose handle does not close cleanly is left out");
    BodyReadCounts both_fail;
    const auto both = ReadFakeBody(false, FakeIdentity::Throws, true, both_fail);
    check(!both && both_fail.reads == 1 && both_fail.closes == 1, "a failed read and a failed close together are left out too, and nothing is thrown");
    // One body that cannot be read does not stop the look for the others: three D810, the middle one is held by another program.
    std::vector<FoundCamera> found;
    std::size_t skipped = 0;
    const std::vector<std::pair<std::wstring, bool>> bus{{L"dev-2", false}, {L"dev-9", true}, {L"dev-1", false}};
    for (const auto& [id, open_throws] : bus) {
        BodyReadCounts counts;
        const auto identity = ReadFakeBody(open_throws, FakeIdentity::Value, false, counts);
        if (!identity) { ++skipped; continue; }
        found.push_back({id, id == L"dev-1" ? "id-b" : *identity});
    }
    const auto matched = MatchRegisteredCamerasPresent({{"CAM-A", "id-a"}, {"CAM-B", "id-b"}}, found);
    check(skipped == 1 && matched.size() == 2 && matched[0].alias == "CAM-A" && matched[1].alias == "CAM-B", "an unreadable D810 in the middle does not hide the registered bodies");
    // When the only D810 that could be read is not registered and the registered one is unreadable, the look has no body: none-found.
    std::vector<FoundCamera> only_other{{L"dev-3", "id-c"}};
    bool none_found = false;
    try { MatchRegisteredCamerasPresent({{"CAM-A", "id-a"}}, only_other); }
    catch (const LiveLookRefused& refused) { none_found = refused.reason == LiveLookRefusal::NoneFound; }
    check(none_found, "the registered body unreadable and another D810 there: none-found");
}
} // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    TypeShape();
    SendOrder();
    TransportException();
    OtherThread();
    Refusals();
    StopThroughTheCore();
    CleanupStopOnce();
    NewSessionNewGate();
    IdentityMapLocation();
    KeepsDecodedJpeg();
    MatchBodies();
    MatchBodiesPresent();
    UnreadableBodies();
    std::cout << "wpd_product_live_camera_tests: " << (checks - failures) << "/" << checks << " checks passed\n";
    CoUninitialize();
    return failures == 0 ? 0 : 1;
}
