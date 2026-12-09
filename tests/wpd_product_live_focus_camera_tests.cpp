// Contracts of the camera of the product camera agent in the build with the focus press (wpd_product_live_focus_camera.hpp), on its real
// send port. The body is a fake IPortableDevice that implements SendCommand only: no device is opened, no camera is used, and the test is
// not linked into any product or agent binary. The fake answers in the shapes of the bodies' replies (see wpd_product_live_gate_tests.cpp).
//
// Fixed here, for one press reserved on the camera's turn and run by the camera's own BetweenFrames:
//   - the agreement with the development window: the development window's camera (the core with DevPreviewCamera's send port and press,
//     preview_live_focus_camera.hpp) and this camera run the same cases on the same fake body and are compared on every request each
//     body saw, the sentence each screen shows and whether the pair stopped;
//   - the order on the body: DeviceReady, the focus mode read, one drive, DeviceReady; the drive is the request the development window
//     sends for the same action;
//   - AF-S: AF, near and far; AF-F: AF only; MF, an unknown mode: no drive;
//   - no press during a frame transfer, one press at a time, a press past its deadline sends nothing, a stop before the drive sends nothing;
//   - a refusal of the body and an out-of-focus answer are not a success, and are not retried;
//   - an answer that does not say whether the drive was done stops both cameras through their shared flag, fails this camera and retires
//     its turn; nothing is sent again;
//   - the press is spent by the one drive: a second drive, a drive with another camera's turn, a drive through the ordinary port, and a
//     camera that was started or opened again send nothing.
#include "a0/phase0/phase0.hpp"
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/wpd_transport.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus.hpp"
#include "a0/phase0/experimental/wpd_product_live_af_area.hpp"
#include "a0/phase0/experimental/preview_focus.hpp"
#include "a0/phase0/experimental/preview_af_point.hpp"
#include "a0/phase0/experimental/d810_preview.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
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
// Runs after a line was kept, outside the lock (a test sets it to act at a point that only the log marks).
std::function<void(const std::string&)> on_log;
void Log(const std::string& value) {
    std::function<void(const std::string&)> hook;
    {
        std::lock_guard lock(log_mutex);
        log_lines.push_back(value);
        hook = on_log;
    }
    if (hook) hook(value);
}
#include "a0/phase0/experimental/wpd_live_camera_core.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_camera.hpp"
// The camera with the move of the AF frame has the same names: it is read into a namespace of its own, beside the focus camera.
namespace af_area_camera {
#include "a0/phase0/experimental/wpd_product_live_af_area_camera.hpp"
}
#include "a0/phase0/experimental/preview_live_focus_camera.hpp"

int failures = 0, checks = 0;
void check(bool value, const char* what = "") {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED check " << checks << " " << what << "\n";
    }
}

// One request as the body saw it.
struct Seen {
    std::string what;           // ready, start, stop, frame, property, read, end, or drive (anything else the gate does not classify)
    DWORD opcode{};
    std::vector<DWORD> arguments;
    bool operator==(const Seen&) const = default;
};
Seen Read(IPortableDeviceValues* request) {
    Seen seen;
    const auto shape = ClassifyProductLiveRequest(request);
    if (!shape) seen.what = "drive";
    else switch (shape->operation) {
    case ProductLiveOperation::DeviceReady: seen.what = "ready"; break;
    case ProductLiveOperation::Start: seen.what = "start"; break;
    case ProductLiveOperation::Stop: seen.what = "stop"; break;
    case ProductLiveOperation::Frame: seen.what = "frame"; break;
    case ProductLiveOperation::ReadProperty: seen.what = "property"; break;
    case ProductLiveOperation::ReadData: seen.what = "read"; break;
    case ProductLiveOperation::EndTransfer: seen.what = "end"; break;
    }
    PROPVARIANT value{};
    if (request->GetValue(WPD_PROPERTY_MTP_EXT_OPERATION_CODE, &value) == S_OK && value.vt == VT_UI4) seen.opcode = value.ulVal;
    PropVariantClear(&value);
    ComPtr<IPortableDevicePropVariantCollection> parameters;
    DWORD count{};
    if (request->GetIPortableDevicePropVariantCollectionValue(WPD_PROPERTY_MTP_EXT_OPERATION_PARAMS, &parameters) == S_OK && parameters &&
        parameters->GetCount(&count) == S_OK) {
        for (DWORD index = 0; index < count; ++index) {
            PROPVARIANT argument{};
            if (parameters->GetAt(index, &argument) == S_OK) seen.arguments.push_back(argument.vt == VT_UI4 ? argument.ulVal : 0xffffffffU);
            PropVariantClear(&argument);
        }
    }
    return seen;
}

WpdValues ResultValues(bool final_reply = false, DWORD mtp = 0x2001) {
    WpdValues result;
    CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&result));
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, S_OK);
    if (final_reply) result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_RESPONSE_CODE, mtp);
    return result;
}
WpdLiveViewExchange FinalReply(DWORD mtp = 0x2001) { return {S_OK, ResultValues(true, mtp)}; }
// The begin of a one-byte property read (the focus mode word 0xD061 is one byte).
WpdLiveViewExchange PropertyBegin() {
    auto result = ResultValues();
    result->SetStringValue(WPD_PROPERTY_MTP_EXT_TRANSFER_CONTEXT, L"ctx-mode");
    result->SetUnsignedLargeIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_TOTAL_DATA_SIZE, 1);
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64);
    return {S_OK, result};
}
WpdLiveViewExchange PropertyRead(unsigned char mode) {
    static unsigned char byte{};
    byte = mode;
    auto result = ResultValues();
    result->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_TRANSFER_NUM_BYTES_READ, 1);
    result->SetBufferValue(WPD_PROPERTY_MTP_EXT_TRANSFER_DATA, &byte, 1);
    return {S_OK, result};
}
WpdLiveViewExchange CommandFailedReply() {
    auto result = ResultValues();
    result->SetErrorValue(WPD_PROPERTY_COMMON_HRESULT, E_FAIL);
    return {S_OK, result};
}

// What the body answers to the drive and to the DeviceReady that follows it.
enum class Answer { Done, Refused, OutOfFocus, Unclear, Threw };

// A body that has SendCommand only. Every other method answers E_NOTIMPL, so a camera that used any of them would show.
class FakeDevice final : public IPortableDevice {
public:
    std::vector<Seen> sent;
    unsigned char mode{};
    Answer answer{Answer::Done};
    DWORD ready_before_drive{0x2001};            // the answer to DeviceReady before the drive (0x2019: busy)
    bool mode_unreadable{};                      // the begin of the focus mode read fails
    std::function<void(const Seen&)> on_send;   // runs before the body answers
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
        const auto seen = Read(request);
        sent.push_back(seen);
        if (on_send) on_send(seen);
        WpdLiveViewExchange reply = FinalReply();
        if (seen.what == "property") reply = mode_unreadable ? CommandFailedReply() : PropertyBegin();
        else if (seen.what == "ready" && !drove_) reply = FinalReply(ready_before_drive);
        else if (seen.what == "read") reply = PropertyRead(mode);
        else if (seen.what == "drive") {
            if (answer == Answer::Refused) reply = FinalReply(0x2019);
            else if (answer == Answer::Unclear) reply = CommandFailedReply();
            else if (answer == Answer::Threw) throw std::runtime_error("injected transport failure");
            drove_ = true;
        } else if (seen.what == "ready" && drove_ && answer == Answer::OutOfFocus) {
            reply = FinalReply(0xa002);
        }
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
    bool drove_{};
};

