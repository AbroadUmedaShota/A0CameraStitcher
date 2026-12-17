# The camera settings write of the Agent (#351, #416; ADR-0038, ADR-0041): what the source checks (tests/wpd_camera_agent_source_tests.cmake)
# read of the two translation units that the option A0_BUILD_WPD_CAMERA_AGENT_SETTINGS_WRITE chooses between. Included by that file, which
# defines the functions used here (a0_check_model, a0_check_files, a0_check_allowed_once, a0_focus_canonical, a0_balanced ...).
#
# The idea is the one of the recording destination and of the focus press: the standard Agent has no settings write at all, and the opt-in
# build gets it in a fixed file set, a fixed number of times, in one translation unit. Nothing that was forbidden is let go; what the opt-in
# unit needs is counted where it stands and only then taken out of the text, so that every check that was there reads what remains.
#   Files        the unit of the option reads exactly the files of settings_write_on_files (23), the other unit exactly settings_write_off_files
#                (9). A file more or less is refused. No file of either unit has an #if (a0_check_files), and the #define / #undef lines of
#                the files are counted (settings_write_defines).
#   Names        the words of the shared write path (WpdSettings..., D810SettingsWrite..., kSetDevicePropValue) and the record-file and send calls
#                of that path stand exactly as often as settings_write_names says, in the files it names. A word of those families that is not
#                on the table, or a listed one at another path or another number, is refused. In every other unit and in the main they stay
#                forbidden words (the list of the main file).
#   Masks        the one statement that holds the operation code 0x1016 and the one send of the settings channel are counted at their files
#                and replaced by neutral words; then the words are replaced. The forbidden words, the send-port rule, the integer literals (a
#                focus code, the settings code 4118 in any spelling), the names of the record files, the record boundary and the estimate's
#                names run unchanged on what remains.
#   Reads        the unit of the option may read wpd_settings_read.hpp, wpd_settings_write.hpp and wpd_settings_write_camera_access.hpp of the
#                forbidden /experimental/wpd_settings_ headers, and nothing else of them (the window's wpd_settings_write_ui.hpp, the
#                dual preview, and the rest stay forbidden).
#   Raw text     the call expressions of the record files and of the send are fixed in the text of their two headers (macro names such as
#                GENERIC_READ are not expanded there), the source of the unit is read as a file: its includes, the number of calls of the
#                screen's entrances, and the whole functions of settings_write_pins (token by token, as the focus press). The disabled unit
#                and the boundary header are fixed whole. These are read from the files, in both builds.
#   Main         the one statement of the main that gives the boundary its inputs is a fixed text (settings_write_main_statement).
#   Shared       the entrance over a given record and access, the extras, the capture hold read and the camera discovery stand at fixed files and counts
#                over all of src; the classes that derive from the record or the camera access are a fixed list; no test source names the factory.
# The first real build is the check of the first two parts (the text of the unit as the compiler passes it on): see the report.

set(settings_write_enabled_unit wpd_agent_settings_write)
set(settings_write_disabled_unit wpd_agent_settings_write_disabled)
set(settings_write_enabled_cpp src/phase0/wpd_agent_settings_write.cpp)
set(settings_write_disabled_cpp src/phase0/wpd_agent_settings_write_disabled.cpp)
set(settings_write_boundary_header src/phase0/include/a0/phase0/experimental/wpd_agent_settings_write.hpp)
set(settings_write_read_header src/phase0/include/a0/phase0/experimental/wpd_settings_read.hpp)
set(settings_write_write_header src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp)
set(settings_write_access_header src/phase0/include/a0/phase0/experimental/wpd_settings_write_camera_access.hpp)
set(settings_write_families "WpdSettings|D810SettingsWrite|kSetDevicePropValue")
set(settings_write_api_names CreateFileW CreateDirectoryW ReadFile WriteFile FlushFileBuffers SendCommand)
set(settings_write_scan_regex "WpdSettings|D810SettingsWrite|kSetDevicePropValue|CreateFileW|CreateDirectoryW|ReadFile|WriteFile|FlushFileBuffers|SendCommand")
# The parts of the check of the unit of the option (a0_settings_write_on_violations).
set(settings_write_all_parts "files;names;unit")
# The files of the unit of the option (the closure of wpd_agent_settings_write.cpp) and of the disabled unit, as the preprocessor reads them.
set(settings_write_on_files
    src/common/include/a0/common/protocol_json.hpp
    src/phase0/include/a0/phase0/experimental/capture_stage_text.hpp
    src/phase0/include/a0/phase0/experimental/d810_capture_block_reader.hpp
    src/phase0/include/a0/phase0/experimental/d810_settings.hpp
    src/phase0/include/a0/phase0/experimental/d810_settings_choice.hpp
    src/phase0/include/a0/phase0/experimental/d810_settings_plan_chosen.hpp
    src/phase0/include/a0/phase0/experimental/d810_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/wpd_attached_d810s.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_live_view_codec.hpp
    src/phase0/include/a0/phase0/experimental/wpd_live_view_transfer.hpp
    src/phase0/include/a0/phase0/experimental/wpd_settings_read.hpp
    src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/wpd_settings_write_camera_access.hpp
    src/phase0/include/a0/phase0/hardware_process_lease.hpp
    src/phase0/wpd_agent_settings_write.cpp)
set(settings_write_off_files
    src/common/include/a0/common/protocol_json.hpp
    src/phase0/include/a0/phase0/experimental/capture_stage_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_agent_settings_write.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_text.hpp
    src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_text.hpp
    src/phase0/wpd_agent_settings_write_disabled.cpp)
# identifier|path|count|path|count: every identifier of the three families and every record-file or send call of the shared write path,
# at its files and as often as listed (whole identifiers, a part of a longer one is another identifier).
set(settings_write_names
    "CreateDirectoryW|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|1"
    "CreateFileW|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|2"
    "D810SettingsWriteController|src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp|2|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|7|src/phase0/wpd_agent_settings_write.cpp|2"
    "D810SettingsWriteGate|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|4"
    "D810SettingsWriteScreen|src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp|20|src/phase0/wpd_agent_settings_write.cpp|3"
    "D810SettingsWriteTestAccess|src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp|1|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|2"
    "FlushFileBuffers|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|1"
    "ProductD810SettingsWriteFolder|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|2|src/phase0/wpd_agent_settings_write.cpp|1"
    "ReadFile|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|2"
    "SendCommand|src/phase0/include/a0/phase0/experimental/wpd_settings_write_camera_access.hpp|1"
    "WpdSettingsReadSession|src/phase0/include/a0/phase0/experimental/wpd_settings_read.hpp|8|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|2"
    "WpdSettingsWriteCameraAccess|src/phase0/include/a0/phase0/experimental/wpd_settings_write_camera_access.hpp|7|src/phase0/wpd_agent_settings_write.cpp|2"
    "WpdSettingsWriteCameraHost|src/phase0/include/a0/phase0/experimental/wpd_settings_write_camera_access.hpp|3|src/phase0/wpd_agent_settings_write.cpp|1"
    "WpdSettingsWriteSession|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|11"
    "WriteFile|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|1"
    "kSetDevicePropValue|src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|3")
