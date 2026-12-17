// The camera settings write of the Agent (#351, #416): the settings screen of the development preview behind the boundary of
// wpd_agent_settings_write.hpp. Built only in the dedicated build (A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE); the standard Agent builds
// wpd_agent_settings_write_disabled.cpp instead and has none of this.
//
// This file makes no sentence, holds no table of items or values and decides nothing about a write: the screen, its panel, the Live hold of
// the panel, the 23 controls and every line around them are the shared parts the development preview calls too. Here are only the opening
// of a registered camera (by its identity, as the recording destination preparation finds its cameras), the record in the folder both
// programs share, and the copy of the screen's state into the pipe's own types. A press names a camera, an item, the place of an entry in
// the list the Agent showed and the serial it saw; the value is taken back from the Agent's own read.
//
// The boundary is built by MakeWpdAgentSettingsWriteOver over a record and a way to open the cameras that are given to it. The factory
// MakeWpdAgentSettingsWrite is its only caller in the Agent and the only place that opens the record in the settings folder and finds the
// registered cameras.
#include "a0/phase0/experimental/d810_settings_write_screen.hpp"
#include "a0/phase0/experimental/wpd_agent_settings_write.hpp"
#include "a0/phase0/experimental/wpd_attached_d810s.hpp"
#include "a0/phase0/experimental/wpd_settings_write_camera_access.hpp"
#include "a0/phase0/hardware_process_lease.hpp"

#include <algorithm>
#include <atomic>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>

namespace a0::phase0::experimental {
namespace {

using Clock = WpdAgentSettingsWriteBoundary::Clock;
using Conditions = WpdAgentSettingsWriteConditions;
using Microsoft::WRL::ComPtr;

// The longest write (a plan of picked values, ADR-0038 stage C (h)).
constexpr std::chrono::seconds kLongestWrite{120};

std::string Utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string out(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length, nullptr, nullptr);
    return out;
}

std::wstring Wide(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length);
    return out;
}

// When the record folder cannot be resolved there is no record: nothing can be written and capture is held (as in the preview).
class UnavailableJournal final : public D810SettingsJournal {
public:
    bool Append(const std::string&) override { return false; }
    D810TextFile Read() const override { return {}; }
};

// What the opening of a camera and the screen's worker share. The factory makes one for the access of the registered cameras (which also
// reads the identity and the registration); the boundary of MakeWpdAgentSettingsWriteOver makes one for its own use, without them.
struct Shared {
    Clock::time_point expires;
    std::function<bool()> parent_alive;
    std::function<std::string(IPortableDevice*)> read_identity;
    WpdAgentSettingsWriteRegistration read_registration;
    std::function<void(std::string_view)> log;
    // A device opened to read its identity could not be closed: the lease must be kept (the process ends without releasing it).
    std::atomic<bool> unconfirmed{false};

    void Say(const std::string& line) const {
        if (log) log(line);
    }
    bool MayContinue() const { return Clock::now() < expires && parent_alive && parent_alive(); }
};

ComPtr<IPortableDevice> OpenDevice(const std::wstring& id, DWORD access) {
    ComPtr<IPortableDevice> device;
    if (CoCreateInstance(CLSID_PortableDeviceFTM, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&device)) != S_OK)
        throw std::runtime_error("device");
    ComPtr<IPortableDeviceValues> client;
    if (CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&client)) != S_OK)
        throw std::runtime_error("client");
    if (client->SetStringValue(WPD_CLIENT_NAME, L"A0 WPD Camera Agent") != S_OK ||
        client->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 0) != S_OK ||
        client->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 1) != S_OK ||
        client->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0) != S_OK ||
        client->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS, access) != S_OK ||
        client->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION) != S_OK)
        throw std::runtime_error("client values");
    if (device->Open(id.c_str(), client.Get()) != S_OK) throw std::runtime_error("open");
    return device;
}