// The shared flags of a pair, as the session's Run holds them.
struct Pair {
    std::atomic<bool> stop_flag{}, end_observed{};
    std::atomic<unsigned> ready{};
    std::mutex io;
    PreviewShutdownStages stages;
    LivePairShared shared{stop_flag, end_observed, ready, 2, io, stages};
};

// One opened camera of a pair, with a fake body, its Live View started and one decoded frame.
struct Rig {
    ProductLiveCamera camera;
    FakeDevice* fake{};
    ComPtr<IPortableDevice> keep;
    Rig(Pair& pair, const char* alias) : camera(pair.shared, alias, L"fake-body") {
        fake = new FakeDevice;
        keep.Attach(fake);
        camera.device = keep;
        camera.opened = true;
        camera.Send(BuildWpdLiveViewOperation(WpdLiveViewOperation::Start).Get());
        fake->sent.clear();
    }
    // The worker's turn of one frame, in the order of the core's loop: BetweenFrames (a reserved press runs, then the turn is taken before
    // the BEGIN), the END of the transfer (the turn is given back), then the decoded frame. True when the frame was taken.
    bool Frame() {
        camera.BetweenFrames();
        auto& turn = camera.FocusTurn();
        if (turn.Retired()) return false;
        if (turn.BeginFrame()) {   // BetweenFrames did not take it
            turn.EndFrame(std::nullopt);
            return false;
        }
        camera.OnTransferEnded();
        camera.OnFrameStored(std::nullopt);
        return true;
    }
    bool Press(LiveFocusAction action) { return camera.FocusTurn().Reserve(action, false, false, Clock::now()); }
    std::vector<Seen> Drives() const {
        std::vector<Seen> drives;
        for (const auto& seen : fake->sent) if (seen.what == "drive") drives.push_back(seen);
        return drives;
    }
    std::vector<std::string> Order() const {
        std::vector<std::string> order;
        for (const auto& seen : fake->sent)
            if (seen.what == "ready" || seen.what == "property" || seen.what == "drive") order.push_back(seen.what);
        return order;
    }
};
int LogCount(const char* needle) {
    std::lock_guard lock(log_mutex);
    int count = 0;
    for (const auto& line : log_lines) if (line.find(needle) != std::string::npos) ++count;
    return count;
}

// The development window's request for the same action.
Seen PreviewDrive(LiveFocusAction action) { return Read(BuildPreviewFocusRequest(action).Get()); }

// The development window's camera on a fake body: the common core with the development send port and the development press
// (PreviewLiveSend and ApplyPreviewLiveFocus, preview_live_focus_camera.hpp), which DevPreviewCamera calls the same way, and its mailbox.
// Left out are only the window's own hooks that send no focus drive: the AF frame, the capture probe and the level of the mat.
struct PreviewCamera final : LiveCameraCore<PreviewCamera> {
    PreviewCamera(LivePairShared& shared, std::string camera_alias)
        : LiveCameraCore<PreviewCamera>(shared, std::move(camera_alias), L"fake-body") {}
    PreviewFocusMailbox focus_mailbox;
    std::wstring focus_status;
    std::array<unsigned, 3> focus_success{};
    unsigned focus_requests{};
    WpdLiveViewExchange Send(IPortableDeviceValues* request) { return PreviewLiveSend(*this, request, [] {}); }
    std::filesystem::path IdentityMapPath() const { return AgentIdentityMapPath(); }
    bool RunCleanupOnly() { return false; }
    // DevPreviewCamera::BetweenFrames without the AF frame. A throw leaves the worker as the core's Run leaves it: the camera fails and
    // the pair stops through the flag the two cameras share.
    void BetweenFrames() {
        try {
            if (const auto action = focus_mailbox.Take()) (void)ApplyPreviewLiveFocus(*this, *action);
        } catch (const std::exception&) {
            failed = true;
            stopping = true;
        }
    }
    void OnTransferFailed(const WpdLiveViewTransferResult&) {}
    void OnTransferEnded() {}
    void OnFrame(std::span<const unsigned char>, const Pixels&) {}
    void OnFirstFrameLocked() {}
    void OnFrameStored(const std::optional<D810LevelSample>&) {}
    void OnLoopEnd() { focus_mailbox.Disable(); }
    void OnWorkerEnd() {}
};

// One opened development camera of a pair, with a fake body and its Live View started.
struct PreviewRig {
    PreviewCamera camera;
    FakeDevice* fake{};
    ComPtr<IPortableDevice> keep;
    PreviewRig(Pair& pair, const char* alias) : camera(pair.shared, alias) {
        fake = new FakeDevice;
        keep.Attach(fake);
        camera.device = keep;
        camera.opened = true;
        camera.Send(BuildWpdLiveViewOperation(WpdLiveViewOperation::Start).Get());
        fake->sent.clear();
    }
    // The window queues a press in the mailbox; the worker takes it between two frames.
    bool Press(LiveFocusAction action) { return camera.focus_mailbox.TryQueue(action, true); }
};

// One case of the agreement test: the same fake body, the same press on CAM-B, the same stop.
struct AgreementCase {
    const char* name;
    LiveFocusAction action;
    unsigned char mode;
    Answer answer{Answer::Done};
    DWORD ready_before_drive{0x2001};
    bool mode_unreadable{};
    enum class Stop { None, BeforeThePress, AfterTheModeRead };
    Stop stop{Stop::None};
    bool during_transfer{};   // the press is made while CAM-B's frame is in transfer
};
// What one screen's camera did in a case: every request each body of the pair saw, the sentence the screen shows for the result of the
// press, and whether the pair stopped.
struct AgreementSeen {
    std::vector<Seen> a, b;
    std::wstring text;
    bool stopped{};
};
void Configure(FakeDevice& fake, const AgreementCase& c, Pair& pair) {
    fake.mode = c.mode;
    fake.answer = c.answer;
    fake.ready_before_drive = c.ready_before_drive;
    fake.mode_unreadable = c.mode_unreadable;
    if (c.stop == AgreementCase::Stop::AfterTheModeRead)
        fake.on_send = [&pair](const Seen& seen) { if (seen.what == "end") pair.stop_flag = true; };
}
// The operator screen: the product camera of the focus build with its real send port; the press is reserved on its turn and runs in its
// BetweenFrames. The sentence is the one the focus row shows (DescribeProductLiveFocus: LiveFocusText of the turn's last result).
AgreementSeen RunOperatorScreen(const AgreementCase& c) {
    Pair pair;
    Rig a(pair, "CAM-A"), b(pair, "CAM-B");
    Configure(*b.fake, c, pair);
    check(a.Frame() && b.Frame(), c.name);
    if (c.during_transfer) {
        b.camera.BetweenFrames();              // the worker takes the turn for the next frame
        check(b.Press(c.action), c.name);      // pressed during its transfer: it waits for the END
        b.camera.OnTransferEnded();
        b.camera.OnFrameStored(std::nullopt);
    } else {
        check(b.Press(c.action), c.name);
    }
    if (c.stop == AgreementCase::Stop::BeforeThePress) pair.stop_flag = true;
    b.camera.BetweenFrames();
    AgreementSeen seen{a.fake->sent, b.fake->sent, {}, pair.stop_flag.load()};
    const auto view = b.camera.FocusTurn().View(Clock::now());
    if (view.outcome) seen.text = LiveFocusText(c.action, *view.outcome);
    return seen;
}
// The development window: the development camera; the press is queued in its mailbox and runs in its BetweenFrames. The sentence is the
// one the window shows (focus_status).
AgreementSeen RunDevelopmentWindow(const AgreementCase& c) {
    Pair pair;
    PreviewRig a(pair, "CAM-A"), b(pair, "CAM-B");
    Configure(*b.fake, c, pair);
    check(b.Press(c.action), c.name);
    if (c.stop == AgreementCase::Stop::BeforeThePress) pair.stop_flag = true;
    b.camera.BetweenFrames();
    AgreementSeen seen{a.fake->sent, b.fake->sent, {}, pair.stop_flag.load()};
    std::lock_guard lock(b.camera.mutex);
    seen.text = b.camera.focus_status;
    return seen;
}

