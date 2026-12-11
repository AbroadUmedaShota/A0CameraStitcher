#pragma once
// The development preview's own decisions around the settings write screen as they stood in its window before they moved to
// the shared parts (src/phase0/experimental/wpd_settings_write_ui.hpp at ef15f5cf: SettingsPanelLiveStoppable,
// SettingsPanelMayStopLive, SettingsPanelWillRestartLive, the open and close handlers of the panel, the pending part of the timer,
// the button states of the timer, RebuildSettingsPanelCombos, SyncSettingsPanelSelection, SettingsPanelWriteButtonText, the
// cancel and confirm lines and SettingsWriteHoldsWindow). The expressions are copied from that window, with its globals made
// fields of WindowBefore and its Win32 calls taken out; the words are the same characters. The tests put these beside the shared
// functions (d810_settings_write_screen.hpp) and expect the same answers and the same words. Test code only.
#include "a0/phase0/experimental/d810_settings_write_screen.hpp"
#include <array>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace settings_write_window_reference {
using namespace a0::phase0::experimental;
using Clock = std::chrono::steady_clock;

// The window's globals that its decisions read.
struct WindowBefore {
    bool preview_joined{}, closing{};
    bool can_focus_a{}, can_focus_b{};          // CanFocus(*cameras[i])
    bool capture_restart_blocked{}, settings_close_failed{};
    bool capture_pending{}, capture_future_valid{};
    bool settings_future_valid{};               // the stage A read (part of SettingsReadBusy)
    bool live_stopped_and_closed{};             // LiveStoppedAndClosed()
    bool ready{};                               // CanReadSettings()
    bool settings_panel_open_pending{}, settings_panel_stopped_live{};
    Clock::time_point settings_panel_pending_since{};
    unsigned settings_panel_auto_stops{}, settings_panel_auto_restarts{};
};

inline bool SettingsPanelLiveStoppable(const WindowBefore& w) { return !w.preview_joined && !w.closing && w.can_focus_a && w.can_focus_b; }
inline bool SettingsPanelMayStopLive(const WindowBefore& w, const D810SettingsWriteScreen& screen) {
    if (w.settings_panel_open_pending) return false;
    return SettingsPanelLiveStoppable(w) && screen.Status().capture_allowed && !w.capture_restart_blocked && !w.settings_close_failed && !w.capture_pending &&
        !w.capture_future_valid && screen.PanelOpenOffered(true);
}
inline bool SettingsReadBusy(const WindowBefore& w, const D810SettingsWriteScreen& screen) { return w.settings_future_valid || screen.Busy(); }
inline bool SettingsPanelWillRestartLive(const WindowBefore& w, const D810SettingsWriteScreen& screen) {
    if (!w.settings_panel_stopped_live) return false;
    return !w.closing && screen.Status().capture_allowed && screen.PanelCamerasWereFine() && !w.capture_restart_blocked && !w.settings_close_failed &&
        !SettingsReadBusy(w, screen) && w.live_stopped_and_closed;
}
inline void ClearSettingsPanelLiveFlags(WindowBefore& w) {
    w.settings_panel_open_pending = false;
    w.settings_panel_stopped_live = false;
}

// The open handler: what it did. `stop_taken`: whether the "ライブ停止" path counted a stop (manual_preview_stops went up by one).
struct OpenOutcome {
    enum Kind { ReadNow, StopLive, Refused } kind{Refused};
    std::wstring status_added; // added to capture_status after the stop was taken
    std::wstring status;       // capture_status set by a refusal
    std::vector<std::string> log;
};
inline OpenOutcome PressOpen(WindowBefore& w, const D810SettingsWriteScreen& screen, bool stop_taken, Clock::time_point now) {
    OpenOutcome out;
    const bool ready = w.ready;
    if (ready) {
        out.kind = OpenOutcome::ReadNow;
    } else if (SettingsPanelMayStopLive(w, screen)) {
        out.kind = OpenOutcome::StopLive;
        if (stop_taken) {
            w.settings_panel_open_pending = true;
            w.settings_panel_stopped_live = true;
            w.settings_panel_pending_since = now;
            ++w.settings_panel_auto_stops;
            out.status_added = L"（止まったら、両台の設定を読んで、設定の画面を開きます）";
            out.log.push_back("settings_write_ui_panel_live_stop=1 capture_requests=0 setting_writes=0");
        }
    } else if (!screen.Status().capture_allowed) {
        out.status = L"撮影を止めている間は、設定の画面を開くために、ライブを自動では止めません。先に「ライブ停止」を押してください。";
    } else
        out.status = L"今は設定の画面を開けません（撮影・読み取りの途中、または両台の切断を確かめられていません）。";
    return out;
}