// D810SettingsCameraAccess for one operation of the screen. The ids of the two cameras are looked for on the first Open (on the
// screen's worker, not on the session's thread): each attached D810 is opened for reading only, its identity is compared with the
// registration of the Agent and the device is closed again. The shared opening (WpdSettingsWriteCameraAccess) then opens a camera for
// reading and writing and checks its identity once more before anything is handed out.
class AgentCameraAccess final : public D810SettingsCameraAccess {
public:
    explicit AgentCameraAccess(std::shared_ptr<Shared> shared) : shared_(std::move(shared)) {}

    D810OpenedCamera Open(D810Camera camera) override {
        if (!resolved_) Resolve();
        return inner_ ? inner_->Open(camera) : D810OpenedCamera{};
    }
    bool Close(D810Camera camera) override { return inner_ && inner_->Close(camera); }

private:
    void Resolve() {
        resolved_ = true;
        try {
            const auto registration = shared_->read_registration();
            if (!registration || (*registration)[0].empty() || (*registration)[1].empty() || (*registration)[0] == (*registration)[1]) {
                shared_->Say("settings_write_registration_unavailable=1 setting_writes=0");
                return;
            }
            const auto candidates = FindAttachedD810s();
            std::array<std::wstring, 2> ids;
            for (const auto& candidate : candidates) {
                if (!shared_->MayContinue()) return;
                std::string identity;
                ComPtr<IPortableDevice> device;
                try {
                    device = OpenDevice(candidate, GENERIC_READ);
                } catch (const std::exception&) {
                    shared_->Say("settings_write_discovery_open_failed=1 setting_writes=0");
                    return;
                }
                try {
                    identity = shared_->read_identity(device.Get());
                } catch (const std::exception&) {
                    identity.clear();
                }
                if (device->Close() != S_OK) {
                    shared_->unconfirmed.store(true);
                    shared_->Say("settings_write_discovery_close_unconfirmed=1 setting_writes=0");
                    return;
                }
                const std::size_t index = identity.empty() ? 2U : identity == (*registration)[0] ? 0U : identity == (*registration)[1] ? 1U : 2U;
                if (index > 1U) continue;
                if (!ids[index].empty()) {
                    shared_->Say("settings_write_registered_camera_twice=1 setting_writes=0");
                    return;
                }
                ids[index] = candidate;
            }
            if (ids[0].empty() || ids[1].empty()) {
                shared_->Say("settings_write_registered_camera_missing=1 setting_writes=0");
                return;
            }
            const auto shared = shared_;
            const auto registered = *registration;
            inner_ = std::make_unique<WpdSettingsWriteCameraAccess>(std::move(ids),
                WpdSettingsWriteCameraHost{
                    [shared](const std::wstring& id) { return shared->MayContinue() ? OpenDevice(id, GENERIC_READ | GENERIC_WRITE) : ComPtr<IPortableDevice>{}; },
                    [shared, registered](IPortableDevice* device, D810Camera camera) {
                        const auto again = shared->read_registration();
                        const auto& expected = registered[static_cast<std::size_t>(camera)];
                        return again && *again == registered && !expected.empty() && shared->read_identity(device) == expected;
                    },
                    [shared](const std::string& line) { shared->Say(line); }});
        } catch (const std::exception&) {
            inner_.reset();
            shared_->Say("settings_write_registration_failed=1 setting_writes=0");
        }
    }

    std::shared_ptr<Shared> shared_;
    bool resolved_{};
    std::unique_ptr<WpdSettingsWriteCameraAccess> inner_;
};

std::optional<D810Camera> CameraOfAlias(const std::string& alias) {
    if (alias == "CAM-A") return D810Camera::A;
    if (alias == "CAM-B") return D810Camera::B;
    return std::nullopt;
}

WpdAgentV3CameraSettingsControlState Pipe(const D810ControlState& state) { return {state.shown, state.enabled}; }