// The agreement test of ADR-0036 decision 2, 2-a: the development window and the operator screen, on the same fake body, send the same
// requests in the same order to the same camera, show the same sentence and stop the pair in the same cases. Each case runs on each
// screen's own camera (DevPreviewCamera's send port and press, and the product camera's send port and turn); nothing of one is compared
// with itself.
void DevelopmentWindowAndOperatorScreenAgree() {
    using Action = LiveFocusAction;
    using Stop = AgreementCase::Stop;
    std::vector<AgreementCase> cases;
    for (const auto action : {Action::AutoFocus, Action::Near, Action::Far})
        for (const int mode : {0, 2, 3, 4, 99}) cases.push_back({"a mode of the body", action, static_cast<unsigned char>(mode)});
    for (const auto action : {Action::AutoFocus, Action::Near, Action::Far}) {
        cases.push_back({"an explicit refusal", action, 0, Answer::Refused});
        cases.push_back({"out of focus", action, 0, Answer::OutOfFocus});
        cases.push_back({"an answer that does not say whether the drive was done", action, 0, Answer::Unclear});
        cases.push_back({"a transport failure during the drive", action, 0, Answer::Threw});
        cases.push_back({"a stop before the press runs", action, 0, Answer::Done, 0x2001, false, Stop::BeforeThePress});
        cases.push_back({"a stop after the mode read", action, 0, Answer::Done, 0x2001, false, Stop::AfterTheModeRead});
        cases.push_back({"a body that answers DeviceReady with an error before the drive", action, 0, Answer::Done, 0x2005});
        cases.push_back({"a focus mode that cannot be read", action, 0, Answer::Done, 0x2001, true});
        // The development window takes a press while a frame is in transfer and sends it between that frame and the next; the operator
        // screen does the same.
        for (const int mode : {0, 2}) {
            AgreementCase during{"a press during a frame transfer", action, static_cast<unsigned char>(mode)};
            during.during_transfer = true;
            cases.push_back(during);
        }
    }
    for (const auto& c : cases) {
        const auto operator_screen = RunOperatorScreen(c);
        const auto development = RunDevelopmentWindow(c);
        check(operator_screen.b == development.b, "the same requests reach the pressed camera's body, in the same order");
        check(operator_screen.a.empty() && development.a.empty(), "the other camera's body gets nothing on both screens");
        check(!operator_screen.text.empty() && operator_screen.text == development.text, "both screens show the same sentence");
        check(operator_screen.stopped == development.stopped, "both screens stop the pair in the same cases");
        int drives = 0;
        for (const auto& seen : operator_screen.b) if (seen.what == "drive") ++drives;
        check(drives <= 1, "at most one drive per press");
        if (!operator_screen.b.empty() && drives == 1) {
            for (const auto& seen : operator_screen.b)
                if (seen.what == "drive") check(seen == PreviewDrive(c.action), "the drive is the fixed request of the action");
        }
    }
}

// AF-S: the three actions; AF-F: AF only; MF and an unknown mode: nothing. The order on the body and the request of the product camera
// (DevelopmentWindowAndOperatorScreenAgree compares them with the development window's camera on the same body).
void ModesAndOrder() {
    using Action = LiveFocusAction;
    for (const auto action : {Action::AutoFocus, Action::Near, Action::Far}) {
        for (const unsigned mode : {0U, 2U, 3U, 4U, 99U}) {
            Pair pair;
            Rig r(pair, "CAM-B");
            r.fake->mode = static_cast<unsigned char>(mode);
            check(r.Frame(), "the first frame is taken");
            check(r.Press(action), "a press on a fresh frame is reserved");
            check(r.Frame(), "the press runs between frames and the next frame is taken after it");
            const bool allowed = mode == 0 || (mode == 2 && action == Action::AutoFocus);
            const auto drives = r.Drives();
            check(drives.size() == (allowed ? 1U : 0U), "one drive when the mode allows the action, none otherwise");
            if (allowed && !drives.empty()) check(drives.front() == PreviewDrive(action), "the drive is the development window's request");
            const std::vector<std::string> expected_order = allowed ? std::vector<std::string>{"ready", "property", "drive", "ready"}
                : std::vector<std::string>{"ready", "property"};
            check(r.Order() == expected_order, "DeviceReady, the mode read, one drive, DeviceReady");
            const auto view = r.camera.FocusTurn().View(Clock::now());
            check(view.outcome && (view.outcome->result == LiveFocusResult::Completed) == allowed, "only an allowed mode completes");
            check(!view.busy && !pair.stop_flag.load() && !r.camera.failed.load(), "the turn is free again and the pair runs on");
        }
    }
}

// No press before the first frame (not even during the first transfer), and one press at a time.
void NoPressBeforeTheFirstFrameOrTwice() {
    Pair pair;
    Rig r(pair, "CAM-A");
    check(!r.Press(LiveFocusAction::AutoFocus), "no press before the first decoded frame");
    r.camera.BetweenFrames();
    check(!r.Press(LiveFocusAction::AutoFocus), "no press during the first frame transfer: no frame was decoded yet");
    r.camera.OnTransferEnded();
    check(!r.Press(LiveFocusAction::AutoFocus), "the first frame is not decoded yet: no press");
    r.camera.OnFrameStored(std::nullopt);
    check(r.Press(LiveFocusAction::AutoFocus), "a press after the frame");
    check(!r.Press(LiveFocusAction::AutoFocus) && !r.Press(LiveFocusAction::Near) && !r.Press(LiveFocusAction::Far),
        "a second press, of any action, is refused: nothing waits behind the first");
    check(r.camera.FocusTurn().Busy(), "the camera is busy while the press waits");
    check(r.Frame() && r.Drives().size() == 1, "one press, one drive");
    check(r.Frame() && r.Frame() && r.Drives().size() == 1, "nothing is sent again at the next frames");
}