// The close handler.
struct CloseOutcome {
    bool offered{};
    bool restart{};
    std::wstring status;       // capture_status after a close that leaves Live stopped
    std::wstring status_added; // added to capture_status after the restart was sent
    std::vector<std::string> log;
};
inline CloseOutcome PressClose(WindowBefore& w, D810SettingsWriteScreen& screen) {
    CloseOutcome out;
    if (screen.PanelCloseOffered()) {
        out.offered = true;
        const bool restart = SettingsPanelWillRestartLive(w, screen);
        const bool stopped_by_panel = w.settings_panel_stopped_live;
        screen.ClosePanel();
        const std::wstring closed = screen.StatusLine();
        if (restart) {
            out.restart = true;
            ++w.settings_panel_auto_restarts;
            out.log.push_back("settings_write_ui_panel_live_restart=1 setting_writes=0");
            out.status_added = L" " + closed;
        } else {
            ClearSettingsPanelLiveFlags(w);
            const wchar_t* why = w.settings_close_failed ? L" カメラとの接続を閉じられなかったため、ライブは再開できません。この画面を閉じて、本体・USB接続を確認してください。" :
                w.capture_restart_blocked ? L" 撮影に失敗したあとのため、ライブは再開できません。この画面を閉じて、もう一度起動してください。" :
                !screen.Status().capture_allowed ? L" 撮影を止めているため、ライブは自動では再開しません。「ライブ再開」で再開できます。" :
                !stopped_by_panel ? L" ライブは止まったままです（この画面を開く前から止まっていたため、自動では再開しません）。「ライブ再開」で再開できます。" :
                L" ライブは止まったままです。「ライブ再開」で再開できます。";
            out.status = closed + why;
        }
    }
    return out;
}

// The pending part of the timer (before the read it asks for), then the line after it.
struct PendingOutcome {
    enum Kind { None, GaveUp, ReadNow } kind{None};
    std::wstring status;
    std::vector<std::string> log;
};
inline PendingOutcome PendingTick(WindowBefore& w, const D810SettingsWriteScreen& screen, Clock::time_point now) {
    PendingOutcome out;
    const bool ready = w.ready;
    if (w.settings_panel_open_pending) {
        const bool too_long = now - w.settings_panel_pending_since > std::chrono::seconds{30};
        if (w.closing || w.capture_pending || w.capture_future_valid || w.capture_restart_blocked || w.settings_close_failed || !screen.Status().capture_allowed || too_long) {
            ClearSettingsPanelLiveFlags(w);
            out.kind = PendingOutcome::GaveUp;
            out.status = too_long ? L"設定の画面は開きませんでした。ライブの停止が終わらなかったためです。ライブが止まったら「両台の設定を読む」か「カメラの設定」を、動いていれば「ライブ停止」を押してください。" :
                L"設定の画面は開きませんでした。撮影の止めが掛かっているか、撮影の失敗・窓を閉じる途中・切断の失敗のためです。ライブは「ライブ停止」「ライブ再開」で操作できます。";
            out.log.push_back("settings_write_ui_panel_open_given_up=1 setting_writes=0");
        } else if (ready) {
            w.settings_panel_open_pending = false;
            out.kind = PendingOutcome::ReadNow;
        }
    }
    return out;
}
inline void SettleAfterTick(WindowBefore& w, const D810SettingsWriteScreen& screen) {
    if (!screen.PanelOpen() && !w.settings_panel_open_pending && !screen.Busy()) w.settings_panel_stopped_live = false;
}