// Press, State and Panel turn the pipe's enums and the screen's into each other by number (static_cast). The two orders are fixed to each
// other here, item by item up to the last item and with the number of items, so that an item added to or moved in either of them stops
// the build instead of turning a press, a step or a row into another one.
template <typename Enum>
constexpr std::size_t EnumNumber(Enum value) {
    return static_cast<std::size_t>(value);
}
using PipeItem = WpdAgentV3CameraSettingsItem;
using PipeStep = WpdAgentV3CameraSettingsStep;
using PipeRow = WpdAgentV3CameraSettingsRowItem;
using ScreenStep = D810WriteScreenStep;
// The item of a press (Press): WpdAgentV3CameraSettingsItem to D810ChoiceItem.
static_assert(EnumNumber(PipeItem::Iso) == EnumNumber(D810ChoiceItem::Iso), "item order: Iso");
static_assert(EnumNumber(PipeItem::ShutterSpeed) == EnumNumber(D810ChoiceItem::ShutterSpeed), "item order: ShutterSpeed");
static_assert(EnumNumber(PipeItem::Aperture) == EnumNumber(D810ChoiceItem::Aperture), "item order: Aperture");
static_assert(EnumNumber(PipeItem::WhiteBalance) == EnumNumber(D810ChoiceItem::WhiteBalance), "item order: WhiteBalance");
static_assert(EnumNumber(PipeItem::Metering) == EnumNumber(D810ChoiceItem::Metering), "item order: Metering");
static_assert(EnumNumber(PipeItem::Metering) + 1U == kD810ChoiceItemCount, "item order: Metering is the last item");
static_assert(kWpdAgentV3CameraSettingsItemNames.size() == kD810ChoiceItemCount, "item order: the number of items");
// The step of the screen (State): D810WriteScreenStep to WpdAgentV3CameraSettingsStep.
static_assert(EnumNumber(ScreenStep::Idle) == EnumNumber(PipeStep::Idle), "step order: Idle");
static_assert(EnumNumber(ScreenStep::ReadingForPlan) == EnumNumber(PipeStep::ReadingForPlan), "step order: ReadingForPlan");
static_assert(EnumNumber(ScreenStep::Confirming) == EnumNumber(PipeStep::Confirming), "step order: Confirming");
static_assert(EnumNumber(ScreenStep::Writing) == EnumNumber(PipeStep::Writing), "step order: Writing");
static_assert(EnumNumber(ScreenStep::Rereading) == EnumNumber(PipeStep::Rereading), "step order: Rereading");
static_assert(EnumNumber(ScreenStep::ReadingForPanel) == EnumNumber(PipeStep::ReadingForPanel), "step order: ReadingForPanel");
static_assert(EnumNumber(ScreenStep::ReadingForChosen) == EnumNumber(PipeStep::ReadingForChosen), "step order: ReadingForChosen");
static_assert(EnumNumber(PipeStep::ReadingForChosen) + 1U == kWpdAgentV3CameraSettingsStepNames.size(), "step order: the last step");
// The rows of the panel (Panel): the place of a row in the screen's PanelRows to WpdAgentV3CameraSettingsRowItem. PanelRows puts the two
// rows that are only read first (exposure mode, then ISO auto control), then the five that may be picked in the order of kD810ChoiceItems.
constexpr std::size_t kReadOnlyPanelRows = 2;
static_assert(EnumNumber(PipeRow::ExposureMode) == 0U, "row order: ExposureMode");
static_assert(EnumNumber(PipeRow::IsoAuto) == 1U, "row order: IsoAuto");
static_assert(EnumNumber(PipeRow::Iso) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::Iso), "row order: Iso");
static_assert(EnumNumber(PipeRow::ShutterSpeed) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::ShutterSpeed), "row order: ShutterSpeed");
static_assert(EnumNumber(PipeRow::Aperture) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::Aperture), "row order: Aperture");
static_assert(EnumNumber(PipeRow::WhiteBalance) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::WhiteBalance), "row order: WhiteBalance");
static_assert(EnumNumber(PipeRow::Metering) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::Metering), "row order: Metering");
static_assert(EnumNumber(PipeRow::Metering) + 1U == kReadOnlyPanelRows + kD810ChoiceItemCount, "row order: Metering is the last row");
static_assert(kWpdAgentV3CameraSettingsRowItemNames.size() == kReadOnlyPanelRows + kD810ChoiceItemCount, "row order: the number of rows");