// The turn is given back as soon as the END of a frame is confirmed: a press made while that frame is decoded is reserved (the frame
// before it is fresh) and runs once, between this frame and the next. Nothing is sent before the END.
void PressDuringTheDecode() {
    Pair pair;
    Rig r(pair, "CAM-A");
    check(r.Frame(), "the first frame");
    r.camera.BetweenFrames();
    r.camera.OnTransferEnded();
    check(r.Press(LiveFocusAction::Near), "a press while the second frame is decoded is reserved");
    check(r.Drives().empty(), "nothing is sent while the frame is decoded");
    r.camera.OnFrameStored(std::nullopt);
    check(r.Frame() && r.Drives().size() == 1, "the press runs once, before the next frame");
    check(r.Frame() && r.Drives().size() == 1, "and is not sent again");
}

// A press made while a frame is in transfer (the development window's flow, ADR-0036 decision 2, 2-a as the owner answered it): it is
// taken at once and waits for the END of that frame only. It is sent once, between that frame and the next, when the frame ended with its
// END confirmed within 0.3 s of the press; it is dropped, with nothing sent and nothing carried to a later frame, when the transfer failed,
// the pair stopped, the turn was retired or the wait was longer. While it waits the camera is busy and a second press is refused.
void PressDuringATransfer() {
    using Action = LiveFocusAction;
    {
        Pair pair;
        Rig r(pair, "CAM-A");
        check(r.Frame(), "the first frame");
        r.camera.BetweenFrames();
        check(r.Press(Action::Near), "a press during the transfer is taken at once");
        check(r.camera.FocusTurn().Busy() && r.Drives().empty(), "it waits, busy, and nothing is sent during the transfer");
        check(!r.Press(Action::Near) && !r.Press(Action::AutoFocus) && !r.Press(Action::Far), "a second press while it waits is refused");
        const auto waiting = r.camera.FocusTurn().View(Clock::now());
        check(waiting.running && !waiting.retired, "the row says the press runs while it waits");
        r.camera.OnTransferEnded();
        check(r.Drives().empty(), "nothing is sent at the END itself");
        r.camera.OnFrameStored(std::nullopt);
        check(r.Frame() && r.Drives().size() == 1 && r.Drives().front() == PreviewDrive(Action::Near),
            "the press is sent once, between that frame and the next");
        check(r.Frame() && r.Frame() && r.Drives().size() == 1, "and not again");
    }
    {
        Pair pair;
        Rig r(pair, "CAM-A");
        check(r.Frame(), "the first frame");
        r.camera.BetweenFrames();
        check(r.Press(Action::Far), "a press during the transfer");
        r.camera.OnTransferFailed(WpdLiveViewTransferResult{});
        const auto view = r.camera.FocusTurn().View(Clock::now());
        check(!view.busy && view.outcome && view.outcome->result == LiveFocusResult::Stopped, "a failed transfer drops the waiting press");
        check(r.Frame() && r.Frame() && r.Drives().empty(), "nothing is sent, not at a later frame either");
    }
    for (const bool after_the_end : {false, true}) {
        Pair pair;
        Rig r(pair, "CAM-A");
        check(r.Frame(), "the first frame");
        r.camera.BetweenFrames();
        check(r.Press(Action::AutoFocus), "a press during the transfer");
        pair.stop_flag = true;                       // StopLive while the press waits
        if (after_the_end) r.camera.OnTransferEnded();  // the core gives the turn back at the END, then sees the stop and leaves its loop
        r.camera.OnLoopEnd();
        r.camera.BetweenFrames();
        check(r.fake->sent.empty(), "a stop while the press waits sends nothing");
    }
    {
        Pair pair;
        Rig r(pair, "CAM-A");
        check(r.Frame(), "the first frame");
        r.camera.BetweenFrames();
        check(r.Press(Action::AutoFocus), "a press during the transfer");
        std::this_thread::sleep_for(kProductLiveFocusFrameWait + std::chrono::milliseconds(50));
        r.camera.OnTransferEnded();
        r.camera.OnFrameStored(std::nullopt);
        const auto view = r.camera.FocusTurn().View(Clock::now());
        check(!view.busy && view.outcome && view.outcome->result == LiveFocusResult::Stopped,
            "a frame that ends more than 0.3 s after the press drops it");
        check(r.Frame() && r.Drives().empty(), "nothing is sent");
    }
}

// A press reserved at the time of a frame that is now too old to send: nothing is sent, not even DeviceReady.
void ExpiredPress() {
    Pair pair;
    Rig r(pair, "CAM-A");
    auto& turn = r.camera.FocusTurn();
    const auto old = Clock::now() - std::chrono::seconds(11);
    check(turn.BeginFrame(), "a frame");
    turn.EndFrame(old);
    check(turn.Reserve(LiveFocusAction::AutoFocus, false, false, old), "a press at the time of that frame");
    r.camera.BetweenFrames();
    check(r.fake->sent.empty(), "a press past its deadline sends nothing");
    const auto view = turn.View(Clock::now());
    check(view.outcome && view.outcome->result == LiveFocusResult::Stopped && !view.busy, "it ends as cancelled");
}

// A stop before the press runs, a stop at the END of the mode read, and a stop between the mode read and the drive: no drive, and the stop
// is not an uncertain result. A stop at the END of the mode read fails the read itself (the transfer checks the stop once more after the
// END and keeps no payload), so the press ends before the send port. Only a stop after the mode was read reaches the send port, which
// refuses the drive.
void StopAndSend() {
    {
        Pair pair;
        Rig r(pair, "CAM-A");
        check(r.Frame() && r.Press(LiveFocusAction::AutoFocus), "reserved");
        pair.stop_flag = true;
        r.camera.BetweenFrames();
        check(r.Drives().empty() && r.fake->sent.empty(), "a stop before the press runs sends nothing");
        const auto view = r.camera.FocusTurn().View(Clock::now());
        check(view.outcome && view.outcome->result == LiveFocusResult::Stopped && !r.camera.failed.load(), "the press ends as cancelled");
    }
    {
        Pair pair;
        Rig r(pair, "CAM-A");
        check(r.Frame() && r.Press(LiveFocusAction::Far), "reserved");
        r.fake->on_send = [&](const Seen& seen) { if (seen.what == "end") pair.stop_flag = true; };
        const int refused_before = LogCount("focus_dispatch_refused=1");
        r.camera.BetweenFrames();
        check(r.Drives().empty(), "a stop at the END of the mode read sends no drive");
        check(LogCount("focus_dispatch_refused=1") == refused_before, "a stop at the END of the mode read ends the press before the send port");
        const auto view = r.camera.FocusTurn().View(Clock::now());
        check(view.outcome && view.outcome->result == LiveFocusResult::Stopped && !r.camera.failed.load(),
            "a stop during the mode read: the stop wins, nothing is uncertain");
    }
    {
        Pair pair;
        Rig r(pair, "CAM-A");
        check(r.Frame() && r.Press(LiveFocusAction::Far), "reserved");
        // The camera logs the mode it read right before it returns it: the stop comes after the mode read and before the drive.
        on_log = [&](const std::string& line) {
            if (line.find("CAM-A property=0xd061") != std::string::npos) pair.stop_flag = true;
        };
        const int refused_before = LogCount("focus_dispatch_refused=1");
        r.camera.BetweenFrames();
        on_log = nullptr;
        check(pair.stop_flag.load(), "the mode was read");
        check(r.Drives().empty(), "a stop that comes after the mode read and before the drive sends no drive");
        check(LogCount("focus_dispatch_refused=1") == refused_before + 1, "the send port refused the drive");
        const auto view = r.camera.FocusTurn().View(Clock::now());
        check(view.outcome && view.outcome->result == LiveFocusResult::Stopped && !r.camera.failed.load(),
            "stop and send: the stop wins, nothing is uncertain");
    }
}