# path|number of #define lines|number of #undef lines, of the raw text of every file of the unit of the option.
set(settings_write_defines
    "src/common/include/a0/common/protocol_json.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/capture_stage_text.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/d810_capture_block_reader.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/d810_settings.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/d810_settings_choice.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/d810_settings_plan_chosen.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/d810_settings_write.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_agent_paths.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_agent_settings_write.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_attached_d810s.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp|1|1"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_text.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_text.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_live_view_codec.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_live_view_transfer.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_settings_read.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_settings_write.hpp|0|0"
    "src/phase0/include/a0/phase0/experimental/wpd_settings_write_camera_access.hpp|0|0"
    "src/phase0/include/a0/phase0/hardware_process_lease.hpp|0|0"
    "src/phase0/wpd_agent_settings_write.cpp|0|0")
# The operation code and the send, as the preprocessor passes them on (no macro in them).
set(settings_write_opcode_statement "inline constexpr DWORD kSetDevicePropValue = 0x1016;")
set(settings_write_send_statement "s->device->SendCommand(0, request, &reply.results)")
# The source of the unit of the option: its directives, the calls of the screen's entrances, the whole functions and the lines.
set(settings_write_cpp_directives
    [==[#include "a0/phase0/experimental/d810_settings_write_screen.hpp"]==]
    [==[#include "a0/phase0/experimental/wpd_agent_settings_write.hpp"]==]
    [==[#include "a0/phase0/experimental/wpd_attached_d810s.hpp"]==]
    [==[#include "a0/phase0/experimental/wpd_settings_write_camera_access.hpp"]==]
    [==[#include "a0/phase0/hardware_process_lease.hpp"]==]
    [==[#include <algorithm>]==]
    [==[#include <atomic>]==]
    [==[#include <memory>]==]
    [==[#include <stdexcept>]==]
    [==[#include <thread>]==]
    [==[#include <utility>]==])
# name|number: whole identifiers of the source of the unit of the option (a name that is not called stands zero times)
set(settings_write_cpp_calls
    "controller_|4"
    "ConfirmShownPlan|1"
    "RequestCopy|1"
    "RequestChosen|1"
    "RequestReread|1"
    "RequestPanelReread|1"
    "RequestPanelOpen|2"
    "DiscardPlan|4"
    "PanelPickSameAsA|1"
    "PanelCancelAll|1"
    "D810PanelPickEntry|1"
    "D810SettingsWriteController|2"
    "D810SettingsWriteScreen|3"
    "OpenD810SettingsJournalIn|1"
    "ProductD810SettingsWriteFolder|1"
    "CoCreateInstance|2"
    "FindAttachedD810s|1"
    "GENERIC_READ|2"
    "GENERIC_WRITE|1"
    "ReadForPlan|0"
    "PlanCopy|0"
    "PlanChosen|0"
    "Execute|0"
    "Confirm|0"
    "Discard|0"
    "Wait|0"
    "WriteSteps|0"
    "WriteCamera|0"
    "Verify|0"
    "SendCommand|0"
    "CreateFileW|0"
    "WriteFile|0"
    "FlushFileBuffers|0"
    "MakeWpdAgentSettingsWriteOver|2"
    "WpdAgentSettingsWriteExtras|4"
    "extras_|4"
    "Refresh|2"
    "D810SettingsCloseWait|1"
    "static_assert|24"
    "EnumNumber|40"
    "PipeItem|7"
    "PipeStep|9"
    "PipeRow|9"
    "ScreenStep|8"
    "kReadOnlyPanelRows|8")
# The whole functions of the source of the unit of the option that decide, open, limit or answer for a write (pins; token by token,
# a0_focus_canonical). Change a function, its source and this text together.
set(settings_write_pin_count 17)
set(settings_write_pin_1_label "the press")
set(settings_write_pin_1_signature [==[WpdAgentSettingsWritePress Press(const WpdAgentV3Request& request, const Conditions& cond, Clock::time_point now) {]==])
set(settings_write_pin_1_body [==[
        using Action = WpdAgentV3CameraSettingsAction;
        using Code = WpdAgentV3PressCode;
        WpdAgentSettingsWritePress out;
        const auto refuse = [&out](Code code) {
            out.refusal = code;
            return out;
        };
        if (cond.capture_running) return refuse(Code::CaptureRunning);
        switch (request.settings_action) {
        case Action::Pick:
        case Action::PickSameAsA:
        case Action::CancelPicks:
        case Action::PlanPicks:
            if (!screen_->PanelOpen() || screen_->PanelSerial() != request.seen_panel_serial) return refuse(Code::SeenSerialChanged);
            break;
        case Action::ConfirmWrite:
            if (screen_->ConfirmationShown() && screen_->ViewSerial() != request.seen_view_serial) return refuse(Code::SeenSerialChanged);
            break;
        case Action::DiscardPlan:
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
    ]==])
set(settings_write_pin_2_label "the tick")
set(settings_write_pin_2_signature [==[void Advance(const Conditions& cond, Clock::time_point now) {]==])
set(settings_write_pin_2_body [==[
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
    ]==])
set(settings_write_pin_3_label "the host conditions")
set(settings_write_pin_3_signature [==[D810SettingsHostConditions Host(const Conditions& cond) const {]==])
set(settings_write_pin_3_body [==[
        D810SettingsHostConditions host;
        host.close_failed = CloseFailed();
        host.ready = cond.ready && !screen_->Busy() && !host.close_failed;
        host.shown = cond.shown;
        host.live_stoppable = cond.live_stoppable;
        host.live_stopped_and_closed = cond.live_stopped_and_closed;
        host.capture_running = cond.capture_running;
        host.capture_failed = cond.capture_failed;
        host.closing = cond.closing;
        host.other_read_busy = false;
        return host;
    ]==])
set(settings_write_pin_4_label "the notice")
set(settings_write_pin_4_signature [==[void SetNotice(std::wstring text, std::wstring stop = {}) {]==])
set(settings_write_pin_4_body [==[
        if (stop.empty() && !screen_->StatusLineStop().empty() && text == screen_->StatusLine()) {
            stop = screen_->StatusLineStop();
            text = screen_->StatusLineWithoutStop();
        }
        notice_ = std::move(text);
        stop_notice_ = std::move(stop);
    ]==])
set(settings_write_pin_5_label "the constructor of the screen holder")
set(settings_write_pin_5_signature [==[Impl(std::shared_ptr<Shared> shared, D810SettingsJournal& journal, std::function<std::unique_ptr<D810SettingsCameraAccess>()> access, WpdAgentSettingsWriteExtras extras) : shared_(std::move(shared)), extras_(std::move(extras)) {]==])
set(settings_write_pin_5_body [==[
        controller_ = std::make_unique<D810SettingsWriteController>(journal, owner_);
        D810SettingsWriteScreen::Options options;
        options.log = [shared = shared_](const std::string& line) { shared->Say(line); };
        screen_ = std::make_unique<D810SettingsWriteScreen>(*controller_, std::move(access), std::move(options));
        const auto& status = screen_->Status();
        shared_->Say("settings_write_screen=1 enabled_rows=" + std::to_string(status.enabled_rows) + " " + D810StageMark(controller_->Table()) +
            " capture_block=" + D810CaptureBlockToken(status.block) + " capture_allowed=" + std::to_string(status.capture_allowed) +
            " setting_writes=0");
        if (!status.capture_allowed) SetNotice(D810CaptureBlockText(status.block, status.chosen_history, status.history_damaged));
    ]==])
set(settings_write_pin_6_label "holds capture")
set(settings_write_pin_6_signature [==[bool HoldsCapture() const {]==])
set(settings_write_pin_6_body [==[ return screen_->Busy() || !screen_->Status().capture_allowed; ]==])
set(settings_write_pin_7_label "close failed")
set(settings_write_pin_7_signature [==[bool CloseFailed() const {]==])
set(settings_write_pin_7_body [==[ return screen_->CloseFailed() || (extras_.camera_close_unconfirmed && extras_.camera_close_unconfirmed()); ]==])
set(settings_write_pin_8_label "wait closed")
set(settings_write_pin_8_signature [==[bool WaitClosed(std::chrono::milliseconds budget) {]==])
set(settings_write_pin_8_body [==[
        screen_->Stop();
        const auto limit = Clock::now() + budget;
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
    ]==])
set(settings_write_pin_9_label "lifetime permits")
set(settings_write_pin_9_signature [==[bool LifetimePermits(std::chrono::milliseconds close_budget) const {]==])
set(settings_write_pin_9_body [==[
        return Clock::now() + kLongestWrite + close_budget < shared_->expires;
    ]==])
set(settings_write_pin_10_label "the lookup of the cameras")
set(settings_write_pin_10_signature [==[void Resolve() {]==])
set(settings_write_pin_10_body [==[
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
    ]==])
set(settings_write_pin_11_label "the opening of a device")
set(settings_write_pin_11_signature [==[ComPtr<IPortableDevice> OpenDevice(const std::wstring& id, DWORD access) {]==])
set(settings_write_pin_11_body [==[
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
]==])
set(settings_write_pin_12_label "the limit of the parent and the lifetime")
set(settings_write_pin_12_signature [==[bool MayContinue() const {]==])
set(settings_write_pin_12_body [==[ return Clock::now() < expires && parent_alive && parent_alive(); ]==])
set(settings_write_pin_13_label "the record that cannot be written")
set(settings_write_pin_13_signature [==[bool Append(const std::string&) override {]==])
set(settings_write_pin_13_body [==[ return false; ]==])
set(settings_write_pin_14_label "the record that cannot be read")
set(settings_write_pin_14_signature [==[D810TextFile Read() const override {]==])
set(settings_write_pin_14_body [==[ return {}; ]==])
set(settings_write_pin_15_label "the factory")
set(settings_write_pin_15_signature [==[WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWrite(const HardwareProcessLease& lease, std::chrono::steady_clock::time_point expires, std::function<bool()> parent_alive, std::function<std::string(IPortableDevice*)> read_identity, WpdAgentSettingsWriteRegistration read_registration, std::function<void(std::string_view)> log) {]==])
set(settings_write_pin_15_body [==[
    if (lease.RecoveredAbandonedOwner()) return {};
    if (!parent_alive || !read_identity || !read_registration || !log) return {};
    std::shared_ptr<D810SettingsJournal> journal;
    if (auto file = OpenD810SettingsJournalIn(ProductD810SettingsWriteFolder())) journal = std::move(file);
    else journal = std::make_shared<UnavailableJournal>();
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
    ]==])
set(settings_write_pin_16_label "the entrance over a given record and access")
set(settings_write_pin_16_signature [==[WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWriteOver(D810SettingsJournal& journal, std::function<std::unique_ptr<D810SettingsCameraAccess>()> access, std::chrono::steady_clock::time_point expires, std::function<bool()> parent_alive, std::function<void(std::string_view)> log, WpdAgentSettingsWriteExtras extras) {]==])
set(settings_write_pin_16_body [==[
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
    ]==])
set(settings_write_pin_17_label "the panel that stands")
set(settings_write_pin_17_signature [==[bool PanelOpen() const {]==])
set(settings_write_pin_17_body [==[ return screen_->PanelOpen(); ]==])
# Written with @SC@ for the semicolon: a CMake list would read it as the end of an element.
set(settings_write_fixed_lines
    [==[constexpr std::chrono::seconds kLongestWrite{120}@SC@]==]
    # The orders of the pipe's enums and the screen's, fixed to each other (static_assert), the alias names, the number of read-only rows of the panel.
    [==[template <typename Enum>
constexpr std::size_t EnumNumber(Enum value) {
    return static_cast<std::size_t>(value)@SC@
}
using PipeItem = WpdAgentV3CameraSettingsItem@SC@
using PipeStep = WpdAgentV3CameraSettingsStep@SC@
using PipeRow = WpdAgentV3CameraSettingsRowItem@SC@
using ScreenStep = D810WriteScreenStep@SC@
static_assert(EnumNumber(PipeItem::Iso) == EnumNumber(D810ChoiceItem::Iso), "item order: Iso")@SC@
static_assert(EnumNumber(PipeItem::ShutterSpeed) == EnumNumber(D810ChoiceItem::ShutterSpeed), "item order: ShutterSpeed")@SC@
static_assert(EnumNumber(PipeItem::Aperture) == EnumNumber(D810ChoiceItem::Aperture), "item order: Aperture")@SC@
static_assert(EnumNumber(PipeItem::WhiteBalance) == EnumNumber(D810ChoiceItem::WhiteBalance), "item order: WhiteBalance")@SC@
static_assert(EnumNumber(PipeItem::Metering) == EnumNumber(D810ChoiceItem::Metering), "item order: Metering")@SC@
static_assert(EnumNumber(PipeItem::Metering) + 1U == kD810ChoiceItemCount, "item order: Metering is the last item")@SC@
static_assert(kWpdAgentV3CameraSettingsItemNames.size() == kD810ChoiceItemCount, "item order: the number of items")@SC@
static_assert(EnumNumber(ScreenStep::Idle) == EnumNumber(PipeStep::Idle), "step order: Idle")@SC@
static_assert(EnumNumber(ScreenStep::ReadingForPlan) == EnumNumber(PipeStep::ReadingForPlan), "step order: ReadingForPlan")@SC@
static_assert(EnumNumber(ScreenStep::Confirming) == EnumNumber(PipeStep::Confirming), "step order: Confirming")@SC@
static_assert(EnumNumber(ScreenStep::Writing) == EnumNumber(PipeStep::Writing), "step order: Writing")@SC@
static_assert(EnumNumber(ScreenStep::Rereading) == EnumNumber(PipeStep::Rereading), "step order: Rereading")@SC@
static_assert(EnumNumber(ScreenStep::ReadingForPanel) == EnumNumber(PipeStep::ReadingForPanel), "step order: ReadingForPanel")@SC@
static_assert(EnumNumber(ScreenStep::ReadingForChosen) == EnumNumber(PipeStep::ReadingForChosen), "step order: ReadingForChosen")@SC@
static_assert(EnumNumber(PipeStep::ReadingForChosen) + 1U == kWpdAgentV3CameraSettingsStepNames.size(), "step order: the last step")@SC@
constexpr std::size_t kReadOnlyPanelRows = 2@SC@
static_assert(EnumNumber(PipeRow::ExposureMode) == 0U, "row order: ExposureMode")@SC@
static_assert(EnumNumber(PipeRow::IsoAuto) == 1U, "row order: IsoAuto")@SC@
static_assert(EnumNumber(PipeRow::Iso) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::Iso), "row order: Iso")@SC@
static_assert(EnumNumber(PipeRow::ShutterSpeed) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::ShutterSpeed), "row order: ShutterSpeed")@SC@
static_assert(EnumNumber(PipeRow::Aperture) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::Aperture), "row order: Aperture")@SC@
static_assert(EnumNumber(PipeRow::WhiteBalance) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::WhiteBalance), "row order: WhiteBalance")@SC@
static_assert(EnumNumber(PipeRow::Metering) == kReadOnlyPanelRows + EnumNumber(D810ChoiceItem::Metering), "row order: Metering")@SC@
static_assert(EnumNumber(PipeRow::Metering) + 1U == kReadOnlyPanelRows + kD810ChoiceItemCount, "row order: Metering is the last row")@SC@
static_assert(kWpdAgentV3CameraSettingsRowItemNames.size() == kReadOnlyPanelRows + kD810ChoiceItemCount, "row order: the number of rows")@SC@]==])
# The call expressions of the record files and of the send in the text of their headers (the first number of a row: the header, 1 the write
# header and 2 the camera access): each stands once.
set(settings_write_expression_count 9)
set(settings_write_expression_1_header 1)
set(settings_write_expression_1_text [==[inline constexpr DWORD kSetDevicePropValue = 0x1016;]==])
set(settings_write_expression_2_header 1)
set(settings_write_expression_2_text [==[CreateDirectoryW(current.c_str(), nullptr)]==])
set(settings_write_expression_3_header 1)
set(settings_write_expression_3_text [==[CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)]==])
set(settings_write_expression_4_header 1)
set(settings_write_expression_4_text [==[ReadFile(file, out.text.data(), static_cast<DWORD>(out.text.size()), &read, nullptr)]==])
set(settings_write_expression_5_header 1)
set(settings_write_expression_5_text [==[CreateFileW(path_.c_str(), GENERIC_READ | FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_OPEN_REPARSE_POINT, nullptr)]==])
set(settings_write_expression_6_header 1)
set(settings_write_expression_6_text [==[ReadFile(file, &last, 1, &read, nullptr)]==])
set(settings_write_expression_7_header 1)
set(settings_write_expression_7_text [==[WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr)]==])
set(settings_write_expression_8_header 1)
set(settings_write_expression_8_text [==[FlushFileBuffers(file)]==])
set(settings_write_expression_9_header 2)
set(settings_write_expression_9_text [==[s->device->SendCommand(0, request, &reply.results)]==])
# The boundary header and the disabled source, whole (the text without comments, token by token).
set(settings_write_header_text [==[#pragma once
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
struct IPortableDevice;
namespace a0::phase0 {
class HardwareProcessLease;
namespace experimental {
struct WpdAgentSettingsWriteConditions {
    bool ready{};
    bool shown{};
    bool live_stoppable{};
    bool live_stopped_and_closed{};
    bool capture_running{};
    bool capture_failed{};
    bool closing{};
    std::string a_column_word;
    std::string b_column_word;
};
enum class WpdAgentSettingsWriteLive : unsigned char { None, StopLive, StartLive };
struct WpdAgentSettingsWritePress {
    std::optional<WpdAgentV3PressCode> refusal;
    WpdAgentSettingsWriteLive live{WpdAgentSettingsWriteLive::None};
};
struct WpdAgentSettingsWriteBoundary {
    using Clock = std::chrono::steady_clock;
    std::function<WpdAgentV3CameraSettings(const WpdAgentSettingsWriteConditions&)> state;
    std::function<WpdAgentSettingsWritePress(const WpdAgentV3Request&, const WpdAgentSettingsWriteConditions&, Clock::time_point)> press;
    std::function<void(Clock::time_point)> live_stop_taken;
    std::function<void(const WpdAgentSettingsWriteConditions&, Clock::time_point)> advance;
    std::function<void()> clear_view;
    std::function<bool()> panel_open;
    std::function<bool()> busy;
    std::function<bool()> holds_capture;
    std::function<bool()> close_failed;
    std::function<std::string()> busy_text;
    std::function<bool(std::chrono::milliseconds close_budget)> lifetime_permits;
    std::function<void()> stop;
    std::function<bool(std::chrono::milliseconds budget)> wait_closed;
    [[nodiscard]] bool supported() const noexcept {
        return static_cast<bool>(state) && static_cast<bool>(press) && static_cast<bool>(live_stop_taken) && static_cast<bool>(advance) &&
            static_cast<bool>(clear_view) && static_cast<bool>(panel_open) && static_cast<bool>(busy) && static_cast<bool>(holds_capture) &&
            static_cast<bool>(close_failed) && static_cast<bool>(busy_text) && static_cast<bool>(lifetime_permits) && static_cast<bool>(stop) && static_cast<bool>(wait_closed);
    }
};
using WpdAgentSettingsWriteRegistration = std::function<std::optional<std::array<std::string, 2>>()>;
WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWrite(
    const HardwareProcessLease& lease, std::chrono::steady_clock::time_point expires, std::function<bool()> parent_alive,
    std::function<std::string(IPortableDevice*)> read_identity, WpdAgentSettingsWriteRegistration read_registration,
    std::function<void(std::string_view)> log);
class D810SettingsJournal;
class D810SettingsCameraAccess;
struct WpdAgentSettingsWriteExtras {
    std::shared_ptr<D810SettingsJournal> journal;
    std::function<bool()> camera_close_unconfirmed;
};
WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWriteOver(
    D810SettingsJournal& journal, std::function<std::unique_ptr<D810SettingsCameraAccess>()> access,
    std::chrono::steady_clock::time_point expires, std::function<bool()> parent_alive, std::function<void(std::string_view)> log,
    WpdAgentSettingsWriteExtras extras = {});
}
}
]==])
set(settings_write_disabled_text [==[#include "a0/phase0/experimental/wpd_agent_settings_write.hpp"

namespace a0::phase0::experimental {

WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWrite(
    const HardwareProcessLease&, std::chrono::steady_clock::time_point, std::function<bool()>,
    std::function<std::string(IPortableDevice*)>, WpdAgentSettingsWriteRegistration, std::function<void(std::string_view)>) {
    return {};
}

} 
]==])
# The statement of the main that builds the boundary (the one place that names the factory).
set(settings_write_main_statement [==[boundaries.settings_write = MakeWpdAgentSettingsWrite(
        lease, start + budget, parent_alive, read_identity,
        []() -> std::optional<std::array<std::string, 2>> {
            try {
                const auto registration = ReadCaptureRegistrationSnapshot();
                if (!registration) return std::nullopt;
                return registration->identities;
            } catch (...) {
                return std::nullopt;
            }
        },
        [](std::string_view line) { Log(line); });]==])

# ---------------------------------------------------------------------------------------------------------------------------
# The path of a section without the repository root (lower case).
function(a0_settings_write_relative path out)
    string(LENGTH "${root_lower}/" prefix_length)
    string(SUBSTRING "${path}" ${prefix_length} -1 relative)
    set(${out} "${relative}" PARENT_SCOPE)
endfunction()

function(a0_settings_write_encode text out)
    string(REPLACE ";" "@SC@" text "${text}")
    string(REPLACE "[" "@LB@" text "${text}")
    string(REPLACE "]" "@RB@" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The canonical form of a0_focus_canonical, with the characters of the list syntax of CMake written out first.
function(a0_settings_write_canon text out)
    a0_settings_write_encode("${text}" encoded)
    a0_focus_canonical("${encoded}" canonical)
    set(${out} "${canonical}" PARENT_SCOPE)
endfunction()

# Sections made of the files themselves (comments taken out as a0_strip_comments does), for the checks that read raw text and for the
# copies that are changed on purpose. ${prefix}_COUNT, _PATH_<i>, _RAW_<i>, _TEXT_<i> as a0_load_sections makes them; `files` is the list
# of the paths relative to the repository root.
function(a0_settings_write_probe prefix files)
    set(count 0)
    foreach(relative IN LISTS files)
        file(READ "${root_path}/${relative}" raw)
        string(REPLACE "\r\n" "\n" raw "${raw}")
        a0_strip_comments("${raw}" text)
        math(EXPR count "${count}+1")
        set(${prefix}_PATH_${count} "${root_lower}/${relative}" PARENT_SCOPE)
        set(${prefix}_RAW_${count} "${root_path}/${relative}" PARENT_SCOPE)
        set(${prefix}_TEXT_${count} "${text}" PARENT_SCOPE)
    endforeach()
    set(${prefix}_COUNT ${count} PARENT_SCOPE)
endfunction()

# The text of the sections of one file (joined).
function(a0_settings_write_text_of prefix relative out)
    set(joined "")
    if(${prefix}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${prefix}_COUNT})
            if("${${prefix}_PATH_${section}}" STREQUAL "${root_lower}/${relative}")
                string(APPEND joined "\n${${prefix}_TEXT_${section}}")
            endif()
        endforeach()
    endif()
    set(${out} "${joined}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
# The files that the unit reads are exactly `expected` (as sections: the files that the preprocessor read, from this repository).
function(a0_settings_write_files prefix expected label out)
    set(seen "")
    if(${prefix}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${prefix}_COUNT})
            a0_settings_write_relative("${${prefix}_PATH_${section}}" relative)
            list(APPEND seen "${relative}")
        endforeach()
    endif()
    list(REMOVE_DUPLICATES seen)
    set(violations "")
    foreach(file IN LISTS seen)
        if(NOT file IN_LIST expected)
            list(APPEND violations "${label} reads ${file}, which is not on its list of files")
        endif()
    endforeach()
    foreach(file IN LISTS expected)
        if(NOT file IN_LIST seen)
            list(APPEND violations "${label} no longer reads ${file}, which is on its list of files")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The words of the shared write path, their number at each file: settings_write_names. A word of the three families that the table does not
# name at that file is refused as well as a listed one at another number.
function(a0_settings_write_names prefix out)
    set(violations "")
    set(found_keys "")
    if(${prefix}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${prefix}_COUNT})
            set(text "${${prefix}_TEXT_${section}}")
            if(NOT text MATCHES "${settings_write_scan_regex}")
                continue()
            endif()
            a0_settings_write_relative("${${prefix}_PATH_${section}}" relative)
            string(REGEX MATCHALL "[A-Za-z0-9_]*(${settings_write_scan_regex})[A-Za-z0-9_]*" identifiers "${text}")
            foreach(identifier IN LISTS identifiers)
                if(identifier MATCHES "(${settings_write_families})" OR identifier IN_LIST settings_write_api_names)
                    string(MAKE_C_IDENTIFIER "${identifier}@${relative}" key)
                    if(NOT DEFINED swn_${key})
                        set(swn_${key} 0)
                        set(swn_name_${key} "${identifier}")
                        set(swn_path_${key} "${relative}")
                        list(APPEND found_keys "${key}")
                    endif()
                    math(EXPR swn_${key} "${swn_${key}}+1")
                endif()
            endforeach()
        endforeach()
    endif()
    set(expected_keys "")
    foreach(row IN LISTS settings_write_names)
        string(REPLACE "|" ";" fields "${row}")
        list(GET fields 0 identifier)
        list(LENGTH fields field_count)
        math(EXPR last "${field_count}-2")
        foreach(index RANGE 1 ${last} 2)
            math(EXPR count_index "${index}+1")
            list(GET fields ${index} relative)
            list(GET fields ${count_index} wanted)
            string(MAKE_C_IDENTIFIER "${identifier}@${relative}" key)
            list(APPEND expected_keys "${key}")
            set(seen 0)
            if(DEFINED swn_${key})
                set(seen ${swn_${key}})
            endif()
            if(NOT seen EQUAL wanted)
                get_filename_component(file_name "${relative}" NAME)
                list(APPEND violations "${identifier} stands ${seen} times in ${file_name} (exactly ${wanted})")
            endif()
        endforeach()
    endforeach()
    foreach(key IN LISTS found_keys)
        if(NOT key IN_LIST expected_keys)
            get_filename_component(file_name "${swn_path_${key}}" NAME)
            list(APPEND violations "${swn_name_${key}} stands in ${file_name}, which is not allowed it")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The text of the unit as the other checks read it: the operation code statement and the send counted at their files and replaced, then the
# words of the three families replaced. out_body is the text, out_violations the counts that did not hold.
function(a0_settings_write_mask prefix out_body out_violations)
    set(violations "")
    set(body "")
    set(opcodes 0)
    set(sends 0)
    if(${prefix}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${prefix}_COUNT})
            set(path "${${prefix}_PATH_${section}}")
            set(content "${${prefix}_TEXT_${section}}")
            if("${path}" STREQUAL "${root_lower}/${settings_write_write_header}")
                a0_count_literal("${content}" "${settings_write_opcode_statement}" hits)
                math(EXPR opcodes "${opcodes}+${hits}")
                string(REPLACE "${settings_write_opcode_statement}" "permitted_settings_opcode" content "${content}")
            elseif("${path}" STREQUAL "${root_lower}/${settings_write_access_header}")
                a0_count_literal("${content}" "${settings_write_send_statement}" hits)
                math(EXPR sends "${sends}+${hits}")
                string(REPLACE "${settings_write_send_statement}" "permitted_settings_send" content "${content}")
            endif()
            if(content MATCHES "${settings_write_families}")
                string(REGEX REPLACE "[A-Za-z0-9_]*(${settings_write_families})[A-Za-z0-9_]*" "permitted_settings_word" content "${content}")
            endif()
            string(APPEND body "\n${content}")
        endforeach()
    endif()
    if(NOT opcodes EQUAL 1)
        list(APPEND violations "the statement of the operation code of the settings write stands ${opcodes} times (exactly 1)")
    endif()
    if(NOT sends EQUAL 1)
        list(APPEND violations "the send of the settings write stands ${sends} times (exactly 1)")
    endif()
    set(${out_body} "${body}" PARENT_SCOPE)
    set(${out_violations} "${violations}" PARENT_SCOPE)
endfunction()

# What every other unit gets as well: the forbidden words and the send-port rule, the integer literals, the includes and #if of the files,
# the names of the record files, the record boundary and the names of the estimate. `text` is the text of the unit (after the masks).
function(a0_settings_write_generic prefix text out)
    a0_check_model(unit "${text}" "" "" model_violations model_engaged)
    a0_focus_opcode_literals("${text}" literal_violations)
    a0_check_files(${prefix} file_violations)
    a0_check_allowed_once(${prefix} once_violations)
    a0_check_record_boundary(${prefix} record_violations)
    a0_check_estimate_names(${prefix} FALSE estimate_violations)
    set(${out} ${model_violations} ${literal_violations} ${file_violations} ${once_violations} ${record_violations} ${estimate_violations}
        PARENT_SCOPE)
endfunction()

# The unit of the option, in the parts of `parts` (settings_write_all_parts): its files, its words, and the checks of every unit on its text.
function(a0_settings_write_on_violations prefix parts out)
    set(violations "")
    if("files" IN_LIST parts)
        a0_settings_write_files(${prefix} "${settings_write_on_files}" "the settings write unit" part_violations)
        list(APPEND violations ${part_violations})
    endif()
    if("names" IN_LIST parts)
        a0_settings_write_names(${prefix} part_violations)
        list(APPEND violations ${part_violations})
    endif()
    if("unit" IN_LIST parts)
        a0_settings_write_mask(${prefix} masked part_violations)
        list(APPEND violations ${part_violations})
        # The record-file functions and the send stand at the two headers of the shared write path, as often as the table says; the rest of
        # the restricted names stays as it is.
        set(allowed_on "${allowed_once}")
        list(TRANSFORM allowed_on APPEND "|${settings_write_write_header}|2" REGEX "^CreateFile[|]")
        list(TRANSFORM allowed_on APPEND "|${settings_write_write_header}|2" REGEX "^ReadFile[|]")
        list(TRANSFORM allowed_on APPEND "|${settings_write_write_header}|1" REGEX "^WriteFile[|]")
        list(TRANSFORM allowed_on APPEND "|${settings_write_write_header}|1" REGEX "^FlushFileBuffers[|]")
        list(TRANSFORM allowed_on APPEND "|${settings_write_write_header}|1" REGEX "^CreateDirectory[|]")
        list(TRANSFORM allowed_on APPEND "|${settings_write_access_header}|1" REGEX "^SendCommand[|]")
        set(allowed_once "${allowed_on}")
        set(${prefix}_ALLOWED_READS "${root_lower}/${settings_write_read_header}" "${root_lower}/${settings_write_write_header}"
            "${root_lower}/${settings_write_access_header}")
        a0_settings_write_generic(${prefix} "${masked}" part_violations)
        list(APPEND violations ${part_violations})
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The disabled unit: its files (the checks of every unit run on it in the loop of the main file, and in a0_settings_write_off_violations).
function(a0_settings_write_off_violations prefix parts out)
    set(violations "")
    if("files" IN_LIST parts)
        a0_settings_write_files(${prefix} "${settings_write_off_files}" "the disabled settings write unit" part_violations)
        list(APPEND violations ${part_violations})
    endif()
    if("unit" IN_LIST parts)
        a0_join_sections(${prefix} ".*" "<none>" joined)
        a0_settings_write_generic(${prefix} "${joined}" part_violations)
        list(APPEND violations ${part_violations})
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The unit that the option chooses: the opt-in build has the enabled unit and not the disabled one, the standard build the other way.
function(a0_settings_write_choice names enabled out)
    if(enabled)
        set(wanted ${settings_write_enabled_unit})
        set(unwanted ${settings_write_disabled_unit})
    else()
        set(wanted ${settings_write_disabled_unit})
        set(unwanted ${settings_write_enabled_unit})
    endif()
    set(violations "")
    if(NOT "${wanted}" IN_LIST names OR "${unwanted}" IN_LIST names)
        list(APPEND violations "the Agent does not compile exactly the settings write source of its option (${wanted}.cpp)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
# The raw text of the source of the unit of the option (comments taken out): its directives, the calls of its entrances, the whole functions.
function(a0_settings_write_cpp text out)
    set(violations "")
    a0_settings_write_encode("${text}" encoded)
    string(REGEX MATCHALL "\n[ \t]*#[^\n]*" found "\n${encoded}")
    set(directives "")
    foreach(directive IN LISTS found)
        string(REGEX REPLACE "^\n[ \t]*#[ \t]*" "#" directive "${directive}")
        string(REGEX REPLACE "[ \t]+" " " directive "${directive}")
        string(STRIP "${directive}" directive)
        list(APPEND directives "${directive}")
    endforeach()
    foreach(directive IN LISTS directives)
        if(NOT directive IN_LIST settings_write_cpp_directives)
            list(APPEND violations "the settings write source has the directive '${directive}', which is not on its list")
        endif()
    endforeach()
    foreach(expected IN LISTS settings_write_cpp_directives)
        set(number 0)
        foreach(directive IN LISTS directives)
            if("${directive}" STREQUAL "${expected}")
                math(EXPR number "${number}+1")
            endif()
        endforeach()
        if(NOT number EQUAL 1)
            list(APPEND violations "the settings write source has the directive '${expected}' ${number} times (once)")
        endif()
    endforeach()
    foreach(row IN LISTS settings_write_cpp_calls)
        string(REPLACE "|" ";" fields "${row}")
        list(GET fields 0 name)
        list(GET fields 1 wanted)
        a0_identifiers_with("${text}" "${name}" exact others)
        if(NOT exact EQUAL wanted)
            list(APPEND violations "${name} stands ${exact} times in the settings write source (exactly ${wanted})")
        endif()
    endforeach()
    a0_settings_write_canon("${text}" canonical)
    foreach(line IN LISTS settings_write_fixed_lines)
        a0_settings_write_canon("${line}" canonical_line)
        a0_count_literal("${canonical}" "${canonical_line}" number)
        if(NOT number EQUAL 1)
            list(APPEND violations "the line '${line}' stands ${number} times in the settings write source (once)")
        endif()
    endforeach()
    foreach(index RANGE 1 ${settings_write_pin_count})
        set(label "${settings_write_pin_${index}_label}")
        a0_settings_write_canon("${settings_write_pin_${index}_signature}" canonical_signature)
        a0_settings_write_canon("${settings_write_pin_${index}_body}" canonical_body)
        a0_count_literal("${canonical}" "${canonical_signature}" number)
        if(NOT number EQUAL 1)
            list(APPEND violations "${label} is defined ${number} times in the settings write source (once)")
            continue()
        endif()
        string(FIND "${canonical}" "${canonical_signature}" at)
        string(LENGTH "${canonical_signature}" signature_length)
        math(EXPR start "${at}+${signature_length}")
        a0_balanced("${canonical}" ${start} "{" "}" seen)
        if(NOT "${seen}" STREQUAL "${canonical_body}")
            list(APPEND violations "${label} is not the fixed function of the settings write source")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The call expressions of the record files and of the send, in the text of the two headers.
function(a0_settings_write_expressions write_text access_text out)
    set(violations "")
    a0_settings_write_canon("${write_text}" canonical_write)
    a0_settings_write_canon("${access_text}" canonical_access)
    foreach(index RANGE 1 ${settings_write_expression_count})
        a0_settings_write_canon("${settings_write_expression_${index}_text}" canonical_expression)
        if(settings_write_expression_${index}_header EQUAL 1)
            a0_count_literal("${canonical_write}" "${canonical_expression}" number)
        else()
            a0_count_literal("${canonical_access}" "${canonical_expression}" number)
        endif()
        if(NOT number EQUAL 1)
            list(APPEND violations "the expression '${settings_write_expression_${index}_text}' of the settings write stands ${number} times (once)")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The #define and #undef lines of the raw text of the files of the unit of the option.
function(a0_settings_write_defines prefix out)
    set(violations "")
    foreach(row IN LISTS settings_write_defines)
        string(REPLACE "|" ";" fields "${row}")
        list(GET fields 0 relative)
        list(GET fields 1 wanted_defines)
        list(GET fields 2 wanted_undefs)
        a0_settings_write_text_of(${prefix} "${relative}" text)
        string(REGEX MATCHALL "\n[ \t]*#[ \t]*define" defines "${text}")
        string(REGEX MATCHALL "\n[ \t]*#[ \t]*undef" undefs "${text}")
        list(LENGTH defines defined)
        list(LENGTH undefs undefined)
        get_filename_component(file_name "${relative}" NAME)
        if(NOT defined EQUAL wanted_defines OR NOT undefined EQUAL wanted_undefs)
            list(APPEND violations "${file_name} has ${defined} #define and ${undefined} #undef lines (${wanted_defines} and ${wanted_undefs})")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# Everything of the unit of the option that is read as raw text. `prefix`: the sections of its files (a0_settings_write_probe).
function(a0_settings_write_raw_violations prefix out)
    set(violations "")
    a0_settings_write_text_of(${prefix} "${settings_write_enabled_cpp}" cpp_text)
    a0_settings_write_text_of(${prefix} "${settings_write_write_header}" write_text)
    a0_settings_write_text_of(${prefix} "${settings_write_access_header}" access_text)
    a0_settings_write_cpp("${cpp_text}" cpp_violations)
    a0_settings_write_expressions("${write_text}" "${access_text}" expression_violations)
    a0_settings_write_defines(${prefix} define_violations)
    set(${out} ${cpp_violations} ${expression_violations} ${define_violations} PARENT_SCOPE)
endfunction()

# The disabled unit and the boundary header, whole.
function(a0_settings_write_off_raw_violations prefix out)
    set(violations "")
    a0_settings_write_text_of(${prefix} "${settings_write_disabled_cpp}" cpp_text)
    a0_settings_write_text_of(${prefix} "${settings_write_boundary_header}" header_text)
    a0_settings_write_canon("${cpp_text}" seen_cpp)
    a0_settings_write_canon("${settings_write_disabled_text}" wanted_cpp)
    if(NOT "${seen_cpp}" STREQUAL "${wanted_cpp}")
        list(APPEND violations "the disabled settings write source is not the fixed text")
    endif()
    a0_settings_write_canon("${header_text}" seen_header)
    a0_settings_write_canon("${settings_write_header_text}" wanted_header)
    if(NOT "${seen_header}" STREQUAL "${wanted_header}")
        list(APPEND violations "the boundary header of the settings write is not the fixed text")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The statement of the main that builds the boundary: the fixed text once, the factory named once, the field named once (text: the main
# without comments).
function(a0_settings_write_main text out)
    set(violations "")
    a0_settings_write_canon("${text}" canonical)
    a0_settings_write_canon("${settings_write_main_statement}" canonical_statement)
    a0_count_literal("${canonical}" "${canonical_statement}" number)
    if(NOT number EQUAL 1)
        list(APPEND violations "the statement that builds the settings write boundary stands ${number} times in the main (the fixed text, once)")
    endif()
    a0_identifiers_with("${text}" "MakeWpdAgentSettingsWrite" exact others)
    if(NOT exact EQUAL 1 OR others)
        list(APPEND violations "MakeWpdAgentSettingsWrite stands ${exact} times in the main (once, in that statement)")
    endif()
    a0_identifiers_with("${text}" "settings_write" exact others)
    if(NOT exact EQUAL 1)
        list(APPEND violations "settings_write stands ${exact} times in the main (once, in that statement)")
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# ---------------------------------------------------------------------------------------------------------------------------
# What the Agent shares of the settings write outside its own source (#351, #416): read over every C++ file of src, and of tests, as raw text
# (comments taken out), in both builds.
#   Entrances    the factory (MakeWpdAgentSettingsWrite), the entrance over a given record and access (MakeWpdAgentSettingsWriteOver), the extras
#                that the boundary carries (WpdAgentSettingsWriteExtras), the read of the capture hold (ReadKnownSettingsWriteHold) and the discovery
#                of the attached cameras (FindAttachedD810s) stand at the files of settings_write_entrance_rows and as often as it says. The entrance
#                is named in the boundary header (its declaration) and in the unit of the option (its definition and the call of its factory) and
#                nowhere else: not in the disabled unit, the main, the session or the product still. The extras stand in the boundary header and in
#                the unit of the option only. A word of those families that a row does not name at its file is refused.
#   Derived      a class that derives from the record (D810SettingsJournal) or from the camera access (D810SettingsCameraAccess) is one of
#                settings_write_derived_rows; a class that is added, or one of them that stops deriving, is refused.
#   Tests        no C++ file of tests names the factory: it opens the real record of the settings folder and looks for the real cameras. A test goes
#                in through the entrance with its own record and access.
set(settings_write_main_cpp src/phase0/wpd_camera_agent_main.cpp)
set(settings_write_session_header src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v3_session.hpp)
set(settings_write_still_header src/phase0/include/a0/phase0/experimental/wpd_agent_product_still.hpp)
set(settings_write_attached_header src/phase0/include/a0/phase0/experimental/wpd_attached_d810s.hpp)
set(settings_write_destination_cpp src/phase0/wpd_agent_recording_destination.cpp)
set(settings_write_entrance_families "MakeWpdAgentSettingsWrite|WpdAgentSettingsWriteExtras|ReadKnownSettingsWriteHold|FindAttachedD810s")
set(settings_write_derived_bases "D810SettingsJournal|D810SettingsCameraAccess")
# identifier|path|count|path|count: every identifier that holds one of the words above, at its files, as often as listed.
set(settings_write_entrance_rows
    "MakeWpdAgentSettingsWrite|${settings_write_boundary_header}|1|${settings_write_enabled_cpp}|1|${settings_write_disabled_cpp}|1|${settings_write_main_cpp}|1"
    "MakeWpdAgentSettingsWriteOver|${settings_write_boundary_header}|1|${settings_write_enabled_cpp}|2"
    "WpdAgentSettingsWriteExtras|${settings_write_boundary_header}|2|${settings_write_enabled_cpp}|4"
    "ReadKnownSettingsWriteHold|${settings_write_session_header}|2|${settings_write_still_header}|1|${settings_write_main_cpp}|1"
    "FindAttachedD810s|${settings_write_attached_header}|1|${settings_write_destination_cpp}|1|${settings_write_enabled_cpp}|1")
# class|base|path: the classes of src that derive from the record or from the camera access. The last three are the development window's own.
set(settings_write_derived_rows
    "UnavailableJournal|D810SettingsJournal|${settings_write_enabled_cpp}"
    "AgentCameraAccess|D810SettingsCameraAccess|${settings_write_enabled_cpp}"
    "D810SettingsFileJournal|D810SettingsJournal|${settings_write_write_header}"
    "WpdSettingsWriteCameraAccess|D810SettingsCameraAccess|${settings_write_access_header}"
    "D810TrackedCameraAccess|D810SettingsCameraAccess|src/phase0/include/a0/phase0/experimental/d810_settings_write_screen.hpp"
    "UnavailableSettingsWriteJournal|D810SettingsJournal|src/phase0/experimental/wpd_settings_write_ui.hpp"
    "NoCameraSettingsAccess|D810SettingsCameraAccess|src/phase0/experimental/wpd_settings_write_ui.hpp"
    "BlockingSettingsAccess|D810SettingsCameraAccess|src/phase0/experimental/wpd_settings_write_ui.hpp")

# The C++ files under `folders` (relative to the repository root) that name a word of `families` (a regular expression), as sections of the caller:
# ${prefix}_COUNT, ${prefix}_PATH_<i> (relative to the repository root), ${prefix}_TEXT_<i> (comments taken out) and ${prefix}_SCANNED, the number of
# files that were read. A file that names none of the words is read and not kept.
function(a0_settings_write_mentions prefix families folders)
    set(count 0)
    set(scanned 0)
    string(LENGTH "${root_path}/" prefix_length)
    foreach(folder IN LISTS folders)
        file(GLOB_RECURSE found "${root_path}/${folder}/*.hpp" "${root_path}/${folder}/*.cpp" "${root_path}/${folder}/*.h")
        foreach(path IN LISTS found)
            math(EXPR scanned "${scanned}+1")
            file(READ "${path}" raw)
            if(NOT raw MATCHES "${families}")
                continue()
            endif()
            string(REPLACE "\r\n" "\n" raw "${raw}")
            a0_strip_comments("${raw}" stripped)
            string(SUBSTRING "${path}" ${prefix_length} -1 relative)
            math(EXPR count "${count}+1")
            set(${prefix}_PATH_${count} "${relative}" PARENT_SCOPE)
            set(${prefix}_TEXT_${count} "${stripped}" PARENT_SCOPE)
        endforeach()
    endforeach()
    set(${prefix}_COUNT ${count} PARENT_SCOPE)
    set(${prefix}_SCANNED ${scanned} PARENT_SCOPE)
endfunction()

# The identifiers that hold a word of `families`, counted at each file of the sections `prefix`, against `rows` (identifier|path|count|path|count). A
# listed identifier at another number, and one that no row names at that file, are refused (as a0_settings_write_names does for the shared write path).
function(a0_settings_write_mention_counts prefix families rows out)
    set(violations "")
    set(found_keys "")
    if(${prefix}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${prefix}_COUNT})
            set(relative "${${prefix}_PATH_${section}}")
            string(REGEX MATCHALL "[A-Za-z0-9_]*(${families})[A-Za-z0-9_]*" identifiers "${${prefix}_TEXT_${section}}")
            foreach(identifier IN LISTS identifiers)
                string(MAKE_C_IDENTIFIER "${identifier}@${relative}" key)
                if(NOT DEFINED swm_${key})
                    set(swm_${key} 0)
                    set(swm_name_${key} "${identifier}")
                    set(swm_path_${key} "${relative}")
                    list(APPEND found_keys "${key}")
                endif()
                math(EXPR swm_${key} "${swm_${key}}+1")
            endforeach()
        endforeach()
    endif()
    set(expected_keys "")
    foreach(row IN LISTS ${rows})
        string(REPLACE "|" ";" fields "${row}")
        list(GET fields 0 identifier)
        list(LENGTH fields field_count)
        math(EXPR last "${field_count}-2")
        foreach(index RANGE 1 ${last} 2)
            math(EXPR count_index "${index}+1")
            list(GET fields ${index} relative)
            list(GET fields ${count_index} wanted)
            string(MAKE_C_IDENTIFIER "${identifier}@${relative}" key)
            list(APPEND expected_keys "${key}")
            set(seen 0)
            if(DEFINED swm_${key})
                set(seen ${swm_${key}})
            endif()
            if(NOT seen EQUAL wanted)
                get_filename_component(file_name "${relative}" NAME)
                list(APPEND violations "${identifier} stands ${seen} times in ${file_name} (exactly ${wanted})")
            endif()
        endforeach()
    endforeach()
    foreach(key IN LISTS found_keys)
        if(NOT key IN_LIST expected_keys)
            get_filename_component(file_name "${swm_path_${key}}" NAME)
            list(APPEND violations "${swm_name_${key}} stands in ${file_name}, which is not allowed it")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The classes that derive from the record or from the camera access, in the sections `prefix`, against settings_write_derived_rows.
function(a0_settings_write_derived prefix out)
    set(violations "")
    set(found "")
    if(${prefix}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${prefix}_COUNT})
            set(relative "${${prefix}_PATH_${section}}")
            string(REGEX MATCHALL "(class|struct)[ \t\r\n]+[A-Za-z0-9_]+[ \t\r\n]*(final)?[ \t\r\n]*:[^{;]*(${settings_write_derived_bases})" heads
                "${${prefix}_TEXT_${section}}")
            foreach(head IN LISTS heads)
                string(REGEX MATCH "^(class|struct)[ \t\r\n]+[A-Za-z0-9_]+" opening "${head}")
                string(REGEX REPLACE "^(class|struct)[ \t\r\n]+" "" class_name "${opening}")
                string(REGEX MATCH "(${settings_write_derived_bases})$" base "${head}")
                list(APPEND found "${class_name}|${base}|${relative}")
            endforeach()
        endforeach()
    endif()
    foreach(item IN LISTS found)
        if(NOT item IN_LIST settings_write_derived_rows)
            string(REPLACE "|" ";" fields "${item}")
            list(GET fields 0 class_name)
            list(GET fields 1 base)
            list(GET fields 2 relative)
            get_filename_component(file_name "${relative}" NAME)
            list(APPEND violations "${class_name} derives from ${base} in ${file_name}, which is not on the list of the derived classes")
        endif()
    endforeach()
    foreach(row IN LISTS settings_write_derived_rows)
        if(NOT row IN_LIST found)
            string(REPLACE "|" ";" fields "${row}")
            list(GET fields 0 class_name)
            list(GET fields 1 base)
            list(GET fields 2 relative)
            get_filename_component(file_name "${relative}" NAME)
            list(APPEND violations "${class_name} no longer derives from ${base} in ${file_name}, which is on the list of the derived classes")
        endif()
    endforeach()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The sources of the tests do not name the factory (the sections `prefix` hold the files of tests that name MakeWpdAgentSettingsWrite or a longer name).
function(a0_settings_write_tests_violations prefix out)
    set(violations "")
    if(${prefix}_SCANNED LESS 100)
        list(APPEND violations "only ${${prefix}_SCANNED} C++ files of tests were read: the check of the factory may be blind")
    endif()
    if(${prefix}_COUNT GREATER 0)
        foreach(section RANGE 1 ${${prefix}_COUNT})
            a0_identifiers_with("${${prefix}_TEXT_${section}}" "MakeWpdAgentSettingsWrite" exact others)
            if(exact GREATER 0)
                get_filename_component(file_name "${${prefix}_PATH_${section}}" NAME)
                list(APPEND violations "the test source ${file_name} names the factory MakeWpdAgentSettingsWrite ${exact} times (never: it opens the real record and looks for the real cameras)")
            endif()
        endforeach()
    endif()
    set(${out} "${violations}" PARENT_SCOPE)
endfunction()

# The sections of src and of tests that name these words, read once for the checks and for the copies that are changed on purpose.
a0_settings_write_mentions(swm_src "${settings_write_entrance_families}|${settings_write_derived_bases}" src)
a0_settings_write_mentions(swm_tests "MakeWpdAgentSettingsWrite" tests)

# The sections of the files of both units, made of the files themselves (also in the build that compiles one of them only): the raw checks
# read these, and the copies that are changed on purpose are made of them.
a0_settings_write_probe(swp_on "${settings_write_on_files}")
a0_settings_write_probe(swp_off "${settings_write_off_files}")