// The screen, its record and the Live hold of its panel, behind the functions of the boundary.
class Impl {
public:
    Impl(std::shared_ptr<Shared> shared, D810SettingsJournal& journal, std::function<std::unique_ptr<D810SettingsCameraAccess>()> access,
        WpdAgentSettingsWriteExtras extras)
        : shared_(std::move(shared)), extras_(std::move(extras)) {
        controller_ = std::make_unique<D810SettingsWriteController>(journal, owner_);
        D810SettingsWriteScreen::Options options;
        options.log = [shared = shared_](const std::string& line) { shared->Say(line); };
        screen_ = std::make_unique<D810SettingsWriteScreen>(*controller_, std::move(access), std::move(options));
        const auto& status = screen_->Status();
        shared_->Say("settings_write_screen=1 enabled_rows=" + std::to_string(status.enabled_rows) + " " + D810StageMark(controller_->Table()) +
            " capture_block=" + D810CaptureBlockToken(status.block) + " capture_allowed=" + std::to_string(status.capture_allowed) +
            " setting_writes=0");
        // A block left by an earlier run (not confirmed, mismatch, unknown) holds capture from the start, and the line says so.
        if (!status.capture_allowed) SetNotice(D810CaptureBlockText(status.block, status.chosen_history, status.history_damaged));
    }

    WpdAgentV3CameraSettings State(const Conditions& cond) {
        const auto host = Host(cond);
        auto controls = D810SettingsControls(*screen_, live_, host, /*confirm_drawn=*/true);
        // A capture takes no settings press (Press refuses every one first), and the session marks a recording destination preparation the same
        // way, as it holds both cameras: the control that closes the panel is then not pressable.
        if (cond.capture_running) controls.panel_close.enabled = false;
        WpdAgentV3CameraSettings out;
        out.step = static_cast<WpdAgentV3CameraSettingsStep>(screen_->Step());
        out.busy = IsWpdAgentV3CameraSettingsBusyStep(out.step);
        out.capture_held = !screen_->Status().capture_allowed;
        // The offer is led by the way out exactly when the control that closes the panel is sent as pressable: it is the reason the control that
        // returns to the preparation gives (that control is the operator app's; the development window has none).
        out.offer = Utf8(D810OfferWithLeaveHold(screen_->OfferText(host.ready), controls.panel_close.Pressable(), controls.panel_close_label));
        out.notice = Utf8(notice_);
        out.stop_notice = Utf8(stop_notice_);
        const auto button = [](WpdAgentV3CameraSettingsControl control, const std::wstring& label, const D810ControlState& state) {
            return WpdAgentV3CameraSettingsButton{control, Utf8(label), Pipe(state)};
        };
        using Control = WpdAgentV3CameraSettingsControl;
        out.controls = {button(Control::OpenPanel, kD810PanelOpenLabel, controls.panel_open),
            button(Control::ClosePanel, controls.panel_close_label, controls.panel_close),
            button(Control::CancelPicks, kD810PanelCancelLabel, controls.panel_cancel),
            button(Control::PlanPicks, controls.panel_write_label, controls.panel_write),
            button(Control::CopyAToB, kD810CopyButtonLabel, controls.copy),
            button(Control::Reread, kD810RereadButtonLabel, controls.reread),
            button(Control::ConfirmWrite, kD810ConfirmButtonLabel, controls.confirm),
            button(Control::DiscardPlan, kD810DiscardButtonLabel, controls.discard)};
        if (screen_->PanelOpen() && screen_->Panel() && screen_->PanelSerial() >= 1U && screen_->PanelSerial() <= kWpdAgentV3MaxCounter)
            out.panel = Panel(controls, cond);
        if (const auto* view = screen_->View(); view && screen_->ViewSerial() >= 1U && screen_->ViewSerial() <= kWpdAgentV3MaxCounter) {
            WpdAgentV3CameraSettingsView shown;
            shown.serial = static_cast<std::uint32_t>(screen_->ViewSerial());
            shown.title = Utf8(view->title);
            for (const auto& line : view->lines) shown.lines.push_back(Utf8(line));
            shown.confirmation = view->confirmation;
            out.view = std::move(shown);
        }
        return out;
    }