// What the body answers. A refusal and an out-of-focus answer are results of their own, not a success, and the pair runs on. An answer
// that does not say whether the drive was done stops both cameras through the flag they share; nothing is retried or restarted.
void AnswersOfTheBody() {
    struct Case { Answer answer; LiveFocusResult result; DWORD code; bool stops; const char* what; };
    const Case cases[]{
        {Answer::Done, LiveFocusResult::Completed, 0, false, "a done drive completes"},
        {Answer::Refused, LiveFocusResult::CameraRefused, 0x2019, false, "an explicit refusal is shown with its code"},
        {Answer::OutOfFocus, LiveFocusResult::CameraRefused, 0xa002, false, "out of focus is not a success"},
        {Answer::Unclear, LiveFocusResult::Uncertain, 0, true, "an answer that does not say whether it was done is uncertain"},
        {Answer::Threw, LiveFocusResult::Uncertain, 0, true, "a transport failure during the drive is uncertain"}};
    for (const auto& c : cases) {
        Pair pair;
        Rig a(pair, "CAM-A"), b(pair, "CAM-B");
        a.fake->answer = c.answer;
        check(a.Frame() && b.Frame() && a.Press(LiveFocusAction::Near), "near reserved on CAM-A");
        a.camera.BetweenFrames();
        const auto view = a.camera.FocusTurn().View(Clock::now());
        check(a.Drives().size() == 1, "one drive, never retried");
        check(view.outcome && view.outcome->result == c.result && (c.code == 0 || view.outcome->response == c.code), c.what);
        check(pair.stop_flag.load() == c.stops && a.camera.failed.load() == c.stops && view.retired == c.stops,
            "only an uncertain drive stops the pair, fails the camera and retires its turn");
        check(ProductLiveFocusUncertainView(a.camera.FocusTurn(), Clock::now()).has_value() == c.stops &&
            !ProductLiveFocusUncertainView(b.camera.FocusTurn(), Clock::now()).has_value(),
            "after the stop, the row of the camera whose drive was uncertain still says so, and only that row");
        if (!c.stops) continue;
        {
            std::lock_guard lock(a.camera.mutex);
            check(a.camera.failure_status == LiveFocusText(LiveFocusAction::AutoFocus, {LiveFocusResult::Uncertain}),
                "the camera says that both Live views were stopped because the result is not known");
        }
        check(!a.Press(LiveFocusAction::AutoFocus), "a retired turn takes no press");
        a.camera.BetweenFrames();
        check(a.Drives().size() == 1, "nothing is sent again by the camera whose drive was uncertain");
        (void)b.Press(LiveFocusAction::AutoFocus);
        b.camera.BetweenFrames();
        check(b.Drives().empty(), "the other camera sends no drive once the pair is stopping");
        check(LogCount("focus_uncertain=1 pair_stopping=1") >= 1, "the stop of the pair is logged");
    }
}

// Before the drive nothing was sent. A DeviceReady that is answered with an error, or a focus mode that cannot be read, ends the press as
// not sent (the sentence of a cancelled press): no drive, the pair runs on, the camera has not failed and the turn takes a press again.
// Only a drive whose result is not known stops the pair (AnswersOfTheBody).
void NothingSentBeforeTheDrive() {
    for (const bool mode_unreadable : {false, true}) {
        Pair pair;
        Rig a(pair, "CAM-A"), b(pair, "CAM-B");
        if (mode_unreadable) a.fake->mode_unreadable = true;
        else a.fake->ready_before_drive = 0x2005;
        check(a.Frame() && b.Frame() && a.Press(LiveFocusAction::AutoFocus), "AF reserved on CAM-A");
        a.camera.BetweenFrames();
        const auto view = a.camera.FocusTurn().View(Clock::now());
        check(a.Drives().empty(), "no drive when the readiness or the mode cannot be read");
        check(view.outcome && view.outcome->result == LiveFocusResult::Stopped && !view.retired,
            "the press ends as not sent, and the turn is not retired");
        check(!pair.stop_flag.load() && !a.camera.failed.load() && !b.camera.failed.load(),
            "the pair runs on and no camera failed");
        check(view.outcome && LiveFocusText(LiveFocusAction::AutoFocus, *view.outcome) == L"操作を取り消しました",
            "the sentence says the press was cancelled, not that both Live views were stopped");
    }
}

// The press is spent by its one drive, belongs to one camera, never goes through the ordinary port, and a camera that is opened again starts
// with nothing pending.
void SpentAndBound() {
    Pair pair;
    Rig a(pair, "CAM-A"), b(pair, "CAM-B");
    check(a.Frame() && b.Frame() && a.Press(LiveFocusAction::AutoFocus), "AF reserved on CAM-A");
    check(a.Frame() && a.Drives().size() == 1, "one drive");
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    check(!a.camera.FocusDrive(BuildLiveFocusRequest(LiveFocusAction::AutoFocus), deadline).has_value(),
        "a drive right after the spent press is refused");
    check(a.Drives().size() == 1, "and sends nothing");
    bool threw = false;
    try { b.camera.Send(BuildLiveFocusRequest(LiveFocusAction::AutoFocus).Get(), &a.camera.FocusTurn()); } catch (...) { threw = true; }
    check(threw && b.Drives().empty(), "a press of CAM-A cannot be sent by CAM-B");
    threw = false;
    try { a.camera.Send(BuildLiveFocusRequest(LiveFocusAction::AutoFocus).Get()); } catch (const std::runtime_error&) { threw = true; }
    check(threw && a.Drives().size() == 1, "the ordinary send port refuses a focus drive");
    a.camera.OnLoopEnd();
    check(!a.Press(LiveFocusAction::AutoFocus) && !a.camera.FocusTurn().BeginFrame(), "the turn of a camera that ended is discarded");
    check(!ProductLiveFocusUncertainView(a.camera.FocusTurn(), Clock::now()).has_value(),
        "a turn that the end retired after a completed press does not say that a result is unknown");
    Pair again;
    Rig reopened(again, "CAM-A");
    reopened.camera.BetweenFrames();
    check(reopened.Drives().empty() && !reopened.Press(LiveFocusAction::AutoFocus), "a camera opened again drives nothing and has no fresh frame");
}

// ---- The camera with the move of the AF frame (wpd_product_live_af_area_camera.hpp), on the same fake body ------------------------------
void PutWord(std::vector<unsigned char>& data, size_t offset, int value) {
    data[offset] = static_cast<unsigned char>((value >> 8) & 0xff);
    data[offset + 1] = static_cast<unsigned char>(value & 0xff);
}
// A frame with the 384-byte prefix and a JPEG-shaped body; the header says: picture 1280x852, AF frame 160x120 centred at (500, 300).
std::vector<unsigned char> AfPayload(int image_width = 1280) {
    std::vector<unsigned char> data(390, 0);
    data[384] = 0xff;
    data[385] = 0xd8;
    data[388] = 0xff;
    data[389] = 0xd9;
    PutWord(data, 12, image_width);
    PutWord(data, 14, 852);
    PutWord(data, 24, 160);
    PutWord(data, 26, 120);
    PutWord(data, 28, 500);
    PutWord(data, 30, 300);
    data[48] = 2;
    return data;
}