// The button states of the timer, in the shared struct. `confirm_pressable`: SettingsWriteConfirmPressable(...).
inline D810SettingsControlStates ButtonStates(const WindowBefore& w, const D810SettingsWriteScreen& screen, bool confirm_pressable,
    const std::array<std::array<bool, kD810ChoiceItemCount>, 2>& cell_broken = {}) {
    D810SettingsControlStates out;
    const bool ready = w.ready, shown = w.preview_joined && !w.closing;
    const bool confirming = screen.Step() == D810WriteScreenStep::Confirming;
    out.copy = {shown, screen.CopyOffered(ready)};
    out.reread = {shown, screen.RereadOffered(ready)};
    out.confirm = {shown && confirming, screen.ConfirmOffered(ready) && confirm_pressable};
    out.discard = {shown && confirming, confirming && !screen.Busy()};
    const bool panel = screen.PanelOpen(), panel_shown = shown && panel;
    out.panel_open = {!panel && !w.closing && !confirming && (shown || w.settings_panel_open_pending || SettingsPanelLiveStoppable(w)),
        !w.settings_panel_open_pending && (screen.PanelOpenOffered(ready) || SettingsPanelMayStopLive(w, screen))};
    out.panel_close = {panel_shown && !confirming, screen.PanelCloseOffered()};
    out.panel_close_label = SettingsPanelWillRestartLive(w, screen) ? L"閉じてライブに戻る" : L"設定の画面を閉じる";
    out.panel_cancel = {panel_shown && !confirming, screen.PanelEditable() && screen.PanelEntryCount() > 0};
    out.panel_write = {panel_shown && !confirming, screen.ChosenOffered(ready)};
    out.panel_write_label = std::to_wstring(screen.PanelDirty()) + L" 件を書き込む…";
    const auto* model = screen.Panel();
    for (int camera = 0; camera < 2; ++camera)
        for (int item = 0; item < static_cast<int>(kD810ChoiceItemCount); ++item) {
            const bool editable = panel_shown && model && !cell_broken[camera][item] && screen.PanelEditable() &&
                model->At(camera == 0 ? D810Camera::A : D810Camera::B, static_cast<D810ChoiceItem>(item)).Editable();
            out.picks[camera][item] = {panel_shown, editable};
        }
    for (int item = 0; item < static_cast<int>(kD810ChoiceItemCount); ++item)
        out.same_as_a[item] = {panel_shown, panel_shown && screen.PanelSameAsAOffered(static_cast<D810ChoiceItem>(item))};
    return out;
}

// The window's WidenUtf8 (fixed_composite_text.hpp): a string that is not UTF-8 throws.
inline std::wstring WidenUtf8(std::string_view text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) throw std::invalid_argument("text is not UTF-8");
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}
// RebuildSettingsPanelCombos: the entries it added to one drop-down (every add succeeding).
inline std::vector<std::pair<std::wstring, std::optional<std::int64_t>>> ComboEntries(const D810PanelCell& cell) {
    std::vector<std::pair<std::wstring, std::optional<std::int64_t>>> out;
    const auto add = [&](const std::wstring& text, std::optional<std::int64_t> value) { out.emplace_back(text, value); };
    if (!cell.readable) {
        add(L"読めません", std::nullopt);
        return out;
    }
    if (!cell.current_choosable) add(WidenUtf8(cell.current_text), std::nullopt);
    for (const auto& option : cell.options) add(WidenUtf8(option.label), option.value);
    return out;
}
// SyncSettingsPanelSelection: the entry it selected for one drop-down whose entries carry `values`.
inline int SelectedEntry(const std::vector<std::optional<std::int64_t>>& values, const std::optional<std::int64_t>& shown) {
    const int count = static_cast<int>(values.size());
    int index = -1, first_unpickable = -1;
    for (int k = 0; k < count; ++k) {
        const auto value = values[static_cast<std::size_t>(k)];
        if (!value) {
            if (first_unpickable < 0) first_unpickable = k;
            continue;
        }
        if (shown && *value == *shown) {
            index = k;
            break;
        }
    }
    if (index < 0) index = first_unpickable;
    return index;
}
// The lines of the cancel and confirm handlers.
inline std::wstring CancelLine(std::size_t dropped, const D810SettingsWriteScreen& screen) {
    return dropped ? L"変更予定 " + std::to_wstring(dropped) + L" 件を取り消しました。何も書いていません。" : screen.PanelSummaryText();
}
inline std::wstring ConfirmStartedLine(const D810SettingsWriteScreen& screen, bool ready) {
    return screen.RunIsChosen() ? screen.OfferText(ready) : L"CAM-B に書いています（項目ごとに1回だけ）…";
}
inline std::wstring StatusOrOffer(const D810SettingsWriteScreen& screen, bool ready) {
    return screen.StatusLine().empty() ? screen.OfferText(ready) : screen.StatusLine();
}
inline std::string PickLog(int camera, int item, bool accepted) {
    return std::string("settings_write_ui_pick item=") + D810WriteItemOf(D810ChoiceWriteItem(static_cast<D810ChoiceItem>(item))).name + " camera=" +
        D810CameraAlias(camera == 0 ? D810Camera::A : D810Camera::B) + " accepted=" + std::to_string(accepted) + " setting_writes=0 camera_operations=0";
}
inline std::string SameAsALog(D810ChoiceItem item, bool accepted) {
    return std::string("settings_write_ui_pick_same_as_a item=") + D810WriteItemOf(D810ChoiceWriteItem(item)).name + " accepted=" + std::to_string(accepted) +
        " setting_writes=0 camera_operations=0";
}