    WpdAgentSettingsWritePress Press(const WpdAgentV3Request& request, const Conditions& cond, Clock::time_point now) {
        using Action = WpdAgentV3CameraSettingsAction;
        using Code = WpdAgentV3PressCode;
        WpdAgentSettingsWritePress out;
        const auto refuse = [&out](Code code) {
            out.refusal = code;
            return out;
        };
        // The refusals, in this order; the codes are the ones a settings press may carry.
        if (cond.capture_running) return refuse(Code::CaptureRunning);
        switch (request.settings_action) {
        case Action::Pick:
        case Action::PickSameAsA:
        case Action::CancelPicks:
        case Action::PlanPicks:
            if (!screen_->PanelOpen() || screen_->PanelSerial() != request.seen_panel_serial) return refuse(Code::SeenSerialChanged);
            break;
        case Action::ConfirmWrite:
            // A confirmation that stands must be the one the operator saw. With none standing there is nothing to confirm: the press is
            // taken and the line says what the screen says for a confirm it cannot take, as the preview's does.
            if (screen_->ConfirmationShown() && screen_->ViewSerial() != request.seen_view_serial) return refuse(Code::SeenSerialChanged);
            break;
        case Action::DiscardPlan:
            // The same as a confirm: only a confirmation that stands must be the one the operator saw. With none standing the press is
            // taken, the screen's discard does nothing, and the line is the screen's status line, as the preview's discard button.
            if (screen_->ConfirmationShown() && screen_->ViewSerial() != request.seen_view_serial) return refuse(Code::SeenSerialChanged);
            break;
        default: break;
        }
        switch (request.settings_action) {
        case Action::CopyAToB:
        case Action::Reread:
        case Action::PlanPicks:
        case Action::ConfirmWrite:
            if (!cond.live_stopped_and_closed) return refuse(Code::LiveRunning);
            break;
        default: break;
        }
        if (request.settings_action == Action::CopyAToB || request.settings_action == Action::PlanPicks) {
            // The record is read again for this refusal only (the screen's own requests read it again when they run, as in the preview).
            if (!screen_->Busy()) screen_->Refresh();
            const auto block = screen_->Status().block;
            if (block == D810CaptureBlock::Unknown || block == D810CaptureBlock::Unconfirmed || block == D810CaptureBlock::Unreadable)
                return refuse(Code::SettingsWriteHold);
        }

        auto host = Host(cond);
        const bool ready = host.ready;
        const auto camera = CameraOfAlias(request.camera_alias);
        const auto item = static_cast<D810ChoiceItem>(request.settings_item);
        switch (request.settings_action) {
        case Action::OpenPanel: {
            const auto press = live_.PressOpen(*screen_, host);
            if (press.action == D810SettingsPanelLiveHold::OpenAction::ReadNow) {
                screen_->RequestPanelOpen(ready);
                SetNotice(screen_->OfferText(ready));
            } else if (press.action == D810SettingsPanelLiveHold::OpenAction::StopLive) {
                out.live = WpdAgentSettingsWriteLive::StopLive;
            } else {
                SetNotice(press.text);
            }
            break;
        }
        case Action::ClosePanel: {
            const auto press = live_.PressClose(*screen_, host);
            if (press.action == D810SettingsPanelLiveHold::CloseAction::RestartLive) {
                shared_->Say(press.log);
                out.live = WpdAgentSettingsWriteLive::StartLive;
                SetNotice(press.said);
            } else if (press.action == D810SettingsPanelLiveHold::CloseAction::LiveStays) {
                SetNotice(press.text);
            }
            break;
        }
        case Action::Pick: {
            const bool accepted = camera && D810PanelPickEntry(*screen_, *camera, item, request.settings_entry);
            if (camera) shared_->Say(D810PanelPickLog(*camera, item, accepted));
            SetNotice(screen_->PanelSummaryText());
            break;
        }
        case Action::PickSameAsA: {
            const bool accepted = screen_->PanelPickSameAsA(item);
            shared_->Say(D810PanelSameAsALog(item, accepted));
            SetNotice(screen_->PanelSummaryText());
            break;
        }
        case Action::CancelPicks: {
            const auto dropped = screen_->PanelCancelAll();
            SetNotice(D810PanelCancelText(dropped, *screen_));
            break;
        }
        case Action::PlanPicks:
            SetNotice(screen_->RequestChosen(ready) ? screen_->OfferText(ready) : screen_->ChosenOfferText(ready));
            break;
        case Action::CopyAToB:
            screen_->RequestCopy(ready);
            SetNotice(screen_->OfferText(ready));
            break;
        case Action::ConfirmWrite:
            SetNotice(screen_->ConfirmShownPlan(ready) ? D810ConfirmStartedText(*screen_, ready) : D810StatusOrOfferText(*screen_, ready));
            break;
        case Action::DiscardPlan:
            screen_->DiscardPlan();
            SetNotice(screen_->StatusLine());
            break;
        case Action::Reread:
            if (screen_->PanelOpen() ? screen_->RequestPanelReread(ready) : screen_->RequestReread(ready)) SetNotice(screen_->OfferText(ready));
            break;
        }
        (void)now;
        return out;
    }