// One opened camera of a pair with the move of the AF frame, a fake body, its Live View started and decoded frames of 640x426 pixels.
struct AfRig {
    af_area_camera::ProductLiveCamera camera;
    FakeDevice* fake{};
    ComPtr<IPortableDevice> keep;
    AfRig(Pair& pair, const char* alias) : camera(pair.shared, alias, L"fake-body") {
        fake = new FakeDevice;
        keep.Attach(fake);
        camera.device = keep;
        camera.opened = true;
        camera.Send(BuildWpdLiveViewOperation(WpdLiveViewOperation::Start).Get());
        fake->sent.clear();
    }
    // The worker's turn of one frame, in the order of the core's loop, with the header of the frame read and the frame counted.
    bool Frame(int image_width = 1280) {
        camera.BetweenFrames();
        auto& turn = camera.FocusTurn();
        if (turn.Retired()) return false;
        if (turn.BeginFrame()) {
            turn.EndFrame(std::nullopt);
            return false;
        }
        camera.OnTransferEnded();
        Pixels decoded;
        decoded.width = 640;
        decoded.height = 426;
        const auto payload = AfPayload(image_width);
        camera.OnFrame(payload, decoded);
        {
            std::lock_guard lock(camera.mutex);
            ++camera.frames;
        }
        camera.OnFrameStored(std::nullopt);
        return true;
    }
    // A click as the entrance of the session takes it (ReserveProductLiveAfAreaOn on this camera). `mode` is the focus mode word that the camera
    // read before the click; what the body answers later is the worker's to judge.
    ProductLiveAfAreaPress Press(const ProductLiveAfAreaClick& click, Clock::time_point now = Clock::now(), DWORD mode = 0) {
        return ReserveProductLiveAfAreaOn(camera, mode, click, true, now);
    }
    // A click on the 640x426 picture of the newest frame. False when nothing was reserved.
    bool Move(std::uint32_t x, std::uint32_t y) { return Press(ProductLiveAfAreaClick{0, 640, 426, x, y}) == ProductLiveAfAreaPress::Reserved; }
    std::vector<Seen> Drives() const {
        std::vector<Seen> drives;
        for (const auto& seen : fake->sent) if (seen.what == "drive") drives.push_back(seen);
        return drives;
    }
    std::vector<std::string> Order() const {
        std::vector<std::string> order;
        for (const auto& seen : fake->sent)
            if (seen.what == "ready" || seen.what == "property" || seen.what == "drive") order.push_back(seen.what);
        return order;
    }
};
// The request of the development window for the position that a click at (x, y) of a 640x426 picture gives with the header of AfPayload.
Seen AfPreviewDrive(std::uint32_t x, std::uint32_t y) {
    D810AfHeader header;
    header.image_width = 1280;
    header.image_height = 852;
    header.frame_width = 160;
    header.frame_height = 120;
    const auto point = LiveAfPointFromClick(LiveAfRect{0, 0, 640, 426}, static_cast<int>(x), static_cast<int>(y), header);
    return point ? Read(BuildPreviewAfPointRequest(point->x, point->y).Get()) : Seen{};
}

// One move per click on the real send port: DeviceReady, the mode read, one request, DeviceReady. The request is the one that the
// development window sends for the same click. What the body answers decides the end, as in the development window.
void AfCameraMovesTheFrame() {
    // `order` is what the body saw. After a request the flow asks DeviceReady for the completion only when the body answered it (done or
    // refused); an answer that does not say whether the move was done, or a transport failure, ends the flow at the request.
    struct Case { Answer answer; LiveAfOutcome outcome; ProductLiveAfAreaEnd end; bool stops; const char* what; std::vector<std::string> order; };
    const Case cases[]{
        {Answer::Done, LiveAfOutcome::Placed, ProductLiveAfAreaEnd::Placed, false, "a done move is placed", {"ready", "property", "drive", "ready"}},
        {Answer::Refused, LiveAfOutcome::RefusedByBody, ProductLiveAfAreaEnd::Refused, false, "a refusal is shown and the pair runs on",
            {"ready", "property", "drive", "ready"}},
        {Answer::Unclear, LiveAfOutcome::Uncertain, ProductLiveAfAreaEnd::Uncertain, true, "an answer that does not say whether it was done",
            {"ready", "property", "drive"}},
        {Answer::Threw, LiveAfOutcome::Uncertain, ProductLiveAfAreaEnd::Uncertain, true, "a transport failure during the move",
            {"ready", "property", "drive"}}};
    for (const auto& c : cases) {
        Pair pair;
        AfRig a(pair, "CAM-A"), b(pair, "CAM-B");
        a.fake->answer = c.answer;
        check(a.Frame() && b.Frame() && a.Move(320, 213), "a click on the newest frame of CAM-A is reserved");
        check(a.camera.FocusTurn().View(Clock::now()).af_area, "the reservation is a move");
        a.Frame();   // BetweenFrames runs the move; the frame follows unless the pair stopped
        const auto kept = a.camera.AfAreaView();
        check(a.Drives().size() == 1 && a.Drives().front() == AfPreviewDrive(320, 213), "one request, and it is the development window's");
        check(a.Order() == c.order, c.what);
        check(kept.end == c.end && kept.result && kept.result->outcome == c.outcome, c.what);
        // The red mark of the click stays only while the move is placed (the development window forgets it for every other outcome).
        check(kept.request.has_value() == (c.outcome == LiveAfOutcome::Placed) && ProductLiveAfAreaRequestShown(kept, false) == (c.outcome == LiveAfOutcome::Placed),
            "the red mark stays exactly when the move was placed");
        check(pair.stop_flag.load() == c.stops && a.camera.failed.load() == c.stops && a.camera.FocusTurn().Retired() == c.stops,
            "only a result that is not known stops the pair, fails the camera and retires its turn");
        check(!b.camera.FocusTurn().Retired() && !b.camera.failed.load(), "the other camera is not touched");
        check(a.camera.FocusTurn().AfAreaRefused() == (c.answer == Answer::Refused), "a refusal of the body is recorded");
        if (c.stops) {
            std::lock_guard lock(a.camera.mutex);
            check(a.camera.failure_status == LiveAfResultText(LiveAfResult{LiveAfOutcome::Uncertain}), "the camera says that the result is not known");
        } else {
            check(!a.camera.FocusTurn().Busy(), "the place is free again");
            const auto before = a.Drives().size();
            if (c.answer == Answer::Refused) {
                // The camera that refused takes no more moves of the AF frame until its Live View starts again; the other camera does.
                check(a.camera.FocusTurn().View(Clock::now()).af_refused, "the turn says that the camera refused");
                check(a.Press(ProductLiveAfAreaClick{0, 640, 426, 100, 100}) == ProductLiveAfAreaPress::Refused, "after a refusal the next click is not taken");
                a.Frame();
                check(a.Drives().size() == before && !a.camera.FocusTurn().Busy(), "and nothing is sent for it");
                check(a.camera.AfAreaView().notice.empty(), "and nothing is said or marked for it");
                const auto other_before = b.Drives().size();
                check(b.Move(100, 100) && b.Frame() && b.Drives().size() == other_before + 1, "the other camera takes its click and sends it");
                Pair pair_again;
                AfRig again(pair_again, "CAM-A");
                check(again.Frame() && again.Move(100, 100) && again.Frame() && again.Drives().size() == 1, "a camera of a new Live View takes and sends it again");
            } else {
                check(a.Move(100, 100) && a.Frame() && a.Drives().size() == before + 1, "the next click is taken and sent");
            }
        }
        if (c.stops) check(!a.Move(5, 5), "a retired turn takes no move");
        a.camera.BetweenFrames();
        check(a.Drives().size() == (c.stops || c.answer == Answer::Refused ? 1U : 2U), "a result that is not known, or a refusal, sends nothing again");
    }
}