// SettingsWriteHoldsWindow, with the window title and the log line it set returned.
struct WaitBefore {
    bool wait_shown{}, stuck_shown{};
    Clock::time_point wait_since{};
    std::chrono::milliseconds stuck_limit{150000};
    unsigned stuck_notices{};
};
struct WaitOutcome {
    bool holds{};
    std::wstring status, title;
    std::vector<std::string> log;
};
inline WaitOutcome HoldsWindow(WaitBefore& w, bool busy, Clock::time_point now) {
    WaitOutcome out;
    if (!busy) return out;
    if (!w.wait_shown) {
        w.wait_shown = true;
        w.wait_since = now;
        out.status = L"設定の書き込み・読み直しの終わりを待っています。終わるまで USB を抜かず、本体の電源を切らないでください。";
        out.title = L"A0 - 設定の書き込みの終わりを待っています（USB を抜かないでください）";
    } else if (!w.stuck_shown && now - w.wait_since >= w.stuck_limit) {
        w.stuck_shown = true;
        ++w.stuck_notices;
        out.status = L"応答がありません。タスクマネージャーでこのプログラムを終わらせてから、本体の電源を入れ直してください。"
                     L"次の起動では撮影が止まったまま始まる事があります。読み直して一致を確かめるまでは撮らないでください。";
        out.title = L"A0 - 応答がありません（設定の書き込み・読み直しが終わりません）";
        out.log.push_back("settings_write_window_stuck=1 waited_seconds=" +
            std::to_string(std::chrono::duration_cast<std::chrono::seconds>(now - w.wait_since).count()) + " forced_close=0");
    }
    out.holds = true;
    return out;
}

// The window's state as the shared parts read it.
inline D810SettingsHostConditions HostOf(const WindowBefore& w) {
    D810SettingsHostConditions host;
    host.ready = w.ready;
    host.shown = w.preview_joined && !w.closing;
    host.live_stoppable = SettingsPanelLiveStoppable(w);
    host.live_stopped_and_closed = w.live_stopped_and_closed;
    host.capture_running = w.capture_pending || w.capture_future_valid;
    host.capture_failed = w.capture_restart_blocked;
    host.close_failed = w.settings_close_failed;
    host.closing = w.closing;
    host.other_read_busy = w.settings_future_valid;
    return host;
}
// Every combination of the window's booleans that its decisions read (13 of them: 8192 states).
inline constexpr unsigned kWindowStateBits = 13;
inline WindowBefore WindowState(unsigned bits) {
    WindowBefore w;
    const auto bit = [&](unsigned n) { return ((bits >> n) & 1U) != 0; };
    w.preview_joined = bit(0);
    w.closing = bit(1);
    w.can_focus_a = bit(2);
    w.can_focus_b = bit(3);
    w.capture_restart_blocked = bit(4);
    w.settings_close_failed = bit(5);
    w.capture_pending = bit(6);
    w.capture_future_valid = bit(7);
    w.settings_future_valid = bit(8);
    w.live_stopped_and_closed = bit(9);
    w.ready = bit(10);
    w.settings_panel_open_pending = bit(11);
    w.settings_panel_stopped_live = bit(12);
    return w;
}
} // namespace settings_write_window_reference