    // The session sent the Live stop the panel asked for and it was taken.
    void LiveStopTaken(Clock::time_point now) {
        live_.LiveStopTaken(now);
        SetNotice(D810SettingsPanelLiveHold::kLiveStopNotice);
        shared_->Say(D810SettingsPanelLiveHold::kLiveStopLog);
    }

    // Every tick, in the order of the preview's timer: stop when closing, take a finished result, follow the Live the panel stopped.
    void Advance(const Conditions& cond, Clock::time_point now) {
        auto& screen = *screen_;
        if (cond.closing) screen.Stop();
        if (screen.Poll()) {
            SetNotice(screen.StatusLineWithoutStop(), screen.StatusLineStop());
        } else if (!screen.Busy() && ++refresh_ticks_ >= 40U) {
            refresh_ticks_ = 0;
            screen.Refresh();
        }
        const auto host = Host(cond);
        const auto pending = live_.PendingTick(screen, host, now);
        if (pending.step == D810SettingsPanelLiveHold::PendingStep::GaveUp) {
            SetNotice(pending.text);
            shared_->Say(pending.log);
        } else if (pending.step == D810SettingsPanelLiveHold::PendingStep::ReadNow) {
            screen.RequestPanelOpen(host.ready);
            SetNotice(screen.OfferText(host.ready));
        }
        live_.Settle(screen);
    }

    // The Live of the cameras starts again (any restart): the confirmation and the panel end, and the panel's hold on Live with them.
    void ClearView() {
        live_.Clear();
        screen_->ClearView();
    }

    // The panel stands where the Live area was (the preview's SettingsPanelOpen: the same screen function).
    bool PanelOpen() const { return screen_->PanelOpen(); }
    bool Busy() const { return screen_->Busy(); }
    bool HoldsCapture() const { return screen_->Busy() || !screen_->Status().capture_allowed; }
    bool CloseFailed() const {
        return screen_->CloseFailed() || (extras_.camera_close_unconfirmed && extras_.camera_close_unconfirmed());
    }
    // The screen's own sentence for the presses that are not a capture while a read or a write runs (it names no camera, as a reason of the
    // press table may not; the capture row has its own sentence in the table).
    std::string BusyText() const { return Utf8(screen_->BusyPressRefusalText()); }
    void Stop() { screen_->Stop(); }