// Manual focus and every other mode that is not AF-S or AF-F: nothing is sent, and the end says so.
void AfCameraSendsNothingInManualFocus() {
    for (const int mode : {3, 4, 1, 99}) {
        Pair pair;
        AfRig a(pair, "CAM-A");
        a.fake->mode = static_cast<unsigned char>(mode);
        check(a.Frame() && a.Move(320, 213), "reserved");
        check(a.Frame(), "the frame follows");
        const auto kept = a.camera.AfAreaView();
        check(a.Drives().empty() && a.Order() == std::vector<std::string>{"ready", "property"}, "no request in a mode that is not AF-S or AF-F");
        check(kept.end == ProductLiveAfAreaEnd::NotSent && kept.result && kept.result->outcome == LiveAfOutcome::Blocked, "blocked");
        check(!kept.request && !ProductLiveAfAreaRequestShown(kept, false), "a move that was blocked leaves no red mark");
        check(!pair.stop_flag.load() && !a.camera.failed.load() && !a.camera.FocusTurn().Busy(), "the pair runs on");
    }
}

// The move and the focus press share one place, a focus press still drives through its own entrance, and the AF frame command goes through
// no other port.
void AfCameraKeepsFocusAndPorts() {
    Pair pair;
    AfRig a(pair, "CAM-A");
    check(a.Frame() && a.Move(320, 213), "a move is reserved");
    check(!a.camera.FocusTurn().Reserve(LiveFocusAction::AutoFocus, false, false, Clock::now()) && !a.Move(1, 1), "nothing is reserved behind it");
    check(a.Frame() && a.Drives().size() == 1, "it runs");
    check(a.camera.FocusTurn().Reserve(LiveFocusAction::AutoFocus, false, false, Clock::now()), "a focus press");
    check(!a.Move(1, 1), "no move behind a press");
    check(a.Frame() && a.Drives().size() == 2 && a.Drives().back() == PreviewDrive(LiveFocusAction::AutoFocus), "a press still drives through its own entrance");
    // No other port: the ordinary send port, a move without a reservation, and a move through the entrance of a press.
    bool threw = false;
    try { a.camera.Send(BuildLiveAfAreaRequest(1, 1).Get()); } catch (const std::runtime_error&) { threw = true; }
    check(threw && a.Drives().size() == 2, "the ordinary send port refuses the request of a move");
    threw = false;
    try { a.camera.Send(BuildLiveAfAreaRequest(1, 1).Get(), &a.camera.FocusTurn(), true); } catch (...) { threw = true; }
    check(threw && a.Drives().size() == 2, "a move without a reservation is refused");
    check(a.Move(320, 213), "reserved again");
    threw = false;
    try { a.camera.Send(BuildLiveAfAreaRequest(1, 1).Get(), &a.camera.FocusTurn(), false); } catch (...) { threw = true; }
    check(threw && a.Drives().size() == 2, "the entrance of a press does not take a move");
}

// What the camera keeps of the header words: the newest frame with its number, picture size and header; a header that does not fit the
// picture is unknown, and a click on it is taken as an unknown position (nothing is reserved).
void AfCameraKeepsTheHeaderWords() {
    Pair pair;
    AfRig a(pair, "CAM-A");
    for (int i = 0; i < 10; ++i) check(a.Frame(), "a frame");
    const auto kept = a.camera.AfAreaView();
    check(kept.newest && kept.newest->number == 10 && kept.newest->width == 640 && kept.newest->height == 426, "the newest frame with its number and size");
    check(kept.frame && kept.frame->center_x == 500 && kept.frame->center_y == 300 && kept.frame->frame_width == 160 && kept.frame->image_width == 1280,
        "the words of the header");
    const auto bounds = a.camera.AfAreaBounds();
    check(bounds && bounds->width == 1280 && bounds->height == 852 && LiveAfBoundsUsable(bounds, Clock::now()), "the space of the newest header");
    check(a.Frame(600), "a frame whose header does not fit its picture");   // 600x852 against 640x426: another aspect ratio
    const auto unknown = a.camera.AfAreaView();
    check(!unknown.frame && unknown.reject == D810AfReject::AspectMismatch && !a.camera.AfAreaBounds(), "is unknown, and gives no space");
    check(unknown.newest && !unknown.newest->header && a.Press(ProductLiveAfAreaClick{0, 640, 426, 10, 10}) == ProductLiveAfAreaPress::NotSent &&
        a.camera.AfAreaView().notice == LiveAfHeaderUnknownText() && !a.camera.FocusTurn().Busy() && a.Drives().empty(),
        "a click on it is taken as an unknown position, with the development window's sentence, and nothing is reserved");
    check(a.Frame() && a.Move(10, 10), "the next frame with a usable header is clicked again");
}

// The development window's answer when the header is old or the space is not the click's: the shared flow finds the space unusable and sends
// nothing. The sentence is what the operator screen says for the same state.
std::wstring DevelopmentNotSentSentence(const LiveAfBounds& bounds) {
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
        check(false, "the development window sends nothing for an old header or another space");
        return {E_FAIL, nullptr};
    };
    const auto result = RunPreviewAfPoint(LiveAfPoint{600, 400, 1280, 852}, hooks);
    check(result.outcome == LiveAfOutcome::NotSent, "the development window's flow ends not sent");
    return LiveAfResultText(result);
}

// A click is converted with the newest header of the camera, whatever frame it names, as the development window converts it. The headers of the
// first three frames differ from the newest, and the frame numbers named are old, dropped, newer than any, or absurd.
void AfCameraClickUsesTheNewestFrame() {
    for (const std::uint32_t number : {0U, 1U, 2U, 3U, 4U, 12U, 13U, 4000000000U}) {
        Pair pair;
        AfRig a(pair, "CAM-A");
        for (int i = 0; i < 3; ++i) check(a.Frame(1290), "an early frame with another header");
        for (int i = 0; i < 9; ++i) check(a.Frame(), "a frame");
        check(a.Press(ProductLiveAfAreaClick{number, 640, 426, 320, 213}) == ProductLiveAfAreaPress::Reserved, "reserved, whatever frame it names");
        check(a.camera.FocusTurn().View(Clock::now()).af_area && a.camera.AfAreaView().request.has_value(), "a move is reserved and its red mark is set");
        check(a.Frame(), "the move runs between two frames");
        check(a.Drives().size() == 1 && a.Drives().front() == AfPreviewDrive(320, 213), "one request, and it is the development window's for the newest header");
        check(a.Order() == std::vector<std::string>{"ready", "property", "drive", "ready"}, "the order on the body");
        const auto kept = a.camera.AfAreaView();
        check(kept.end == ProductLiveAfAreaEnd::Placed && kept.request.has_value() && ProductLiveAfAreaRequestShown(kept, false), "placed, and the red mark stays");
    }
}