    bool WaitClosed(std::chrono::milliseconds budget) {
        screen_->Stop();
        const auto limit = Clock::now() + budget;
        // The preview's own decision for a close that waits for a read or a write (D810SettingsCloseWait). Nothing can show its sentences
        // to the operator from here: the host answers no request once it ends. The line it logs when the wait is too long is the same.
        D810SettingsCloseWait close_wait;
        while (screen_->Busy()) {
            if (screen_->Poll()) break;
            const auto now = Clock::now();
            const auto step = close_wait.Hold(true, now);
            if (!step.log.empty()) shared_->Say(step.log);
            if (now >= limit) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return !CloseFailed();
    }

    bool LifetimePermits(std::chrono::milliseconds close_budget) const {
        return Clock::now() + kLongestWrite + close_budget < shared_->expires;
    }

private:
    D810SettingsHostConditions Host(const Conditions& cond) const {
        D810SettingsHostConditions host;
        host.close_failed = CloseFailed();
        // As the preview's CanReadSettings: no read or write of this screen runs, no camera failed to close, and what the session knows.
        host.ready = cond.ready && !screen_->Busy() && !host.close_failed;
        host.shown = cond.shown;
        host.live_stoppable = cond.live_stoppable;
        host.live_stopped_and_closed = cond.live_stopped_and_closed;
        host.capture_running = cond.capture_running;
        host.capture_failed = cond.capture_failed;
        host.closing = cond.closing;
        host.other_read_busy = false;
        return host;
    }

    // Says a line. `stop` is the stop sentence of that line (see stop_notice_); a line with none clears the one before it. A line that is
    // the screen's own status line is always carried in its two parts, whichever way it came here, so that the stop sentence is never
    // joined to a line and never left out.
    void SetNotice(std::wstring text, std::wstring stop = {}) {
        if (stop.empty() && !screen_->StatusLineStop().empty() && text == screen_->StatusLine()) {
            stop = screen_->StatusLineStop();
            text = screen_->StatusLineWithoutStop();
        }
        notice_ = std::move(text);
        stop_notice_ = std::move(stop);
    }

    WpdAgentV3CameraSettingsPanel Panel(const D810SettingsControlStates& controls, const Conditions& cond) const {
        WpdAgentV3CameraSettingsPanel panel;
        panel.serial = static_cast<std::uint32_t>(screen_->PanelSerial());
        panel.stale = screen_->PanelStale();
        panel.title = Utf8(kD810PanelTitle);
        if (cond.a_column_word.empty() || cond.b_column_word.empty()) {
            for (const auto* header : kD810PanelHeaders) panel.headers.push_back(Utf8(header));
        } else {
            for (const auto& header : D810PanelHeadersFor(Wide(cond.a_column_word), Wide(cond.b_column_word))) panel.headers.push_back(Utf8(header));
        }
        panel.summary = Utf8(screen_->PanelSummaryText());
        const auto rows = screen_->PanelRows();
        for (std::size_t index = 0; index < rows.size(); ++index) {
            const auto& source = rows[index];
            WpdAgentV3CameraSettingsRow row;
            row.item = static_cast<WpdAgentV3CameraSettingsRowItem>(index);
            row.label = Utf8(source.label);
            row.difference = Utf8(source.difference);
            for (std::size_t camera = 0; camera < 2; ++camera) {
                WpdAgentV3CameraSettingsCell cell;
                cell.alias = D810CameraAlias(camera == 0 ? D810Camera::A : D810Camera::B);
                cell.note = Utf8(source.note[camera]);
                if (!source.choosable) {
                    cell.value = Utf8(source.value[camera] + kD810PanelReadOnlySuffix);
                } else {
                    const auto which = camera == 0 ? D810Camera::A : D810Camera::B;
                    for (const auto& entry : D810PanelEntriesOf(*screen_, which, source.item))
                        cell.entries.push_back({Utf8(entry.label), entry.value.has_value()});
                    const int shown = D810PanelShownEntryOf(*screen_, which, source.item);
                    if (shown >= 0) cell.selected = static_cast<std::uint32_t>(shown);
                    cell.pick = Pipe(controls.picks[camera][static_cast<std::size_t>(source.item)]);
                }
                row.cameras.push_back(std::move(cell));
            }
            if (source.choosable)
                row.same_as_a = WpdAgentV3CameraSettingsSameAsA{Utf8(kD810PanelSameAsALabel), Pipe(controls.same_as_a[static_cast<std::size_t>(source.item)])};
            panel.rows.push_back(std::move(row));
        }
        return panel;
    }

    std::shared_ptr<Shared> shared_;
    // Declared in the order they are built; the screen goes first at the end (its worker uses the controller and the record, which the
    // extras may keep alive).
    WpdAgentSettingsWriteExtras extras_;
    D810CameraOwnership owner_;
    std::unique_ptr<D810SettingsWriteController> controller_;
    std::unique_ptr<D810SettingsWriteScreen> screen_;
    D810SettingsPanelLiveHold live_;
    // The line said last, and the stop sentence that follows it. The stop sentence is set only with the line the screen says as the panel
    // opens with the capture held (StatusLineStop); every other line is said without one. Both go to the pipe whole, whatever their length.
    std::wstring notice_;
    std::wstring stop_notice_;
    unsigned refresh_ticks_{};
};

} // namespace

WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWriteOver(
    D810SettingsJournal& journal, std::function<std::unique_ptr<D810SettingsCameraAccess>()> access,
    std::chrono::steady_clock::time_point expires, std::function<bool()> parent_alive, std::function<void(std::string_view)> log,
    WpdAgentSettingsWriteExtras extras) {
    if (!access || !parent_alive || !log) return {};
    auto shared = std::make_shared<Shared>();
    shared->expires = expires;
    shared->parent_alive = std::move(parent_alive);
    shared->log = std::move(log);
    const auto impl = std::make_shared<Impl>(std::move(shared), journal, std::move(access), std::move(extras));

    WpdAgentSettingsWriteBoundary boundary;
    boundary.state = [impl](const WpdAgentSettingsWriteConditions& cond) { return impl->State(cond); };
    boundary.press = [impl](const WpdAgentV3Request& request, const WpdAgentSettingsWriteConditions& cond, Clock::time_point now) {
        return impl->Press(request, cond, now);
    };
    boundary.live_stop_taken = [impl](Clock::time_point now) { impl->LiveStopTaken(now); };
    boundary.advance = [impl](const WpdAgentSettingsWriteConditions& cond, Clock::time_point now) { impl->Advance(cond, now); };
    boundary.clear_view = [impl] { impl->ClearView(); };
    boundary.panel_open = [impl] { return impl->PanelOpen(); };
    boundary.busy = [impl] { return impl->Busy(); };
    boundary.holds_capture = [impl] { return impl->HoldsCapture(); };
    boundary.close_failed = [impl] { return impl->CloseFailed(); };
    boundary.busy_text = [impl] { return impl->BusyText(); };
    boundary.lifetime_permits = [impl](std::chrono::milliseconds close_budget) { return impl->LifetimePermits(close_budget); };
    boundary.stop = [impl] { impl->Stop(); };
    boundary.wait_closed = [impl](std::chrono::milliseconds budget) { return impl->WaitClosed(budget); };
    return boundary;
}

WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWrite(
    const HardwareProcessLease& lease, std::chrono::steady_clock::time_point expires, std::function<bool()> parent_alive,
    std::function<std::string(IPortableDevice*)> read_identity, WpdAgentSettingsWriteRegistration read_registration,
    std::function<void(std::string_view)> log) {
    if (lease.RecoveredAbandonedOwner()) return {};
    if (!parent_alive || !read_identity || !read_registration || !log) return {};
    // The record of the settings folder (the one the development preview writes to), or none that can be written to.
    std::shared_ptr<D810SettingsJournal> journal;
    if (auto file = OpenD810SettingsJournalIn(ProductD810SettingsWriteFolder())) journal = std::move(file);
    else journal = std::make_shared<UnavailableJournal>();
    // The cameras: found by their identity in the registration, one operation at a time, as the screen's worker asks.
    auto shared = std::make_shared<Shared>();
    shared->expires = expires;
    shared->parent_alive = parent_alive;
    shared->read_identity = std::move(read_identity);
    shared->read_registration = std::move(read_registration);
    shared->log = log;
    WpdAgentSettingsWriteExtras extras;
    extras.journal = journal;
    extras.camera_close_unconfirmed = [shared] { return shared->unconfirmed.load(); };
    return MakeWpdAgentSettingsWriteOver(
        *journal, [shared]() -> std::unique_ptr<D810SettingsCameraAccess> { return std::make_unique<AgentCameraAccess>(shared); }, expires,
        std::move(parent_alive), std::move(log), std::move(extras));
}

} // namespace a0::phase0::experimental