// A click that is taken and sends nothing: the header is older than two seconds, the picture is not the newest frame's, or the position is
// unknown. The sentence is the development window's; nothing is reserved; the body sees nothing; a mark of an earlier move is forgotten for the
// first two (the window forgets it when the move does not end placed) and left for the third.
void AfCameraClickThatSendsNothing() {
    const auto old_sentence = DevelopmentNotSentSentence(LiveAfBounds{1280, 852, LiveAfClock::now() - std::chrono::seconds(3)});
    const auto changed_sentence = DevelopmentNotSentSentence(LiveAfBounds{1024, 852, LiveAfClock::now()});
    check(!old_sentence.empty() && old_sentence == changed_sentence, "the development window says the same for both");
    Pair pair;
    AfRig a(pair, "CAM-A");
    check(a.Frame() && a.Move(320, 213) && a.Frame(), "a first move, placed");
    check(a.Drives().size() == 1 && a.camera.AfAreaView().request.has_value(), "its red mark stays");
    {   // The newest header is older than two seconds.
        const auto later = Clock::now() + std::chrono::seconds(3);
        check(a.Press(ProductLiveAfAreaClick{0, 640, 426, 100, 100}, later) == ProductLiveAfAreaPress::NotSent, "taken, not sent");
        const auto kept = a.camera.AfAreaView();
        check(kept.notice == old_sentence && !kept.request && !a.camera.FocusTurn().Busy(), "the window's sentence, the mark is forgotten, nothing is reserved");
    }
    check(a.Frame() && a.Move(320, 213) && a.Frame() && a.Drives().size() == 2, "the next click is taken and sent");
    check(a.camera.AfAreaView().notice.empty() && a.camera.AfAreaView().request.has_value(), "the sentence of the click before is gone, the new mark is set");
    const auto seen_by_the_body = a.fake->sent.size();
    {   // The picture is not the size of the newest frame's JPEG.
        for (const auto& size : {std::pair<std::uint32_t, std::uint32_t>(639, 426), std::pair<std::uint32_t, std::uint32_t>(640, 425),
                 std::pair<std::uint32_t, std::uint32_t>(1280, 852)}) {
            check(a.Press(ProductLiveAfAreaClick{0, size.first, size.second, 10, 10}) == ProductLiveAfAreaPress::NotSent, "taken, not sent");
            const auto kept = a.camera.AfAreaView();
            check(kept.notice == changed_sentence && !kept.request && !a.camera.FocusTurn().Busy(), "the window's sentence, nothing is reserved");
        }
    }
    // One whole frame turn of the worker (BetweenFrames takes the lane for the frame and the frame gives it back). BetweenFrames alone
    // would leave the lane taken, and a second BetweenFrames would then wait for it for ever.
    check(a.Frame(), "a frame turn passes");
    check(a.Drives().size() == 2 && a.fake->sent.size() == seen_by_the_body, "nothing more reached the body");
    check(a.Frame() && a.Move(320, 213) && a.Frame() && a.Drives().size() == 3, "a click that can be taken is still taken afterwards");
    {   // The position is unknown: the mark of the move before stays.
        check(a.Frame(600), "a frame whose header is unusable");
        const auto before = a.camera.AfAreaView();
        check(a.Press(ProductLiveAfAreaClick{0, 640, 426, 10, 10}) == ProductLiveAfAreaPress::NotSent, "taken, not sent");
        const auto kept = a.camera.AfAreaView();
        check(kept.notice == LiveAfHeaderUnknownText() && kept.request.has_value() == before.request.has_value() && !a.camera.FocusTurn().Busy(),
            "the window's sentence for an unknown position, nothing is reserved");
        check(a.Drives().size() == 3, "and nothing is sent");
    }
}

// A click that cannot be taken changes nothing: a mode that is not AF-S or AF-F, a pixel outside the picture, a move already reserved.
void AfCameraClickThatCannotBeTaken() {
    Pair pair;
    AfRig a(pair, "CAM-A");
    check(a.Frame(), "a frame");
    for (const DWORD mode : {3U, 4U, 1U, 99U, 0xffffffffU}) {
        check(a.Press(ProductLiveAfAreaClick{0, 640, 426, 10, 10}, Clock::now(), mode) == ProductLiveAfAreaPress::Refused, "manual focus and other modes are refused");
    }
    check(a.Press(ProductLiveAfAreaClick{0, 640, 426, 640, 10}) == ProductLiveAfAreaPress::Refused &&
        a.Press(ProductLiveAfAreaClick{0, 640, 426, 10, 426}) == ProductLiveAfAreaPress::Refused, "a pixel outside the picture is refused");
    {
        const auto kept = a.camera.AfAreaView();
        check(!kept.request && kept.notice.empty() && !a.camera.FocusTurn().Busy(), "none of them changed anything");
    }
    check(a.Move(10, 10), "a move");
    const auto first = a.camera.AfAreaView();
    check(a.Press(ProductLiveAfAreaClick{0, 640, 426, 600, 400}) == ProductLiveAfAreaPress::Refused, "no second move behind it");
    const auto second = a.camera.AfAreaView();
    check(first.request && second.request && first.request->x == second.request->x && first.request->at == second.request->at,
        "the mark of the move that is reserved is the one that stays");
    // A move that was dropped before it ran shows no red mark: its transfer failed.
    Pair other_pair;
    AfRig b(other_pair, "CAM-A");
    check(b.Frame(), "a frame");
    check(b.camera.FocusTurn().BeginFrame(), "a frame transfer is under way");
    check(b.Move(10, 10), "a move during the transfer waits for its END");
    b.camera.FocusTurn().EndFrame(std::nullopt);
    const auto dropped = b.camera.AfAreaView();
    check(dropped.request.has_value() && !dropped.end && !ProductLiveAfAreaRequestShown(dropped, b.camera.FocusTurn().View(Clock::now()).af_area),
        "a move that the failed transfer dropped shows no red mark");
    check(b.Drives().empty(), "and nothing was sent");
}
} // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    AfCameraMovesTheFrame();
    AfCameraClickUsesTheNewestFrame();
    AfCameraClickThatSendsNothing();
    AfCameraClickThatCannotBeTaken();
    AfCameraSendsNothingInManualFocus();
    AfCameraKeepsFocusAndPorts();
    AfCameraKeepsTheHeaderWords();
    DevelopmentWindowAndOperatorScreenAgree();
    ModesAndOrder();
    NoPressBeforeTheFirstFrameOrTwice();
    PressDuringTheDecode();
    PressDuringATransfer();
    ExpiredPress();
    StopAndSend();
    AnswersOfTheBody();
    NothingSentBeforeTheDrive();
    SpentAndBound();
    std::cout << "wpd_product_live_focus_camera_tests: " << (checks - failures) << "/" << checks << " checks passed\n";
    CoUninitialize();
    return failures == 0 ? 0 : 1;
}
