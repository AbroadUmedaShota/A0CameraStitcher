#pragma once
// The screen of the camera settings write (#416 stage B, ADR-0038): which
// controller call each button makes, what the operator is shown before and
// after a copy, and the admission of a capture. No window code: the development
// preview draws it (src/phase0/experimental/wpd_settings_write_ui.hpp), and the
// contract tests drive it with their tables and synthetic cameras.
//
// Threads: one thread (the screen's) calls every member. One worker thread at a
// time runs one controller call (the read for a plan, Execute or Reread);
// while it runs nothing else calls the controller, and its result comes back
// through a future (D810SettingsWriteController is not thread-safe and relies
// on this). The controller's Confirm is called from ConfirmShownPlan only, and
// the screen calls that from its confirm button only.
//
// There is no "undo" and no other way in. The values an operator picks in the panel are a draft: they reach a camera only as a
// plan that the confirm button confirms (D810SettingsWriteController::PlanChosen, then Confirm and Execute).
//
// What the development preview decided in its window around the screen is here as well, without a window, so that the preview
// and the camera agent call the same functions (after the class): the host's conditions (D810SettingsHostConditions), the panel's
// stop and restart of Live (D810SettingsPanelLiveHold), which of the 23 controls stands, may be pressed and what it is called
// (D810SettingsControls), the entries of a drop-down (D810PanelCellEntries), the lines said after a press, and the words of a
// host that waits for a write to end before it closes (D810SettingsCloseWait). The words are the preview's, unchanged.
//
// No conditional compilation (the camera agent reads only files without it). The development preview reaches this header only
// through its entry, src/phase0/experimental/wpd_settings_write_preview_entry.hpp, which refuses to compile without
// A0_ENABLE_WPD_SETTINGS_WRITE.
#include "a0/phase0/experimental/wpd_settings_write.hpp"
#include <algorithm>
#include <array>
#include <future>
#include <string>
#include <string_view>

namespace a0::phase0::experimental {
// --- Words on the screen ---------------------------------------------------------------
inline std::wstring D810WidenAscii(std::string_view text) {
    std::wstring out;
    out.reserve(text.size());
    for (const char c : text) out.push_back(static_cast<unsigned char>(c) < 0x80 ? static_cast<wchar_t>(c) : L'?');
    return out;
}
inline const wchar_t* D810WriteItemLabel(D810WriteItem item) {
    switch (item) {
    case D810WriteItem::ExposureMode: return L"露出モード";
    case D810WriteItem::IsoAuto: return L"ISO感度自動制御";
    case D810WriteItem::Iso: return L"ISO感度";
    case D810WriteItem::ShutterSpeed: return L"シャッター速度";
    case D810WriteItem::Aperture: return L"絞り";
    case D810WriteItem::WhiteBalance: return L"ホワイトバランス";
    case D810WriteItem::Metering: return L"測光";
    case D810WriteItem::ExposureCompensation: return L"露出補正";
    }
    return L"";
}
// The label of an item name of the tokens ("aperture", "iso_auto", ...), or the name.
inline std::wstring D810WriteItemNameLabel(std::string_view name) {
    for (const auto& spec : kD810WriteItems)
        if (name == spec.name) return D810WriteItemLabel(spec.item);
    return D810WidenAscii(name);
}
inline std::wstring D810WriteValueText(std::uint16_t code, std::int64_t value) {
    const auto* spec = FindD810Setting(code);
    return D810WidenAscii(spec ? FormatD810Setting(*spec, value) : D810Hex(static_cast<std::uint64_t>(value), 4));
}
inline const wchar_t* D810WriteVerdictText(D810WriteVerdict verdict) {
    switch (verdict) {
    case D810WriteVerdict::NotSent: return L"送っていない";
    case D810WriteVerdict::Match: return L"一致";
    case D810WriteVerdict::Mismatch: return L"不一致";
    case D810WriteVerdict::Unknown: return L"不明";
    }
    return L"不明";
}
// The labels of the items that are known to differ, joined with the middle dot ("ISO感度・絞り"); a label that is already in is not said twice.
// A list longer than kD810MaxJoinedItemLabels characters is not said (the result is empty and the sentence names what the stop is about):
// the stop sentence with the advice for a damaged record has to stay within the 512 bytes the Agent carries in one field.
inline constexpr std::size_t kD810MaxJoinedItemLabels = 30;
inline std::wstring D810JoinItemLabels(const std::vector<std::wstring>& labels) {
    std::wstring out;
    std::vector<const std::wstring*> seen;
    for (const auto& label : labels) {
        if (label.empty() || std::any_of(seen.begin(), seen.end(), [&](const std::wstring* other) { return *other == label; })) continue;
        seen.push_back(&label);
        if (!out.empty()) out += L"・";
        out += label;
    }
    return out.size() > kD810MaxJoinedItemLabels ? std::wstring() : out;
}
// `differing_items`: the items that are known to differ between the cameras, as D810JoinItemLabels says them; empty when they are not known
// (the sentence then names what the stop is about, not the items).
inline std::wstring D810CaptureBlockBaseText(D810CaptureBlock block, bool chosen_history, const std::wstring& differing_items = {}) {
    switch (block) {
    case D810CaptureBlock::None: return {};
    case D810CaptureBlock::Mismatch:
        if (chosen_history)
            return L"撮影を止めています（不一致）: 書いた値が、読み戻しで確かめられていません。"
                   L"ライブを止めて「設定を読み直す」を押すと、各台が書いた値のまま読めた時に撮影できます。";
        return L"撮影を止めています（不一致）: 設定の書き込みのあと、CAM-B の" +
               (differing_items.empty() ? std::wstring(L"撮影を止める対象の設定") : differing_items) +
               L"が CAM-A と合っていません。"
               L"ライブを止めて「設定を読み直す」を押し、両台が同じと確かめると撮影できます。";
    case D810CaptureBlock::Unknown:
        return L"撮影を止めています（不明）: 設定の書き込みの結果を確かめられていません。"
               L"ライブを止めて「設定を読み直す」を押してください。";
    case D810CaptureBlock::Unconfirmed:
        return L"撮影を止めています（未確認）: 前回の設定の書き込みが終わったことを確かめられていません。"
               L"ライブを止めて「設定を読み直す」を押してください。";
    case D810CaptureBlock::Unreadable:
        return L"撮影を止めています: 設定の書き込みの記録を読めません。この画面からは解けません。"
               L"記録のファイルを人が確かめてください（消さない・動かさないでください）。";
    }
    return L"撮影を止めています。";
}
// What to do when part of the record cannot be read: the cameras are compared (the rule of a copy) whatever the history holds.
inline constexpr const wchar_t* kD810RecordDamagedAdvice = L"操作の記録の一部を読めない、または計画と合わないので、両台の止めの対象の項目を本体で同じにしてから読み直してください。";
// Why capture is held, in the words of docs/WPD_DUAL_PREVIEW.md. Empty when it is not. `chosen_history`: the record holds
// a plan of picked values that is read back against the values written (not a difference of the two cameras).
// `history_damaged`: part of the record cannot be read; the cameras are then compared as for a copy, and the advice says so.
inline std::wstring D810CaptureBlockText(D810CaptureBlock block, bool chosen_history = false, bool history_damaged = false,
    const std::wstring& differing_items = {}) {
    auto text = D810CaptureBlockBaseText(block, chosen_history, differing_items);
    if (history_damaged && !text.empty() && block != D810CaptureBlock::Unreadable) text += std::wstring(L" ") + kD810RecordDamagedAdvice;
    return text;
}
// Operator text for one ASCII token of a plan, a run or a reread. The token is
// kept in brackets for the log reader; tokens hold fixed words, item names and
// camera aliases only.
inline std::wstring D810WriteReasonText(std::string_view token) {
    struct Entry { std::string_view prefix; const wchar_t* text; };
    static constexpr Entry kEntries[] = {
        {"code_unconfirmed", L"項目の番号（code）が本体でまだ確かめられていないため、書けません"},
        {"row_disabled", L"表で無効の項目です（書きません）"},
        {"copy_disabled", L"「写す」は表で無効です"},
        {"copy_targets_cam_b_only", L"写す相手は CAM-B だけです"},
        {"copy_item_out_of_scope", L"「写す」の対象の項目ではありません"},
        {"left_out_by_operator", L"外した項目です"},
        {"invalid_table", L"書き込みの表が正しくないため、書けません"},
        {"reread_first", L"前回の書き込みが確かめられていません。先に「設定を読み直す」を押してください"},
        {"a_not_manual", L"CAM-A が M（マニュアル露出）ではありません。A の本体で M にしてから、もう一度押してください"},
        {"a_iso_auto_not_off", L"CAM-A の ISO感度自動制御が OFF ではありません。A の本体で OFF にしてから、もう一度押してください"},
        {"a_shutter_unreadable", L"CAM-A のシャッター速度を読めませんでした"},
        {"a_shutter_bulb_or_time", L"CAM-A のシャッター速度が Bulb / Time のため写せません"},
        {"a_shutter_exposure_zero", L"CAM-A のシャッター速度の値が正しくありません"},
        {"a_shutter_exposure_too_long", L"CAM-A のシャッター速度が 1 秒より長いため写せません"},
        {"exposure_mode_not_manual_set_on_body", L"CAM-B が M ではなく、露出モードは書けません。B の本体で M にしてください"},
        {"iso_auto_not_off", L"CAM-B の ISO感度自動制御が OFF ではなく、書けません。B の本体で OFF にしてください"},
        {"unreadable", L"読めない項目があります"},
        {"value_not_advertised", L"CAM-B がその値を受け付けると答えていません"},
        {"not_writable", L"CAM-B のその項目は書けない状態です"},
        {"type_mismatch", L"本体が答えた型が表と違います"},
        {"value_content_dependent", L"本体に登録した内容に頼る値のため写せません。色が揃わない事があります。B の本体で合わせてください"},
        {"value_not_listed", L"この画面で写せる値の一覧にない値です。CAM-B の値は変えません"},
        {"value_", L"その値は書けません"},
        {"plan_not_confirmed", L"確定した計画がありません"},
        {"invalid_options", L"内部の設定が足りないため、何も送っていません"},
        {"cameras_busy", L"カメラを別の処理が使っています"},
        {"record_unwritable", L"書き込みの記録をディスクに書けませんでした"},
        {"reread_incomplete", L"カメラを最後まで読めませんでした"},
        {"read_incomplete", L"カメラを最後まで読めませんでした"},
        {"body_not_verified", L"書く相手の本体の機種・版が表と違います（本体が未確認）"},
        {"plan_changed", L"確定のあとに本体の値が変わりました。もう一度「写す」から作り直してください"},
        {"operation_latched", L"前の項目が失敗したため、残りは送っていません"},
        {"open_failed", L"カメラを開けませんでした（登録と合わない、またはつながっていません）"},
        {"close_failed", L"カメラとの接続を閉じられませんでした"},
        {"device_not_ready", L"カメラの準備ができませんでした"},
        {"interrupted", L"停止の指示か期限で止めました"},
        {"deadline_margin", L"残り時間が足りないため、次の書き込みを送りませんでした"},
        {"live_state_unreadable", L"ライブビューの状態を読めませんでした"},
        {"live_view_on", L"CAM-B のライブビューが動いています"},
        {"desc_unreadable", L"項目を読み直せませんでした"},
        {"changed_before_write", L"書く直前に CAM-B の値が変わっていました"},
        {"refused_", L"送る前に止めました"},
        {"result_unknown", L"書いた結果を確かめられませんでした（不明）"},
        {"readback_mismatch", L"読み戻した値が書いた値と違いました（不一致）"},
        {"settings_differ", L"CAM-A と CAM-B で違う項目があります"},
        {"com_init_failed", L"処理を始められませんでした"},
        {"exception", L"処理の途中で失敗しました"},
    };
    for (const auto& entry : kEntries)
        if (token.substr(0, entry.prefix.size()) == entry.prefix) return std::wstring(entry.text) + L"（" + D810WidenAscii(token) + L"）";
    return L"理由の符号: " + D810WidenAscii(token);
}
// The notice of a plan of picked values that has a white balance step: only the kind is written (the fine adjustment, the type of Automatic and
// the type of Fluorescent are other properties), so the colour need not match whatever the kinds are. It is added to the line that names the columns,
// not to the item line (the item line of the widest values already fills the window, and the line count of a confirmation is at its limit).
inline const wchar_t* D810ChosenWhiteBalanceNote() { return L"（WB は種類だけを書きます。色まで揃うとは限りません）"; }
// One step of a plan or a result: the item, the value now on CAM-B and the value to write.
inline std::wstring D810WriteStepLine(const D810WriteStep& step) {
    std::wstring line = std::wstring(D810WriteItemLabel(step.item)) + L": CAM-B の今の値 " + D810WriteValueText(step.code, step.before) + L" → 書く値 " +
        D810WriteValueText(step.code, step.value);
    // The kind only: the fine adjustment of each kind, the type of Automatic and the type of Fluorescent are other
    // properties and are not copied. The notice is on the step's own line (the line count of a confirmation is unchanged).
    if (step.item == D810WriteItem::WhiteBalance) line += L"（種類だけを写します。微調整・自動の型・蛍光灯の型は写りません）";
    return line;
}
// One item a plan leaves out, with the reason.
inline std::wstring D810WriteSkippedLine(D810WriteItem item, std::string_view reason) {
    return std::wstring(L"  ") + D810WriteItemLabel(item) + L": " + D810WriteReasonText(reason);
}
// The reasons of a plan of picked values (and of its run) whose words do not name CAM-B: the picks go to either camera.
// Everything else is told as for a copy.
inline const wchar_t* D810ChosenReasonText(std::string_view what) {
    struct Entry { std::string_view token; const wchar_t* text; };
    static constexpr Entry kEntries[] = {
        {"chosen_values_disabled", L"この版では、選んだ値を書くことはできません"},
        {"no_choice", L"書く値が選ばれていません"},
        {"plan_changed", L"確定のあとに、本体の値が変わりました（書く台、または「A と同じ」の元にした CAM-A）。もう一度「N 件を書き込む…」から作り直してください"},
        {"read_not_current", L"書く前の読み取りが古いか、最後まで終わっていないため、計画を作りませんでした。もう一度「N 件を書き込む…」を押してください"},
        {"item_not_choosable", L"この項目は、選んで書く対象ではありません"},
        {"same_as_a_on_cam_a", L"CAM-A を「A と同じ」にはできません"},
        {"same_as_a_not_offered", L"CAM-A の値を、この台は受け付けると答えていません"},
        {"duplicate_choice", L"同じ項目を 2 回選んでいます"},
        {"value_not_named", L"名前を確かめていない値は選べません"},
        {"value_out_of_band", L"選べる範囲の外の値です"},
        {"value_not_advertised", L"この台が、その値を受け付けると答えていません"},
        {"not_writable", L"この台のその項目は、書けない状態です"},
        {"live_view_on", L"書く相手の台のライブビューが動いています"},
        {"changed_before_write", L"書く直前に、書く相手の台の値が変わっていました"},
        {"plan_order", L"計画の台の順が正しくないため、何も送っていません"},
        {"plan_step_code", L"計画の項目の番号が正しくないため、何も送っていません"},
    };
    for (const auto& entry : kEntries)
        if (entry.token == what) return entry.text;
    return nullptr;
}
// "<what>:<item>:<CAM-x>" from a plan, with the item's label. `chosen`: the plan is one of picked values.
inline std::wstring D810PlanReasonText(const std::string& reason, bool chosen = false) {
    const auto first = reason.find(':');
    const auto what = reason.substr(0, first);
    const auto* chosen_text = chosen ? D810ChosenReasonText(what) : nullptr;
    const auto told = [&] { return chosen_text ? std::wstring(chosen_text) + L"（" + D810WidenAscii(what) + L"）" : D810WriteReasonText(what); };
    if (first == std::string::npos) return told();
    const auto second = reason.find(':', first + 1);
    const auto item = reason.substr(first + 1, second == std::string::npos ? std::string::npos : second - first - 1);
    const auto camera = second == std::string::npos ? std::string() : reason.substr(second + 1);
    // The two preconditions name the camera in the place of the item ("...:CAM-A"), and the advice is for that body.
    if (chosen && second == std::string::npos && (what == "exposure_mode_not_manual_set_on_body" || what == "iso_auto_not_off")) {
        const auto body = D810WidenAscii(item);
        return what == "iso_auto_not_off" ? body + L": " + body + L" の ISO感度自動制御が OFF ではないため、書けません。" + body + L" の本体で OFF にしてください（iso_auto_not_off）"
                                          : body + L": " + body + L" が M ではないため、露出モードは書けません。" + body + L" の本体で M にしてください（exposure_mode_not_manual_set_on_body）";
    }
    std::wstring subject = D810WriteItemNameLabel(item);
    if (!camera.empty()) subject = D810WidenAscii(camera) + L" の" + subject;
    return subject + L": " + told();
}

// --- The settings panel: words and rows ----------------------------------------------------
inline const wchar_t* D810ChoiceItemLabel(D810ChoiceItem item) { return D810WriteItemLabel(D810ChoiceWriteItem(item)); }
// Why a cell of the panel cannot be picked, in a few words (the cell's note): the tokens are those of
// D810PanelCell::locked_reason.
inline std::wstring D810PanelLockText(const char* reason) {
    struct Entry { std::string_view token; const wchar_t* text; };
    static constexpr Entry kEntries[] = {
        {"unreadable", L"読めません"},
        {"not_writable", L"書けない状態です"},
        {"chosen_values_disabled", L"この版では選べません"},
        {"row_disabled", L"表で無効の項目です"},
        {"code_unconfirmed", L"番号が未確認です"},
        {"body_not_verified", L"本体が未確認です"},
        {"exposure_mode_not_manual", L"本体を M に"},
        {"iso_auto_not_off", L"自動制御を OFF に"},
        {"no_options", L"選べる値がありません"},
    };
    if (!reason) return {};
    for (const auto& entry : kEntries)
        if (entry.token == reason) return entry.text;
    return D810WidenAscii(reason);
}
// One row of the panel as it is drawn: a heading, a row that is only read, or a row with one drop-down per camera.
struct D810PanelRowView {
    std::wstring label;
    bool choosable{};
    D810ChoiceItem item{};
    // Read-only rows: the value of each camera ("M", "OFF", "読めません"). Choosable rows draw the drop-downs instead.
    std::array<std::wstring, 2> value;
    // The word beside each camera's cell: why it cannot be picked, or that a change is planned. Empty when neither.
    std::array<std::wstring, 2> note;
    // "=" the two cameras read the same, "≠" they differ, "?" one of them is not readable.
    std::wstring difference;
};

// --- The screen ------------------------------------------------------------------------
enum class D810WriteScreenStep : std::uint8_t { Idle, ReadingForPlan, Confirming, Writing, Rereading, ReadingForPanel, ReadingForChosen };
// What the screen draws in place of C: the confirmation before a copy, or the
// last result. Plain lines, top to bottom.
struct D810WriteScreenView {
    std::wstring title;
    std::vector<std::wstring> lines;
    bool confirmation{};
};
// How many lines of a view fit under its title in a window whose client area is `client_bottom` high (22 px a
// line, from 30 px under the title to 84 px above the bottom, the title at the middle of the window plus 88 px plus
// `lower_shift`, the distance the wrapped rows of buttons push the lower half down; 0 for a window wide enough not to wrap).
// The preview draws this many and offers the confirm button only when every line of a confirmation fits.
constexpr std::size_t D810WriteViewVisibleLines(int client_bottom, int lower_shift = 0) {
    const int first = client_bottom / 2 + 88 + lower_shift + 30, bottom = client_bottom - 84;
    return bottom < first ? 0 : static_cast<std::size_t>((bottom - first) / 22);
}
inline bool D810WriteViewFits(const D810WriteScreenView& view, int client_bottom, int lower_shift = 0) {
    return view.lines.size() <= D810WriteViewVisibleLines(client_bottom, lower_shift);
}
// The most lines a confirmation can have: the three opening lines, one line per step, the skipped heading with one
// line per skipped item, and the closing line. Every item the copy plan walks (all but the chosen-value item) is
// either a step or a skipped one, so that is 5 + (the number of those items) at most.
constexpr std::size_t D810WriteViewMaxLines() {
    std::size_t items = 0;
    for (const auto& spec : kD810WriteItems)
        if (spec.scope != D810ItemScope::Adr41) ++items;
    return 5 + items;
}
// The smallest client height at which `lines` lines are visible (the inverse of D810WriteViewVisibleLines).
constexpr int D810WriteViewMinClientBottom(std::size_t lines, int lower_shift = 0) {
    for (int bottom = 0; bottom < 8000; ++bottom)
        if (D810WriteViewVisibleLines(bottom, lower_shift) >= lines) return bottom;
    return 8000;
}
// The window's smallest client area when a row is enabled: the height shows the longest confirmation, the width holds
// the button row and the notice lines in the default font (a line still cut at this width is not drawn whole).
inline constexpr int kD810WriteMinClientWidth = 1240;
inline constexpr int kD810WriteMinClientHeight = D810WriteViewMinClientBottom(D810WriteViewMaxLines());
// The confirm button: its left edge, size and distance from the bottom of the client area (the preview lays it out
// with these). It is pressable only when it lies inside the client area.
inline constexpr int kD810ConfirmButtonLeft = 432, kD810ConfirmButtonWidth = 200, kD810ConfirmButtonHeight = 28, kD810ButtonRowGap = 40;
constexpr bool D810ConfirmButtonInside(int client_width, int client_bottom) {
    return client_bottom >= kD810ButtonRowGap && client_width >= kD810ConfirmButtonLeft + kD810ConfirmButtonWidth;
}
// Whether the confirm button may be pressed: the one decision both the button state and its handler ask. A
// confirmation is presented; the last present of the window drew exactly this one whole (`drawn_serial` is the serial
// of the view that present drew completely, 0 when none, so a view of an earlier serial, a window too small to draw
// and a failed present all leave it different); every line still fits the height of the window as it is now; and the
// button is inside the window. Anything else is not pressable (fail closed).
inline bool D810ConfirmPressable(const D810WriteScreenView* view, std::uint64_t view_serial, std::uint64_t drawn_serial,
    int client_width, int client_bottom, int lower_shift = 0) {
    if (!view || !view->confirmation || view_serial == 0 || drawn_serial != view_serial) return false;
    return D810WriteViewFits(*view, client_bottom, lower_shift) && D810ConfirmButtonInside(client_width, client_bottom);
}
// --- Words and lines of a plan of picked values (#416, ADR-0041) -----------------------------------------------------
inline std::wstring D810WidenUtf8(std::string_view text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return D810WidenAscii(text);
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length);
    return out;
}
// A value as the drop-down shows it, for the items that can be picked; otherwise the plain value text.
inline std::wstring D810ChoiceValueText(D810WriteItem item, std::uint16_t code, std::int64_t value) {
    if (const auto choice = D810ChoiceItemOf(item)) return D810WidenUtf8(D810ChoiceLabel(*choice, value));
    return D810WriteValueText(code, value);
}
// The value a camera reads now: the drop-down's label when the application could pick it back, otherwise the value
// as the camera reports it (a white balance Preset, for example), which the application cannot set again.
inline std::wstring D810ChosenBeforeText(const D810WriteStep& step, const D810SettingsSnapshot& snapshot, bool& restorable) {
    const auto choice = D810ChoiceItemOf(step.item);
    const auto* reading = AvailableD810Reading(snapshot, step.code);
    restorable = choice && reading && D810ChoosableRefusal(*choice, reading->desc, step.before) == nullptr;
    return restorable ? D810ChoiceValueText(step.item, step.code, step.before) : D810WriteValueText(step.code, step.before);
}
// The items of a plan or a run in the order its steps first name them (CAM-B's items, then CAM-A's others).
template <class Steps, class Item>
inline std::vector<D810WriteItem> D810ItemsInStepOrder(const Steps& steps, Item item_of) {
    std::vector<D810WriteItem> order;
    for (const auto& step : steps) {
        const auto item = item_of(step);
        if (std::find(order.begin(), order.end(), item) == order.end()) order.push_back(item);
    }
    return order;
}
// The confirmation of a plan of picked values: the notices of ADR-0038 decision 5 first, the order the cameras are
// written in, then one line per item with each camera's value now and the value to write, in the order the plan's
// steps name them (CAM-B's steps come first in a plan, and the lines follow them; they are not sorted again).
// `model`: the panel's model, to say that a camera's value changed after the panel was read.
inline D810WriteScreenView BuildD810ChosenConfirmation(const D810WritePlan& plan, const std::array<D810SettingsSnapshot, 2>& snapshots, const D810PanelModel* model) {
    D810WriteScreenView view;
    view.confirmation = true;
    view.title = L"選んだ値を書く前の確認（まだ何も書いていません）";
    view.lines.push_back(L"自動では元に戻りません。書く前の値に戻す時は、本体で操作してください。");
    view.lines.push_back(L"書き込みは項目ごとに 1 回だけです。失敗しても再送しません。結果を確かめられない時は撮影を止めます。");
    view.lines.push_back(L"書く順: CAM-B の項目を先に、CAM-A の項目を最後に書きます。どれかが失敗したら、残りは送りません。");
    const bool has_white_balance = std::any_of(plan.steps.begin(), plan.steps.end(), [](const D810WriteStep& step) { return step.item == D810WriteItem::WhiteBalance; });
    view.lines.push_back(std::wstring(L"項目: CAM-B の今の値 → 書く値 ／ CAM-A の今の値 → 書く値") + (has_white_balance ? D810ChosenWhiteBalanceNote() : L""));
    const auto order = D810ItemsInStepOrder(plan.steps, [](const D810WriteStep& step) { return step.item; });
    bool a_written = false, changed = false;
    for (const auto item : order) {
        std::array<const D810WriteStep*, 2> by_camera{};
        for (const auto& step : plan.steps)
            if (step.item == item) by_camera[static_cast<std::size_t>(step.camera)] = &step;
        std::wstring line = std::wstring(L"  ") + D810WriteItemLabel(item) + L":";
        bool restorable_all = true;
        for (const auto camera : {D810Camera::B, D810Camera::A}) {
            const auto* step = by_camera[static_cast<std::size_t>(camera)];
            line += camera == D810Camera::B ? L" CAM-B " : L" ／ CAM-A ";
            if (!step) { line += L"変えない"; continue; }
            bool restorable = true;
            line += D810ChosenBeforeText(*step, snapshots[static_cast<std::size_t>(camera)], restorable) + L" → " + D810ChoiceValueText(step->item, step->code, step->value);
            restorable_all = restorable_all && restorable;
            a_written = a_written || camera == D810Camera::A;
            if (model)
                if (const auto choice = D810ChoiceItemOf(step->item)) {
                    const auto& cell = model->At(camera, *choice);
                    changed = changed || !cell.readable || cell.current != step->before;
                }
        }
        if (!restorable_all) line += L"（元の値は本体でしか戻せません）";
        view.lines.push_back(std::move(line));
    }
    // Draft wording; to be confirmed by the owner (#464 L-12). Since #458 a capture taken with settings other than the approved ones goes
    // ahead and its result carries a warning row, so this note no longer says that the capture stops.
    if (a_written) view.lines.push_back(L"CAM-A は合成と校正の基準のカメラです。撮影用アプリでは、承認した撮影の設定と違う値で撮ると、結果に知らせが出ます。撮影は止まりません。");
    if (changed) view.lines.push_back(L"設定の画面を開いた後に、本体の値が変わった項目があります。");
    view.lines.push_back(L"よければ「書き込む（1回だけ）」、やめる時は「やめる」を押してください。");
    return view;
}
// One symbol of the difference list of a release by the values written ("<item>:<CAM-x>:<why>", "nothing_planned",
// "record_unreadable"), as a line of the result. A symbol this screen does not know is shown as it is.
inline std::wstring D810ChosenDifferenceText(const std::string& difference) {
    if (difference == "record_unreadable") return L"  操作の記録を読めないので、解けません。記録のファイルは消さない・動かさないで、人が確かめてください";
    if (difference == "nothing_planned") return L"  書く予定だった値が記録に残っていません。本体で合わせてから、もう一度押してください";
    const auto first = difference.find(':');
    const auto second = first == std::string::npos ? std::string::npos : difference.find(':', first + 1);
    if (second == std::string::npos) return L"  差の符号: " + D810WidenAscii(difference);
    const auto item = difference.substr(0, first);
    const auto camera = D810WidenAscii(difference.substr(first + 1, second - first - 1));
    const auto why = difference.substr(second + 1);
    if (item == "exposure_mode" && why == "not_manual") return L"  " + camera + L" の露出モードが M ではありません";
    if (item == "exposure_mode" && why == "unreadable") return L"  " + camera + L" の露出モードを読めませんでした";
    if (item == "iso_auto" && why == "not_off") return L"  " + camera + L" の ISO 自動が OFF ではありません";
    if (item == "iso_auto" && why == "unreadable") return L"  " + camera + L" の ISO 自動を読めませんでした";
    const auto head = L"  " + D810WriteItemNameLabel(item) + L": " + camera;
    if (why == "unreadable") return head + L" は読めません";
    if (why == "content_dependent") return head + L" の値は、本体の別の中身に頼るため確かめられません";
    if (why == "not_planned_value") return head + L" は、書いた値になっていません";
    return L"  差の符号: " + D810WidenAscii(difference);
}
// The result of a run of picked values: one line per item, each camera's outcome.
inline std::vector<std::wstring> D810ChosenRunLines(const D810WriteRun& run) {
    std::vector<std::wstring> lines;
    const auto order = D810ItemsInStepOrder(run.steps, [](const D810StepOutcome& outcome) { return outcome.step.item; });
    for (const auto item : order) {
        std::array<const D810StepOutcome*, 2> by_camera{};
        for (const auto& outcome : run.steps)
            if (outcome.step.item == item) by_camera[static_cast<std::size_t>(outcome.step.camera)] = &outcome;
        std::wstring line = std::wstring(L"  ") + D810WriteItemLabel(item) + L":";
        for (const auto camera : {D810Camera::B, D810Camera::A}) {
            const auto* outcome = by_camera[static_cast<std::size_t>(camera)];
            line += camera == D810Camera::B ? L" CAM-B " : L" ／ CAM-A ";
            if (!outcome) { line += L"変えない"; continue; }
            if (!outcome->sent) { line += L"書いていません"; continue; }
            line += D810WriteVerdictText(outcome->verdict);
            if (outcome->readback) line += L"（読み戻し " + D810ChoiceValueText(outcome->step.item, outcome->step.code, *outcome->readback) + L"）";
        }
        lines.push_back(std::move(line));
    }
    return lines;
}
// Closes are counted here: a camera that could not be closed holds the screen
// (no further read, write or Live restart) as stage A does.
class D810TrackedCameraAccess final: public D810SettingsCameraAccess {
public:
    explicit D810TrackedCameraAccess(std::unique_ptr<D810SettingsCameraAccess> inner): inner_(std::move(inner)) {}
    D810OpenedCamera Open(D810Camera camera) override { return inner_ ? inner_->Open(camera) : D810OpenedCamera{}; }
    bool Close(D810Camera camera) override {
        const bool closed = inner_ && inner_->Close(camera);
        close_failed_ = close_failed_ || !closed;
        return closed;
    }
    bool CloseFailed() const { return close_failed_; }
private:
    std::unique_ptr<D810SettingsCameraAccess> inner_;
    bool close_failed_{};
};

class D810SettingsWriteScreen {
public:
    // Makes the access for one operation (with the cameras registered now), on the screen's thread.
    using AccessFactory = std::function<std::unique_ptr<D810SettingsCameraAccess>()>;
    struct Options {
        // ADR-0038 decision 10 (both provisional). The time the operator takes to
        // confirm is in neither: no session is open meanwhile.
        std::chrono::milliseconds read_deadline{30000};
        std::chrono::milliseconds write_deadline{60000};
        std::function<void(const std::string&)> log;
        std::function<std::string()> now;
    };
    D810SettingsWriteScreen(D810SettingsWriteController& controller, AccessFactory access, Options options):
        controller_(controller), access_(std::move(access)), options_(std::move(options)) {
        Refresh();
    }
    D810SettingsWriteScreen(const D810SettingsWriteScreen&) = delete;
    D810SettingsWriteScreen& operator=(const D810SettingsWriteScreen&) = delete;
    ~D810SettingsWriteScreen() {
        Stop();
        if (worker_.valid()) worker_.wait();
    }

    // The controller's status, read again (the record is read from the disk).
    // Not while a worker runs.
    void Refresh() {
        if (!Busy()) status_ = controller_.Status();
    }
    const D810WriteStatus& Status() const { return status_; }
    D810WriteScreenStep Step() const { return step_; }
    bool Busy() const { return worker_.valid(); }
    bool CloseFailed() const { return close_failed_; }
    const D810WriteScreenView* View() const { return view_ ? &*view_ : nullptr; }
    // Changes whenever the view is replaced or cleared (never 0 once a view has existed). The preview remembers the
    // serial of the confirmation it drew whole; a confirmation it has not drawn is not pressable.
    std::uint64_t ViewSerial() const { return view_serial_; }
    // The confirmation is up and the confirm button may be offered: whatever else the preview shows, it is drawn first.
    bool ConfirmationShown() const { return step_ == D810WriteScreenStep::Confirming && view_ && view_->confirmation; }
    // The last event in one line, for the preview's status line. Empty when none.
    const std::wstring& StatusLine() const { return status_line_; }
    // The same line in its two parts, for a host that carries each in a field of its own (the camera agent's pipe): what the line says
    // without the stop sentence, and the stop sentence that follows it (with the record-damage advice) or empty. StatusLine() is
    // always the first, then " " and the second when there is one; nothing is cut or reworded. The host carries both parts every time,
    // whatever their length; it never chooses between them.
    std::wstring StatusLineWithoutStop() const {
        if (status_stop_.empty() || status_line_.size() < status_stop_.size() + 1U) return status_line_;
        return status_line_.substr(0, status_line_.size() - status_stop_.size() - 1U);
    }
    const std::wstring& StatusLineStop() const { return status_stop_; }

    // `screen_ready`: the preview's own condition for the read button (both Live
    // sessions stopped and closed, nothing else running, no failed Close).
    bool CopyOffered(bool screen_ready) const {
        return screen_ready && !Busy() && !close_failed_ && step_ != D810WriteScreenStep::Confirming && status_.write_allowed;
    }
    bool RereadOffered(bool screen_ready) const {
        return screen_ready && !Busy() && !close_failed_ && step_ != D810WriteScreenStep::Confirming;
    }
    bool ConfirmOffered(bool screen_ready) const { return screen_ready && !Busy() && step_ == D810WriteScreenStep::Confirming && plan_.has_value(); }
    // Why "copy" cannot be pressed now, or what it does.
    std::wstring OfferText(bool screen_ready) const {
        switch (step_) {
        case D810WriteScreenStep::ReadingForPlan: return L"両台の設定を読んでいます（読み取りのみ。A を閉じてから B を開きます）…";
        case D810WriteScreenStep::Writing:
            if (run_source_ == D810PlanSource::Chosen) return L"選んだ値を書いています（CAM-B を先に、CAM-A を最後に）。終わるまでライブの再開・撮影はできません…";
            return L"CAM-B に書いています。終わるまでライブの再開・撮影はできません…";
        case D810WriteScreenStep::ReadingForPanel: return L"両台の設定を読んでいます（読み取りのみ。A を閉じてから B を開きます）…";
        case D810WriteScreenStep::ReadingForChosen: return L"書く前に、両台の設定をもう一度読んでいます（読み取りのみ）…";
        case D810WriteScreenStep::Rereading: return L"両台を読み直しています（読み取りのみ）…";
        case D810WriteScreenStep::Confirming:
            if (plan_ && plan_->source == D810PlanSource::Chosen) return L"自動では元に戻りません。書く内容を確かめて、「書き込む（1回だけ）」か「やめる」を押してください。";
            return L"自動では元に戻りません。写す内容を確かめて、「書き込む（1回だけ）」か「やめる」を押してください。";
        case D810WriteScreenStep::Idle: break;
        }
        if (close_failed_) return L"カメラとの接続を閉じられませんでした。この画面を閉じて、本体・USB接続を確認してください。";
        if (status_.enabled_rows == 0)
            return L"「A の設定を B に写す」は押せません: 書ける項目がありません。ISO感度自動制御とシャッター速度の番号（code）が本体でまだ確定しておらず、"
                   L"書く相手の本体（機種・版）も確かめていないため、表の行はすべて無効です。";
        if (!WriteAllowedByBlock(status_.block)) return BlockText();
        if (!status_.write_allowed) return L"「A の設定を B に写す」は今は押せません（書き込みの表が正しくないか、カメラを別の処理が使っています）。";
        if (!screen_ready) return L"「A の設定を B に写す」は、両台のライブを止めて切断を確かめた後に押せます（撮影中・読み取り中は押せません）。";
        // What is read and what can be written are different: both bodies' exposure items and white balance and
        // metering are read; only the items the table enables for CAM-B are written, and they are named from it.
        std::wstring writable;
        for (const auto item : status_.writable_items) {
            if (!writable.empty()) writable += L"・";
            writable += D810WriteItemLabel(item);
        }
        if (writable.empty()) writable = L"（なし）";
        return L"「A の設定を B に写す」: 両台の露出の 5 項目とホワイトバランス・測光を読みます。CAM-B に書くのは " + writable +
               L" だけで、ほかは読むだけです。書く内容は確定の前に表示します。";
    }

    // "A の設定を B に写す": read both (read-only), then show the plan. Sends no write.
    bool RequestCopy(bool screen_ready) {
        if (!Busy()) Refresh();
        if (!CopyOffered(screen_ready)) { Say("settings_write_ui_copy_refused=1 setting_writes=0"); return false; }
        ResetView();
        Say("settings_write_ui_copy_requested=1 setting_writes=0");
        Launch(D810WriteScreenStep::ReadingForPlan);
        return true;
    }
    // The confirm button, and nothing else, confirms the plan shown and runs it once.
    bool ConfirmShownPlan(bool screen_ready) {
        if (!ConfirmOffered(screen_ready)) { Say("settings_write_ui_confirm_refused=1 setting_writes=0"); return false; }
        if (const auto refusal = controller_.Confirm(plan_->id)) {
            plan_.reset();
            Finish(L"確定できませんでした。何も書いていません: " + D810WriteReasonText(refusal), {});
            return false;
        }
        Say("settings_write_ui_confirmed=1 steps=" + std::to_string(plan_->steps.size()));
        plan_id_ = plan_->id;
        run_source_ = plan_->source;
        Launch(D810WriteScreenStep::Writing);
        return true;
    }
    void DiscardPlan() {
        if (step_ != D810WriteScreenStep::Confirming) return;
        const bool run_source_chosen_plan = plan_ && plan_->source == D810PlanSource::Chosen;
        controller_.Discard();
        plan_.reset();
        step_ = D810WriteScreenStep::Idle;
        Finish(run_source_chosen_plan ? L"書くのをやめました。何も書いていません。" : L"写すのをやめました。何も書いていません。", {});
        Say("settings_write_ui_plan_discarded=1 setting_writes=0");
    }
    // "設定を読み直す": read both (read-only); releases the capture block when
    // every block item reads the same on both.
    bool RequestReread(bool screen_ready) {
        if (!RereadOffered(screen_ready)) { Say("settings_write_ui_reread_refused=1"); return false; }
        ResetView();
        Say("settings_write_ui_reread_requested=1 setting_writes=0");
        Launch(D810WriteScreenStep::Rereading);
        return true;
    }

    // --- The settings panel (#416, ADR-0041) -------------------------------------------------------------------
    // A grid of the two cameras' values with a drop-down per cell. Opening it reads both cameras (read-only) and
    // keeps the values as a model; the operator's picks are a draft that sends nothing. The panel replaces the Live
    // area of the preview, so it is only opened while both Live sessions are stopped and closed (`screen_ready`).
    bool PanelOpen() const { return panel_open_; }
    // The cameras were written after the model was read: its values are old until the next read.
    bool PanelStale() const { return panel_stale_; }
    const D810PanelModel* Panel() const { return model_ ? &*model_ : nullptr; }
    // Changes when the model is replaced or the panel opens or closes (the preview rebuilds its drop-downs), and
    // when the draft changes (the preview shows the picks).
    std::uint64_t PanelSerial() const { return panel_serial_; }
    std::uint64_t DraftSerial() const { return draft_serial_; }
    bool PanelOpenOffered(bool screen_ready) const { return screen_ready && !Busy() && !close_failed_ && !panel_open_ && step_ == D810WriteScreenStep::Idle; }
    bool PanelCloseOffered() const { return panel_open_ && !Busy() && step_ == D810WriteScreenStep::Idle; }
    // Picks and cancels are taken while nothing runs, nothing is being confirmed and the values are not old.
    bool PanelEditable() const { return panel_open_ && model_ && !panel_stale_ && !Busy() && step_ == D810WriteScreenStep::Idle; }
    bool RequestPanelOpen(bool screen_ready) {
        if (!Busy()) Refresh();
        if (!PanelOpenOffered(screen_ready)) { Say("settings_write_ui_panel_refused=1 setting_writes=0"); return false; }
        ResetView();
        Say("settings_write_ui_panel_requested=1 setting_writes=0");
        Launch(D810WriteScreenStep::ReadingForPanel);
        return true;
    }
    // "設定を読み直す" with the panel open: the reread that releases a capture block, then a new read for the panel.
    // The draft is dropped when the new model replaces the old one.
    bool RequestPanelReread(bool screen_ready) {
        if (!panel_open_ || !RereadOffered(screen_ready)) { Say("settings_write_ui_reread_refused=1"); return false; }
        ResetView();
        Say("settings_write_ui_reread_requested=1 setting_writes=0");
        Launch(D810WriteScreenStep::Rereading, true);
        return true;
    }
    // Closes the panel. Returns the number of changes that were not written and are dropped (also said on the
    // status line). 0 when the panel cannot be closed now (a read or a write runs, or a confirmation is up).
    std::size_t ClosePanel() {
        if (!PanelCloseOffered()) return 0;
        const auto dropped = DropPanel();
        ResetView();
        SetStatusLine(dropped ? L"書いていない変更 " + std::to_wstring(dropped) + L" 件を捨てて、設定の画面を閉じました。" : L"設定の画面を閉じました。");
        Say("settings_write_ui_panel_closed=1 discarded=" + std::to_string(dropped) + " setting_writes=0");
        return dropped;
    }
    // The last thing the panel did with the cameras ended: a read or a reread that did not finish, or a run that was stopped before
    // it sent, is not followed by starting the cameras again by itself.
    bool PanelCamerasWereFine() const { return panel_cameras_ok_; }
    // A pick from a drop-down: only the draft changes, nothing is sent. Picking CAM-A's value takes away CAM-B's "same as CAM-A"
    // of the item when CAM-B does not offer the new value (the note says so; CAM-B keeps what it read).
    bool PanelPick(D810Camera camera, D810ChoiceItem item, std::int64_t value) {
        if (!PanelEditable() || !draft_.Pick(*model_, camera, item, value)) return false;
        panel_notice_.clear();
        if (camera == D810Camera::A) {
            const auto& follow = draft_.Get(D810Camera::B, item);
            if (follow && follow->source == D810ChoiceSource::SameAsA && !draft_.SameAsAOffered(*model_, item)) {
                draft_.Cancel(D810Camera::B, item);
                panel_notice_ = std::wstring(D810ChoiceItemLabel(item)) + L": CAM-B はその値を受け付けないため、「A と同じ」を外しました。";
            }
        }
        ++draft_serial_;
        return true;
    }
    // CAM-B follows CAM-A in this item.
    bool PanelPickSameAsA(D810ChoiceItem item) {
        if (!PanelEditable() || !draft_.PickSameAsA(*model_, item)) return false;
        panel_notice_.clear();
        ++draft_serial_;
        return true;
    }
    // "変更を取り消す": every pick is dropped. Returns the number of changes dropped.
    std::size_t PanelCancelAll() {
        if (!PanelEditable()) return 0;
        const auto dropped = draft_.Discard(*model_);
        panel_notice_.clear();
        ++draft_serial_;
        return dropped;
    }
    std::size_t PanelEntryCount() const { return draft_.EntryCount(); }
    // Whether the draft holds an entry for the cell (a pick or a follow), whether or not it changes anything.
    bool PanelDraftHas(D810Camera camera, D810ChoiceItem item) const { return draft_.Get(camera, item).has_value(); }
    // The number of changes the picks stand for ("N 件を書き込む…").
    std::size_t PanelDirty() const { return model_ ? draft_.Dirty(*model_) : 0; }
    std::vector<D810PlannedWrite> PanelPlanned() const { return model_ ? draft_.PlannedWrites(*model_) : std::vector<D810PlannedWrite>{}; }
    // What a drop-down shows: the value picked (for CAM-B "same as CAM-A", CAM-A's), else the value read.
    std::optional<std::int64_t> PanelShownValue(D810Camera camera, D810ChoiceItem item) const {
        if (!model_) return std::nullopt;
        if (const auto& entry = draft_.Get(camera, item)) {
            if (entry->source == D810ChoiceSource::Picked) return entry->value;
            return draft_.EffectiveAValue(*model_, item);
        }
        const auto& cell = model_->At(camera, item);
        if (cell.readable) return cell.current;
        return std::nullopt;
    }
    bool PanelSameAsAOffered(D810ChoiceItem item) const {
        return PanelEditable() && model_->At(D810Camera::B, item).Editable() && draft_.SameAsAOffered(*model_, item);
    }
    // The panel's rows, top to bottom: the two read-only rows, then the five that can be picked.
    std::vector<D810PanelRowView> PanelRows() const {
        std::vector<D810PanelRowView> rows;
        if (!model_) return rows;
        const auto read_only = [&](D810WriteItem item, D810SettingId id, std::uint16_t code, std::int64_t wanted, const wchar_t* advice) {
            D810PanelRowView row;
            row.label = D810WriteItemLabel(item);
            bool all = true;
            std::array<std::int64_t, 2> seen{};
            for (const auto camera : {D810Camera::A, D810Camera::B}) {
                const auto index = static_cast<std::size_t>(camera);
                const auto* reading = FindD810Reading(panel_snapshots_[index], id);
                if (!reading || !reading->available) { row.value[index] = L"読めません"; all = false; continue; }
                seen[index] = reading->desc.current_value;
                row.value[index] = D810WriteValueText(code, reading->desc.current_value);
                if (reading->desc.current_value != wanted) row.note[index] = advice;
            }
            row.difference = !all ? L"?" : seen[0] == seen[1] ? L"=" : L"≠";
            rows.push_back(std::move(row));
        };
        read_only(D810WriteItem::ExposureMode, D810SettingId::ExposureMode, kD810ExposureModeCode, kD810ExposureModeManual, L"本体を M に");
        read_only(D810WriteItem::IsoAuto, D810SettingId::IsoAuto, controller_.Table().Code(D810WriteItem::IsoAuto), kD810IsoAutoOff, L"本体で OFF に");
        const auto planned = PanelPlanned();
        for (const auto item : kD810ChoiceItems) {
            D810PanelRowView row;
            row.label = D810ChoiceItemLabel(item);
            row.choosable = true;
            row.item = item;
            const auto& a = model_->At(D810Camera::A, item);
            const auto& b = model_->At(D810Camera::B, item);
            row.difference = !a.readable || !b.readable ? L"?" : a.current == b.current ? L"=" : L"≠";
            for (const auto camera : {D810Camera::A, D810Camera::B}) {
                const auto index = static_cast<std::size_t>(camera);
                const auto& cell = model_->At(camera, item);
                const bool pending = std::any_of(planned.begin(), planned.end(), [&](const auto& write) { return write.camera == camera && write.item == item; });
                if (!cell.Editable()) row.note[index] = D810PanelLockText(cell.locked_reason);
                else if (pending) {
                    const auto& entry = draft_.Get(camera, item);
                    row.note[index] = entry && entry->source == D810ChoiceSource::SameAsA ? L"＊変更予定（A と同じ）" : L"＊変更予定";
                }
            }
            rows.push_back(std::move(row));
        }
        return rows;
    }
    // The line under the panel: what the operator can do now.
    std::wstring PanelSummaryText() const {
        const auto core = PanelSummaryCore();
        return panel_notice_.empty() || core.empty() ? core : panel_notice_ + L" " + core;
    }
    std::wstring PanelSummaryCore() const {
        if (!panel_open_ || !model_) return {};
        if (panel_stale_) return L"書き込みのあと、または書き込みの途中で止まったあとです。「設定を読み直す」を押して、最新の値を読んでください。";
        std::size_t editable = 0;
        for (const auto camera : {D810Camera::A, D810Camera::B})
            for (const auto item : kD810ChoiceItems) editable += model_->At(camera, item).Editable();
        if (editable == 0) return L"この版では、値を選んで書くことはできません（各セルの右に理由を出しています。読むだけです）。";
        const auto dirty = PanelDirty();
        if (dirty == 0) return L"値を選ぶと「変更予定」になります。選んだだけでは、カメラには何も送りません。";
        return L"変更予定 " + std::to_wstring(dirty) + L" 件（まだ何も書いていません）。";
    }
    // "N 件を書き込む…" may be pressed: the panel's values are current, there is at least one change, nothing runs
    // and no confirmation is up, the preview is ready, and the table lets a plan be made and run (a block that is a
    // known mismatch lets one through, as for a copy). A cell the product table keeps closed cannot be picked, so a
    // change exists only where the table opens a row.
    bool ChosenOffered(bool screen_ready) const {
        return screen_ready && !Busy() && !close_failed_ && PanelEditable() && status_.write_allowed && PanelDirty() > 0;
    }
    // Why "N 件を書き込む…" cannot be pressed, or what it does.
    std::wstring ChosenOfferText(bool screen_ready) const {
        if (!panel_open_) return {};
        if (Busy() || step_ != D810WriteScreenStep::Idle) return OfferText(screen_ready);
        if (panel_stale_) return L"書き込みのあと、または書き込みの途中で止まったあとです。「設定を読み直す」を押して、最新の値を読んでください。";
        if (close_failed_) return OfferText(screen_ready);
        if (PanelDirty() == 0) return L"変更予定がありません。値を選ぶと、書き込めるようになります。";
        if (!WriteAllowedByBlock(status_.block)) return BlockText();
        if (!status_.write_allowed) return L"今は書き込めません（書き込みの表が正しくないか、カメラを別の処理が使っています）。";
        if (!screen_ready) return L"書き込みは、両台のライブを止めて切断を確かめた後に押せます（撮影中・読み取り中は押せません）。";
        return L"「" + std::to_wstring(PanelDirty()) + L" 件を書き込む…」を押すと、書く前に両台をもう一度読んで、確認の画面を出します。まだ何も書きません。";
    }
    // "N 件を書き込む…": read both cameras again (read-only), make the plan of the picks from that read and show it
    // for confirmation. Sends no write.
    bool RequestChosen(bool screen_ready) {
        if (!Busy()) Refresh();
        if (!ChosenOffered(screen_ready)) { Say("settings_write_ui_chosen_refused=1 setting_writes=0"); return false; }
        choices_ = draft_.Choices(); // a copy: the worker and the plan never see the draft itself
        ResetView();
        Say("settings_write_ui_chosen_requested=1 changes=" + std::to_string(PanelDirty()) + " setting_writes=0");
        Launch(D810WriteScreenStep::ReadingForChosen);
        return true;
    }
    // Whether the confirmation that is up (or the run that is going) is one of picked values.
    bool RunIsChosen() const { return run_source_ == D810PlanSource::Chosen; }
    // Takes a finished worker's result. True when something changed.
    bool Poll() {
        if (!worker_.valid() || worker_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        auto outcome = worker_.get();
        stop_.reset();
        close_failed_ = close_failed_ || outcome.close_failed;
        Apply(outcome);
        return true;
    }
    // A capture start point (the buttons and RequestCapture): the record is read
    // again now. False while a worker runs or while capture is held.
    bool AdmitCapture() {
        if (Busy()) return false;
        Refresh();
        return status_.capture_allowed;
    }
    std::wstring CaptureRefusalText() const {
        if (Busy()) return L"設定の書き込み・読み直しの途中です。終わるまで撮影はできません。";
        return BlockText();
    }
    // The reason the press rows of the pipe that are not a capture give while a read or a write runs (the capture row says
    // CaptureRefusalText, which speaks of capture only). Nothing else is pressed until the screen ends.
    std::wstring BusyPressRefusalText() const {
        if (Busy()) return L"設定の書き込み・読み直しの途中です。終わるまで、ほかの操作はできません。";
        return BlockText();
    }
    // A Live restart or a new stage A read: the confirmation and the last result go.
    void ClearView() {
        if (step_ == D810WriteScreenStep::Confirming) {
            controller_.Discard();
            plan_.reset();
            step_ = D810WriteScreenStep::Idle;
            Refresh();
        }
        // The Live area is the preview's again: the panel (and the picks in it) goes with the view.
        if (!Busy()) DropPanel();
        ResetView();
    }
    // The running operation's stop flag (window close). Only set, never cleared.
    void Stop() {
        if (stop_) stop_->store(true);
    }
    // Waits for the worker (its cameras are closed when it returns) and takes its result.
    void Wait() {
        if (!worker_.valid()) return;
        worker_.wait();
        Poll();
    }

private:
    // The tests (tests/d810_settings_write_test_access.hpp) hand the screen a read or a run made without a camera, as the worker
    // would, so a confirmation or a result can be put up for the window's own code to draw. No product file defines the friend.
    friend struct D810SettingsWriteTestAccess;
    struct Outcome {
        D810WriteScreenStep step{};
        D810PlanRead read;
        D810WriteRun run;
        D810RereadResult reread;
        // A reread with the panel open reads both cameras once more for the panel (`read` holds that read).
        bool panel_read{};
        bool close_failed{};
        std::string error;
    };
    // The items that this screen knows differ between the cameras: from the last copy that ended with a mismatch, or from the last reread that
    // compared the cameras and found a difference. A screen that was built after the record was written knows none, and the sentence then
    // does not name them. Said only while the block is a mismatch of the cameras.
    std::wstring BlockText() const {
        return D810CaptureBlockText(status_.block, status_.chosen_history, status_.history_damaged,
            status_.block == D810CaptureBlock::Mismatch && !status_.chosen_history ? mismatch_items_ : std::wstring());
    }
    static bool WriteAllowedByBlock(D810CaptureBlock block) { return block == D810CaptureBlock::None || block == D810CaptureBlock::Mismatch; }
    void Say(const std::string& line) const { if (options_.log) options_.log(line); }
    void ResetView() { view_.reset(); ++view_serial_; }
    void SetView(D810WriteScreenView view) { view_ = std::move(view); ++view_serial_; }
    void Launch(D810WriteScreenStep step, bool panel_read = false) {
        step_ = step;
        auto stop = std::make_shared<std::atomic<bool>>(false);
        stop_ = stop;
        auto access = std::make_unique<D810TrackedCameraAccess>(access_ ? access_() : nullptr);
        const auto write_limit = plan_ ? D810WriteDeadlineFor(*plan_, options_.write_deadline) : options_.write_deadline;
        // A reread and a read for the panel one after the other have two reads' time.
        const auto read_limit = panel_read ? options_.read_deadline * 2 : options_.read_deadline;
        const auto limit = step == D810WriteScreenStep::Writing ? write_limit : read_limit;
        worker_ = std::async(std::launch::async,
            [&controller = controller_, access = std::move(access), stop, limit, step, panel_read, plan_id = plan_id_, log = options_.log, now = options_.now]() mutable {
                Outcome outcome;
                outcome.step = step;
                const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                if (FAILED(com)) {
                    outcome.error = "com_init_failed";
                    return outcome;
                }
                try {
                    const auto deadline = std::chrono::steady_clock::now() + limit;
                    D810WriteRunOptions options;
                    options.may_continue = [stop, deadline] { return !stop->load() && std::chrono::steady_clock::now() < deadline; };
                    options.may_cleanup = [] { return true; };
                    options.remaining = [deadline] {
                        return std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
                    };
                    options.log = log;
                    options.now = now;
                    if (step == D810WriteScreenStep::ReadingForPlan || step == D810WriteScreenStep::ReadingForPanel || step == D810WriteScreenStep::ReadingForChosen)
                        outcome.read = controller.ReadForPlan(*access, options);
                    else if (step == D810WriteScreenStep::Writing) outcome.run = controller.Execute(plan_id, *access, options);
                    else {
                        outcome.reread = controller.Reread(*access, options);
                        if (panel_read && outcome.reread.complete) {
                            outcome.read = controller.ReadForPlan(*access, options);
                            outcome.panel_read = true;
                        }
                    }
                } catch (...) {
                    outcome.error = "exception";
                }
                outcome.close_failed = access->CloseFailed();
                access.reset();
                CoUninitialize();
                return outcome;
            });
    }
    // A camera that could not be closed ends every result in the same way, whatever the record says: Live does not start again (the host
    // refuses it) and so no capture can be taken, so the line about the record's capture stop is not said. `close_named`: the title already says
    // that the camera could not be closed and that Live does not come back (the read before a write), so only what follows is said.
    static constexpr const wchar_t* kCloseFailedLive = L"カメラとの接続を閉じられなかったため、ライブは再開できません。";
    static constexpr const wchar_t* kCloseFailedNext = L"撮影もできません。この画面を閉じて、本体・USB接続を確認してください。";
    void Finish(std::wstring title, std::vector<std::wstring> lines, bool close_named = false) {
        step_ = D810WriteScreenStep::Idle;
        Refresh();
        if (close_failed_) lines.push_back(close_named ? std::wstring(kCloseFailedNext) : std::wstring(kCloseFailedLive) + kCloseFailedNext);
        if (!status_.capture_allowed) lines.push_back(BlockText());
        else if (!close_failed_) lines.push_back(L"撮影の止めはありません。");
        SetStatusLine(title);
        SetView(D810WriteScreenView{std::move(title), std::move(lines), false});
    }
    static std::wstring StepLine(const D810WriteStep& step) { return D810WriteStepLine(step); }
    void AddSkipped(std::vector<std::wstring>& lines, const D810WritePlan& plan) const {
        if (plan.skipped.empty()) return;
        lines.push_back(L"外した項目（書きません。CAM-A と CAM-B で違う、または比べられない項目は、そのまま残ります）:");
        for (const auto& [item, reason] : plan.skipped) lines.push_back(D810WriteSkippedLine(item, reason));
    }
    void Apply(const Outcome& outcome) {
        if (!outcome.error.empty()) {
            plan_.reset();
            panel_cameras_ok_ = false;
            std::vector<std::wstring> lines{D810WriteReasonText(outcome.error)};
            if (outcome.step == D810WriteScreenStep::Writing) {
                // The run may have sent before it failed: no plan stays up, and the panel does not say that nothing was written.
                controller_.Discard();
                const auto dropped = MarkPanelOld();
                lines.push_back(L"書き込みの途中で止まった可能性があります。書いたかもしれないので、「設定を読み直す」で確かめてください。");
                // A run of picked values used the picks up: they were sent, not dropped, so only another kind of run says they were dropped.
                if (dropped && run_source_ != D810PlanSource::Chosen) lines.push_back(L"設定の画面で選んでいた変更 " + std::to_wstring(dropped) + L" 件の下書きは捨てました。");
            }
            Finish(L"設定の処理を最後まで終えられませんでした。", std::move(lines));
            Say("settings_write_ui_failure reason=" + outcome.error);
            return;
        }
        if (outcome.step == D810WriteScreenStep::ReadingForPlan) ApplyRead(outcome.read);
        else if (outcome.step == D810WriteScreenStep::ReadingForPanel) ApplyPanelRead(outcome.read);
        else if (outcome.step == D810WriteScreenStep::ReadingForChosen) ApplyChosenRead(outcome.read);
        else if (outcome.step == D810WriteScreenStep::Writing) ApplyRun(outcome.run);
        else ApplyReread(outcome.reread, outcome.panel_read ? &outcome.read : nullptr);
    }
    // The panel's model from a read: the picks of the model it replaces are dropped first (the count is returned).
    std::size_t ReplaceModel(const D810PlanRead& read) {
        const std::size_t dropped = model_ ? draft_.Discard(*model_) : 0; // before the new model: a draft of another read counts 0
        ++generation_;
        model_ = BuildD810PanelModel(controller_.Table(), read.snapshots[0], read.verified[0], read.snapshots[1], read.verified[1], generation_);
        draft_ = D810PanelDraft(generation_);
        panel_snapshots_ = read.snapshots;
        panel_stale_ = false;
        panel_cameras_ok_ = true;
        panel_notice_.clear();
        ++panel_serial_;
        ++draft_serial_;
        return dropped;
    }
    std::size_t DropPanel() {
        const std::size_t dropped = model_ ? draft_.Discard(*model_) : 0;
        model_.reset();
        panel_snapshots_ = {};
        panel_open_ = false;
        panel_stale_ = false;
        panel_cameras_ok_ = true;
        panel_notice_.clear();
        ++panel_serial_;
        ++draft_serial_;
        return dropped;
    }
    // The read made for "N 件を書き込む…": the controller makes the plan of the picks (`choices_`) from the last read it made
    // (this read is only its number; the flags of the bodies are the controller's own), then the confirmation.
    void ApplyChosenRead(const D810PlanRead& read) {
        if (!read.complete) {
            panel_cameras_ok_ = false;
            Finish(L"書く前の読み取りを最後まで終えられませんでした。何も書いていません。", {D810WriteReasonText(read.reason)});
            Say("settings_write_ui_chosen_read_incomplete=1 reason=" + read.reason);
            return;
        }
        panel_cameras_ok_ = true; // both cameras answered
        const auto result = controller_.PlanChosen(read, choices_);
        if (!result.Ok()) {
            std::vector<std::wstring> lines;
            for (const auto& reason : result.reasons) lines.push_back(D810PlanReasonText(reason, true));
            Finish(L"書けません。何も書いていません。", std::move(lines));
            Say("settings_write_ui_plan_refused=1 reasons=" + std::to_string(result.reasons.size()));
            return;
        }
        const auto& plan = *result.plan;
        Say("settings_write_ui_plan steps=" + std::to_string(plan.steps.size()) + " source=chosen");
        if (plan.steps.empty()) {
            controller_.Discard();
            Finish(L"書くものはありません。何も書いていません。", {L"選んだ値は、どちらのカメラも今の値と同じです。"});
            return;
        }
        plan_ = plan;
        step_ = D810WriteScreenStep::Confirming;
        Refresh();
        auto view = BuildD810ChosenConfirmation(plan, read.snapshots, model_ ? &*model_ : nullptr);
        SetStatusLine(L"書く内容を確かめてください（まだ何も書いていません）。");
        SetView(std::move(view));
    }
    void ApplyPanelRead(const D810PlanRead& read) {
        if (!read.complete) {
            // With a camera that could not be closed Live cannot be started again: Finish says so instead.
            std::vector<std::wstring> lines{D810WriteReasonText(read.reason)};
            if (!close_failed_) lines.push_back(L"ライブは止まっています。「ライブ再開」で再開できます。");
            Finish(L"両台の設定を読めませんでした。設定の画面は開きません。何も書いていません。", std::move(lines));
            Say("settings_write_ui_panel_read_incomplete=1 reason=" + read.reason);
            return;
        }
        ReplaceModel(read);
        panel_open_ = true;
        step_ = D810WriteScreenStep::Idle;
        Refresh();
        SetStatusLine(L"両台の設定を読みました（読み取りのみ）。値を選ぶだけでは、カメラには何も送りません。");
        if (!status_.capture_allowed) {
            status_stop_ = BlockText();
            status_line_ += L" " + status_stop_;
        }
        Say("settings_write_ui_panel_opened=1 setting_writes=0");
    }
    void ApplyRead(const D810PlanRead& read) {
        if (!read.complete) {
            panel_cameras_ok_ = false; // a read of the copy that did not finish, with the panel open, also leaves the cameras not as the panel read them
            Finish(L"両台の設定を読めませんでした。何も書いていません。", {D810WriteReasonText(read.reason)});
            Say("settings_write_ui_plan_read_incomplete=1 reason=" + read.reason);
            return;
        }
        const auto result = controller_.PlanCopy(read.snapshots[0], read.snapshots[1]);
        if (!result.Ok()) {
            std::vector<std::wstring> lines;
            for (const auto& reason : result.reasons) lines.push_back(D810PlanReasonText(reason));
            Finish(L"写せません。何も書いていません。", std::move(lines));
            Say("settings_write_ui_plan_refused=1 reasons=" + std::to_string(result.reasons.size()));
            return;
        }
        const auto& plan = *result.plan;
        Say("settings_write_ui_plan steps=" + std::to_string(plan.steps.size()) + " skipped=" + std::to_string(plan.skipped.size()));
        if (plan.steps.empty()) {
            std::vector<std::wstring> lines{L"CAM-B の設定は、書ける項目について CAM-A と同じです。"};
            AddSkipped(lines, plan);
            controller_.Discard();
            Finish(L"書くものはありません。何も書いていません。", std::move(lines));
            return;
        }
        plan_ = plan;
        step_ = D810WriteScreenStep::Confirming;
        Refresh();
        D810WriteScreenView view;
        view.confirmation = true;
        view.title = L"CAM-A の設定を CAM-B に写す前の確認（まだ何も書いていません）";
        // The two notices of ADR-0038 decision 5 come first: a window too small for every line cuts the end.
        view.lines.push_back(L"自動では元に戻りません。書く前の値に戻す時は、本体で操作してください。");
        view.lines.push_back(L"書き込みは項目ごとに 1 回だけです。失敗しても再送しません。結果を確かめられない時は撮影を止めます。");
        view.lines.push_back(L"項目: CAM-B の今の値 → 書く値（CAM-A から読んだ値）");
        for (const auto& step : plan.steps) view.lines.push_back(L"  " + StepLine(step));
        AddSkipped(view.lines, plan);
        view.lines.push_back(L"よければ「書き込む（1回だけ）」、やめる時は「やめる」を押してください。");
        SetStatusLine(L"写す内容を確かめてください（まだ何も書いていません）。");
        SetView(std::move(view));
    }
    // The cameras may have been written: the panel's values are old and its picks are used up (or, after a copy, dropped).
    // Returns the number of changes the picks stood for.
    std::size_t MarkPanelOld() {
        if (!panel_open_ || !model_) return 0;
        const auto dropped = draft_.Discard(*model_);
        panel_stale_ = true;
        ++panel_serial_;
        ++draft_serial_;
        return dropped;
    }
    void ApplyRun(const D810WriteRun& run) {
        plan_.reset();
        const std::size_t dropped_picks = MarkPanelOld();
        // A run that was stopped before it sent anything for a reason (a camera that did not open, a body that changed) leaves the cameras not as they were found.
        panel_cameras_ok_ = !(run.sent == 0 && !run.reason.empty());
        Say("settings_write_ui_result verdict=" + std::string(D810WriteVerdictToken(run.verdict)) + " sent=" + std::to_string(run.sent) +
            " reason=" + (run.reason.empty() ? std::string("none") : run.reason));
        const bool chosen = run_source_ == D810PlanSource::Chosen;
        // The items of a copy whose read-back did not match the value written: they are the items that differ now. Another verdict knows none.
        mismatch_items_.clear();
        if (!chosen && run.verdict == D810WriteVerdict::Mismatch) {
            std::vector<std::wstring> labels;
            for (const auto& outcome : run.steps)
                if (outcome.verdict == D810WriteVerdict::Mismatch) labels.push_back(D810WriteItemLabel(outcome.step.item));
            mismatch_items_ = D810JoinItemLabels(labels);
        }
        std::vector<std::wstring> lines;
        if (chosen) {
            lines = D810ChosenRunLines(run);
        } else {
            for (const auto& outcome : run.steps) {
                std::wstring line = L"  " + StepLine(outcome.step) + L" / 結果: " + D810WriteVerdictText(outcome.verdict);
                if (outcome.readback) line += L"（読み戻し " + D810WriteValueText(outcome.step.code, *outcome.readback) + L"）";
                lines.push_back(std::move(line));
            }
        }
        if (!run.reason.empty()) {
            const auto* chosen_text = chosen ? D810ChosenReasonText(run.reason.substr(0, run.reason.find(':'))) : nullptr;
            lines.push_back(L"止めた理由: " + (chosen_text ? std::wstring(chosen_text) + L"（" + D810WidenAscii(run.reason) + L"）" : D810WriteReasonText(run.reason)));
        }
        lines.push_back(L"再送も、前の値への書き戻しもしていません。");
        // The read that every run makes before it sends ended without a clean close: nothing was sent, and the screen holds as stage A does.
        const bool close_failed_before_send =
            run.verdict == D810WriteVerdict::NotSent && run.sent == 0 && close_failed_ && run.reason.starts_with("reread_incomplete");
        if (dropped_picks && !chosen) lines.push_back(L"設定の画面で選んでいた、書いていない変更 " + std::to_wstring(dropped_picks) + L" 件は捨てました。");
        std::wstring title;
        const std::wstring who = chosen ? L"選んだ値" : L"CAM-B";
        // A picked-value run counts steps (an item on a camera), so its title says both the items and the steps.
        std::wstring counted = std::to_wstring(run.sent) + L" 件";
        if (chosen) {
            std::vector<D810WriteItem> sent_items;
            for (const auto& outcome : run.steps)
                if (outcome.sent && std::find(sent_items.begin(), sent_items.end(), outcome.step.item) == sent_items.end()) sent_items.push_back(outcome.step.item);
            counted = std::to_wstring(sent_items.size()) + L" 項目・" + counted;
        }
        switch (run.verdict) {
        case D810WriteVerdict::Match: title = (chosen ? L"選んだ値を書きました" : L"CAM-B に書きました") + std::wstring(L": 一致（") + (chosen ? counted : std::to_wstring(run.sent) + L" 項目") + L"、読み戻した値が書いた値と同じ）"; break;
        case D810WriteVerdict::Mismatch: title = who + (chosen ? L"の書き込み" : L"への書き込み") + L": 不一致（送った" + (chosen ? L" " + counted : L"項目 " + std::to_wstring(run.sent)) + L"）"; break;
        case D810WriteVerdict::Unknown: title = who + (chosen ? L"の書き込み" : L"への書き込み") + L": 不明（結果を確かめられません。送った" + (chosen ? L" " + counted : L"項目 " + std::to_wstring(run.sent)) + L"）"; break;
        case D810WriteVerdict::NotSent:
            title = close_failed_before_send ? L"何も書いていません。書く前に読んだあと、カメラとの接続を閉じられなかったため、ライブは再開できません。" :
                                               L"何も書いていません";
            break;
        }
        Finish(std::move(title), std::move(lines), close_failed_before_send);
    }
    // `panel_read`: the read for the panel that followed the reread (null when the panel is not open).
    void ApplyReread(const D810RereadResult& reread, const D810PlanRead* panel_read = nullptr) {
        Say("settings_write_ui_reread complete=" + std::to_string(reread.complete) + " released=" + std::to_string(reread.check.released) +
            " reason=" + (reread.reason.empty() ? std::string("none") : reread.reason));
        // What the panel did on the way, said under the result.
        std::vector<std::wstring> panel_lines;
        std::size_t dropped_picks = 0;
        if (panel_read) {
            if (panel_read->complete) {
                if (const auto dropped = ReplaceModel(*panel_read)) {
                    dropped_picks = dropped;
                    panel_lines.push_back(L"書いていない変更 " + std::to_wstring(dropped) + L" 件を捨てました。設定の画面は、読み直した値になりました。");
                }
            } else {
                panel_cameras_ok_ = false;
                panel_lines.push_back(L"設定の画面の値は読み直せていません（前の値のままです）。" + D810WriteReasonText(panel_read->reason));
            }
        }
        const auto finish = [&](std::wstring title, std::vector<std::wstring> lines) {
            for (const auto& line : panel_lines) lines.push_back(line);
            Finish(std::move(title), std::move(lines));
            // The status line says how many picks the new read dropped.
            if (dropped_picks) status_line_ += L"（書いていない変更 " + std::to_wstring(dropped_picks) + L" 件を捨てました）";
        };
        if (!reread.complete) {
            panel_cameras_ok_ = false;
            finish(L"読み直しを最後まで終えられませんでした。撮影の止めは変えていません。", {D810WriteReasonText(reread.reason)});
            return;
        }
        if (reread.reason == "record_unwritable") {
            finish(L"読み直しの結果を記録に書けなかったため、撮影の止めは解いていません。", {D810WriteReasonText(reread.reason)});
            return;
        }
        // A reread that compared the cameras names the items that read differently (a plain item name: not one that could not be read or
        // compared, which is not a difference of values); any other result knows none.
        mismatch_items_.clear();
        if (!reread.check.released && !reread.by_planned_values) {
            std::vector<std::wstring> labels;
            for (const auto& difference : reread.check.differences)
                if (difference.find(':') == std::string::npos && difference != "record_unreadable" && difference != "nothing_planned")
                    labels.push_back(D810WriteItemNameLabel(difference));
            mismatch_items_ = D810JoinItemLabels(labels);
        }
        if (reread.check.released) {
            finish(reread.by_planned_values ? L"読み直しました: 書いた値は、各台でそのまま読めました。" : L"読み直しました: 止めの対象の項目は CAM-A と CAM-B で同じです。", {});
            return;
        }
        if (reread.by_planned_values) {
            // The record holds a plan of picked values: the cameras are not compared; each is checked against what was written
            // (D810ChosenDifferenceText tells each symbol of the check.) The controller takes this rule only for a history that holds a
            // plan of picked values and no damaged part of the record (chosen_unresolved and not history_damaged); anything else is
            // compared camera against camera, below.
            std::vector<std::wstring> lines{L"書いた値と違う項目（または読めない項目）:"};
            for (const auto& difference : reread.check.differences) lines.push_back(D810ChosenDifferenceText(difference));
            finish(L"読み直しました: 書いた値と違う項目があります。", std::move(lines));
            return;
        }
        std::vector<std::wstring> lines{L"違う項目（または読めない項目）:"};
        for (const auto& difference : reread.check.differences) {
            // A symbol of the planned values (two colons) does not belong to this rule; if one comes, it is told by its own symbol, not as an item name.
            if (difference == "record_unreadable" || difference.find(':') != difference.rfind(':')) { lines.push_back(D810ChosenDifferenceText(difference)); continue; }
            const auto colon = difference.find(':');
            std::wstring line = L"  " + D810WriteItemNameLabel(difference.substr(0, colon));
            if (colon != std::string::npos) line += difference.substr(colon + 1) == "unreadable" ? L"（読めない）" : L"（本体の別の中身に頼る値で比べられない）";
            lines.push_back(std::move(line));
        }
        if (reread.history_damaged) lines.push_back(std::wstring(L"  ") + kD810RecordDamagedAdvice);
        const bool record_unreadable = reread.check.differences.size() == 1 && reread.check.differences[0] == "record_unreadable";
        finish(record_unreadable ? L"読み直しました: 操作の記録を読めないため、止めは解いていません。" : L"読み直しました: CAM-A と CAM-B で違う項目があります。", std::move(lines));
    }

    D810SettingsWriteController& controller_;
    AccessFactory access_;
    Options options_;
    D810WriteStatus status_;
    D810WriteScreenStep step_{D810WriteScreenStep::Idle};
    std::optional<D810WritePlan> plan_;
    std::uint64_t plan_id_{};
    std::optional<D810WriteScreenView> view_;
    std::uint64_t view_serial_{};
    std::wstring status_line_;
    std::wstring status_stop_; // the stop sentence at the end of status_line_ (see StatusLineStop), or empty
    void SetStatusLine(std::wstring line) {
        status_line_ = std::move(line);
        status_stop_.clear();
    }
    std::shared_ptr<std::atomic<bool>> stop_;
    std::future<Outcome> worker_;
    bool close_failed_{};
    // The panel: the model of the last read, the picks on it and the read it came from.
    bool panel_open_{}, panel_stale_{};
    std::optional<D810PanelModel> model_;
    D810PanelDraft draft_;
    std::array<D810SettingsSnapshot, 2> panel_snapshots_;
    std::uint64_t generation_{}, panel_serial_{}, draft_serial_{};
    // The source of the plan the last confirmation ran.
    D810PlanSource run_source_{D810PlanSource::CopyAToB};
    // The items known to differ, said as D810JoinItemLabels says them (see BlockText); empty when not known.
    std::wstring mismatch_items_;
    // The picks the plan in the making is built from (a copy of the draft taken when "N 件を書き込む…" was pressed).
    std::vector<D810CameraChoice> choices_;
    // The last thing the panel did with the cameras ended (a read or a reread that did not finish, or a run stopped before it
    // sent, did not).
    bool panel_cameras_ok_{true};
    // A note on the line under the panel about the last pick (a follow that had to be removed).
    std::wstring panel_notice_;
};

// --- Around the screen: what the development preview decided in its window, without a window ---------------------------
// The preview and the camera agent both call these; neither keeps a decision of its own. The words are the preview's.

// The names of the controls and the words of the panel.
inline constexpr const wchar_t* kD810CopyButtonLabel = L"A の設定を B に写す";
inline constexpr const wchar_t* kD810ConfirmButtonLabel = L"書き込む（1回だけ）";
inline constexpr const wchar_t* kD810DiscardButtonLabel = L"やめる";
inline constexpr const wchar_t* kD810RereadButtonLabel = L"設定を読み直す";
inline constexpr const wchar_t* kD810PanelOpenLabel = L"カメラの設定";
inline constexpr const wchar_t* kD810PanelCloseLabel = L"設定の画面を閉じる";
inline constexpr const wchar_t* kD810PanelCloseRestartLabel = L"閉じてライブに戻る";
inline constexpr const wchar_t* kD810PanelCancelLabel = L"変更を取り消す";
inline constexpr const wchar_t* kD810PanelSameAsALabel = L"A と同じにする";
// "N 件を書き込む…": the number of changes the picks stand for.
inline std::wstring D810PanelWriteLabel(std::size_t dirty) { return std::to_wstring(dirty) + L" 件を書き込む…"; }
// The name of the panel's close button: it says what closing does (only a panel that stopped Live itself gives it back).
inline const wchar_t* D810PanelCloseButtonLabel(bool will_restart_live) { return will_restart_live ? kD810PanelCloseRestartLabel : kD810PanelCloseLabel; }
inline constexpr const wchar_t* kD810PanelTitle = L"カメラの設定（ライブは止めています。値を選んだだけでは、カメラには何も送りません）";
// The heads of the panel's columns: the item, CAM-A, the difference, CAM-B, "same as CAM-A".
inline constexpr std::array<const wchar_t*, 5> kD810PanelHeaders{L"項目", L"CAM-A（左・基準）", L"差", L"CAM-B（右）", L"B を A に揃える"};
// The same heads with the words in brackets given: `a_word` is the word of the side where CAM-A sits ("左・基準" or "右"), `b_word` that of
// CAM-B. The columns stay in alias order. D810PanelHeadersFor(L"左・基準", L"右") holds the same text as kD810PanelHeaders.
inline std::array<std::wstring, 5> D810PanelHeadersFor(std::wstring_view a_word, std::wstring_view b_word) {
    return {std::wstring(L"項目"), L"CAM-A（" + std::wstring(a_word) + L"）", std::wstring(L"差"), L"CAM-B（" + std::wstring(b_word) + L"）",
        std::wstring(L"B を A に揃える")};
}
// Put after the value of a row that is only read.
inline constexpr const wchar_t* kD810PanelReadOnlySuffix = L"（読むだけ）";

// The host's own state that the decisions around the screen need. The preview fills it from its window (the names in brackets);
// the camera agent from its session. Nothing here is read from a camera.
struct D810SettingsHostConditions {
    // The host's condition for the read buttons: both Live sessions stopped and closed, no other read running, no camera that
    // could not be closed, nothing else holding the cameras (CanReadSettings).
    bool ready{};
    // The settings controls stand on the screen: both Live sessions are stopped and joined and the host is not closing
    // (preview_joined && !closing).
    bool shown{};
    // Both Live sessions run and answer: the state in which the Live stop control stops them (SettingsPanelLiveStoppable).
    bool live_stoppable{};
    // Both Live sessions are joined and closed and nothing is pending: the state a Live restart needs (LiveStoppedAndClosed).
    bool live_stopped_and_closed{};
    // A capture is asked for or under way (capture_pending, capture_future).
    bool capture_running{};
    // A capture failed and Live may not be restarted (capture_restart_blocked).
    bool capture_failed{};
    // A camera could not be closed: no further read, write or Live restart (settings_close_failed).
    bool close_failed{};
    // The host is closing (closing).
    bool closing{};
    // A read of the settings other than this screen's runs (the stage A read, settings_future).
    bool other_read_busy{};
};

// The panel stops Live when it is opened while Live runs, and gives it back when it is closed (#416, ADR-0041). The stop and the
// restart are the host's own "ライブ停止" / "ライブ再開" controls, asked for by the panel; nothing about a capture or a camera changes.
// `open_pending`: the operator asked for the panel while Live runs; the panel reads the cameras when Live is stopped and closed
// (PendingTick), and is given up when a capture, a close, a failed close or a long wait gets in the way.
// `stopped_live`: the panel stopped Live itself. Only then does closing it start Live again; a Live stopped by hand stays stopped.
// Both are cleared by any restart of Live (Clear) and by the panel's own end.
class D810SettingsPanelLiveHold {
public:
    using Clock = std::chrono::steady_clock;
    // How long Live may take to stop for the panel before the panel gives up (the stop of a session is a few seconds).
    static constexpr std::chrono::seconds kPendingLimit{30};
    bool open_pending{}, stopped_live{};
    Clock::time_point pending_since{};
    unsigned auto_stops{}, auto_restarts{};

    void Clear() {
        open_pending = false;
        stopped_live = false;
    }
    // The panel may stop Live by itself only when nothing holds capture or has failed: a held capture, a host that is closing, a
    // failed capture and a camera that could not be closed leave Live to the operator's own controls.
    bool MayStopLive(const D810SettingsWriteScreen& screen, const D810SettingsHostConditions& host) const {
        if (open_pending) return false;
        return host.live_stoppable && screen.Status().capture_allowed && !host.capture_failed && !host.close_failed && !host.capture_running &&
            screen.PanelOpenOffered(true);
    }
    // Closing the panel starts Live again only when: the panel stopped Live itself, nothing holds capture or has failed, the host is
    // not closing, and the last thing the panel did with the cameras ended (a read that did not finish, or a write that was stopped
    // before it sent, is not followed by starting the cameras). Live and the cameras are in the state a restart needs (the panel being
    // open is not counted: it is closed first).
    bool WillRestartLive(const D810SettingsWriteScreen& screen, const D810SettingsHostConditions& host) const {
        if (!stopped_live) return false;
        return !host.closing && screen.Status().capture_allowed && screen.PanelCamerasWereFine() && !host.capture_failed && !host.close_failed &&
            !(host.other_read_busy || screen.Busy()) && host.live_stopped_and_closed;
    }

    // The panel's open control was pressed. ReadNow: Live is stopped and closed already (stopped by hand); the host reads both cameras
    // for the panel (D810SettingsWriteScreen::RequestPanelOpen) and says the screen's OfferText. StopLive: Live runs; the host stops it
    // by its "ライブ停止" control's own path and, when that stop was taken, calls LiveStopTaken. Refused: `text` says why.
    enum class OpenAction : std::uint8_t { ReadNow, StopLive, Refused };
    struct OpenPress {
        OpenAction action{OpenAction::Refused};
        std::wstring text;
    };
    OpenPress PressOpen(const D810SettingsWriteScreen& screen, const D810SettingsHostConditions& host) const {
        if (host.ready) return {OpenAction::ReadNow, {}};
        if (MayStopLive(screen, host)) return {OpenAction::StopLive, {}};
        if (!screen.Status().capture_allowed)
            return {OpenAction::Refused, L"撮影を止めている間は、設定の画面を開くために、ライブを自動では止めません。先に「ライブ停止」を押してください。"};
        return {OpenAction::Refused, L"今は設定の画面を開けません（撮影・読み取りの途中、または両台の切断を確かめられていません）。"};
    }
    // Added to the host's status line after the stop it sent for the panel was taken, and logged.
    static constexpr const wchar_t* kLiveStopNotice = L"（止まったら、両台の設定を読んで、設定の画面を開きます）";
    static constexpr const char* kLiveStopLog = "settings_write_ui_panel_live_stop=1 capture_requests=0 setting_writes=0";
    // The stop the panel asked for was taken: the panel waits for both sessions to close, and closing it will give Live back.
    void LiveStopTaken(Clock::time_point now) {
        open_pending = true;
        stopped_live = true;
        pending_since = now;
        ++auto_stops;
    }

    // Every tick of the host, after the screen's Poll: Live was stopped for the panel; read when both sessions are closed (ReadNow:
    // the host calls RequestPanelOpen and says the screen's OfferText), give up when something else got in the way (GaveUp: the host
    // says `text` and logs `log`).
    enum class PendingStep : std::uint8_t { None, GaveUp, ReadNow };
    struct PendingTickResult {
        PendingStep step{PendingStep::None};
        std::wstring text;
        std::string log;
    };
    PendingTickResult PendingTick(const D810SettingsWriteScreen& screen, const D810SettingsHostConditions& host, Clock::time_point now) {
        if (!open_pending) return {};
        const bool too_long = now - pending_since > kPendingLimit;
        if (host.closing || host.capture_running || host.capture_failed || host.close_failed || !screen.Status().capture_allowed || too_long) {
            Clear();
            return {PendingStep::GaveUp,
                too_long ? L"設定の画面は開きませんでした。ライブの停止が終わらなかったためです。ライブが止まったら「両台の設定を読む」か「カメラの設定」を、動いていれば「ライブ停止」を押してください。"
                         : L"設定の画面は開きませんでした。撮影の止めが掛かっているか、撮影の失敗・窓を閉じる途中・切断の失敗のためです。ライブは「ライブ停止」「ライブ再開」で操作できます。",
                "settings_write_ui_panel_open_given_up=1 setting_writes=0"};
        }
        if (host.ready) {
            open_pending = false;
            return {PendingStep::ReadNow, {}, {}};
        }
        return {};
    }
    // After the tick's own work (PendingTick and the read it asked for): a panel that did not open holds no Live.
    void Settle(const D810SettingsWriteScreen& screen) {
        if (!screen.PanelOpen() && !open_pending && !screen.Busy()) stopped_live = false;
    }

    // The panel's close control was pressed. NotOffered: nothing happens. RestartLive: the panel closed; the host logs `log`, starts
    // Live by its "ライブ再開" control's own path, and then adds `text` to its status line. LiveStays: the panel closed and Live stays
    // stopped; `text` is the status line (what closing did, why Live stays stopped and how to get it back).
    enum class CloseAction : std::uint8_t { NotOffered, RestartLive, LiveStays };
    // `said`: what the close itself said, without the leading space (RestartLive only): the whole of `text` but that space. A host that
    // shows the line it already has and adds this one (the window) uses `text`; a host that shows only what was added uses `said`.
    struct ClosePress {
        CloseAction action{CloseAction::NotOffered};
        std::wstring text;
        std::string log;
        std::wstring said;
    };
    ClosePress PressClose(D810SettingsWriteScreen& screen, const D810SettingsHostConditions& host) {
        if (!screen.PanelCloseOffered()) return {};
        const bool restart = WillRestartLive(screen, host); // before the panel goes: it knows how its last camera operation ended
        const bool stopped_by_panel = stopped_live;
        screen.ClosePanel();
        const std::wstring closed = screen.StatusLine();
        if (restart) {
            // The panel stopped Live and took its place: Live starts again, by the "ライブ再開" control's own path.
            ++auto_restarts;
            return {CloseAction::RestartLive, L" " + closed, "settings_write_ui_panel_live_restart=1 setting_writes=0", closed};
        }
        Clear();
        // Why Live stays stopped, and how to get it back; the "ライブ再開" control is named only where it can be pressed.
        const wchar_t* why = host.close_failed ? L" カメラとの接続を閉じられなかったため、ライブは再開できません。この画面を閉じて、本体・USB接続を確認してください。" :
            host.capture_failed ? L" 撮影に失敗したあとのため、ライブは再開できません。この画面を閉じて、もう一度起動してください。" :
            !screen.Status().capture_allowed ? L" 撮影を止めているため、ライブは自動では再開しません。「ライブ再開」で再開できます。" :
            !stopped_by_panel ? L" ライブは止まったままです（この画面を開く前から止まっていたため、自動では再開しません）。「ライブ再開」で再開できます。" :
            L" ライブは止まったままです。「ライブ再開」で再開できます。";
        return {CloseAction::LiveStays, closed + why, {}};
    }
};

// One control's state: whether it stands on the screen and whether it may be pressed (the host enables it only when both hold).
struct D810ControlState {
    bool shown{};
    bool enabled{};
    bool Pressable() const { return shown && enabled; }
    bool operator==(const D810ControlState&) const = default;
};
// The 23 controls of the settings write: the four of the copy and its confirmation, the four of the panel, a drop-down per camera
// and pickable item, and "same as CAM-A" per pickable item, with the names that change.
struct D810SettingsControlStates {
    D810ControlState copy, reread, confirm, discard;
    D810ControlState panel_open, panel_close, panel_cancel, panel_write;
    std::array<std::array<D810ControlState, kD810ChoiceItemCount>, 2> picks{}; // [CAM-A, CAM-B][item]
    std::array<D810ControlState, kD810ChoiceItemCount> same_as_a{};
    // The close control's name (shown while the panel is), and "N 件を書き込む…".
    std::wstring panel_close_label;
    std::wstring panel_write_label;
    static constexpr std::size_t kCount = 8 + 2 * kD810ChoiceItemCount + kD810ChoiceItemCount;
    bool operator==(const D810SettingsControlStates&) const = default;
};
static_assert(D810SettingsControlStates::kCount == 23, "the settings write has 23 controls");
// Which of the 23 controls stand and may be pressed now. `confirm_drawn`: the host shows the whole confirmation and the confirm
// control inside its window (the preview: SettingsWriteConfirmPressable); without it the confirm control is not pressable.
// `cell_broken`: a drop-down the host could not fill whole (the preview's own; false elsewhere) is not pressable.
inline D810SettingsControlStates D810SettingsControls(const D810SettingsWriteScreen& screen, const D810SettingsPanelLiveHold& hold,
    const D810SettingsHostConditions& host, bool confirm_drawn,
    const std::array<std::array<bool, kD810ChoiceItemCount>, 2>& cell_broken = {}) {
    D810SettingsControlStates out;
    const bool ready = host.ready, shown = host.shown;
    const bool confirming = screen.Step() == D810WriteScreenStep::Confirming;
    out.copy = {shown, screen.CopyOffered(ready)};
    out.reread = {shown, screen.RereadOffered(ready)};
    out.confirm = {shown && confirming, screen.ConfirmOffered(ready) && confirm_drawn};
    out.discard = {shown && confirming, confirming && !screen.Busy()};
    // The settings panel: its controls (never together with the confirmation's), its drop-downs and the picks they show.
    const bool panel = screen.PanelOpen(), panel_shown = shown && panel;
    // Offered also while Live runs (the panel then stops it first), not while it is being stopped for the panel.
    out.panel_open = {!panel && !host.closing && !confirming && (shown || hold.open_pending || host.live_stoppable),
        !hold.open_pending && (screen.PanelOpenOffered(ready) || hold.MayStopLive(screen, host))};
    out.panel_close = {panel_shown && !confirming, screen.PanelCloseOffered()};
    out.panel_close_label = D810PanelCloseButtonLabel(hold.WillRestartLive(screen, host));
    out.panel_cancel = {panel_shown && !confirming, screen.PanelEditable() && screen.PanelEntryCount() > 0};
    // "N 件を書き込む…" is offered by the screen: a change is planned and nothing else holds the cameras.
    out.panel_write = {panel_shown && !confirming, screen.ChosenOffered(ready)};
    out.panel_write_label = D810PanelWriteLabel(screen.PanelDirty());
    const auto* model = screen.Panel();
    for (std::size_t camera = 0; camera < 2; ++camera)
        for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item) {
            const bool editable = panel_shown && model && !cell_broken[camera][item] && screen.PanelEditable() &&
                model->At(camera == 0 ? D810Camera::A : D810Camera::B, static_cast<D810ChoiceItem>(item)).Editable();
            out.picks[camera][item] = {panel_shown, editable};
        }
    for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item)
        out.same_as_a[item] = {panel_shown, panel_shown && screen.PanelSameAsAOffered(static_cast<D810ChoiceItem>(item))};
    return out;
}

// The entries of one drop-down of the panel: "読めません" alone when the cell cannot be read; else the value it reads now when that
// cannot be picked (it only stands there, with no value), then the values it offers. A pick names an entry, never a value: the
// value is taken back from the entry (D810PanelEntryValue).
struct D810PanelEntry {
    std::wstring label;
    std::optional<std::int64_t> value;
    bool operator==(const D810PanelEntry&) const = default;
};
inline std::vector<D810PanelEntry> D810PanelCellEntries(const D810PanelCell& cell) {
    std::vector<D810PanelEntry> entries;
    if (!cell.readable) {
        entries.push_back({L"読めません", std::nullopt});
        return entries;
    }
    if (!cell.current_choosable) entries.push_back({D810WidenUtf8(cell.current_text), std::nullopt});
    for (const auto& option : cell.options) entries.push_back({D810WidenUtf8(option.label), option.value});
    return entries;
}
// The value behind the entry `index`; nullopt for an entry that only stands for a value that cannot be picked, and for an index
// outside the list.
inline std::optional<std::int64_t> D810PanelEntryValue(const std::vector<D810PanelEntry>& entries, std::size_t index) {
    if (index >= entries.size()) return std::nullopt;
    return entries[index].value;
}
// Which entry a drop-down shows for `shown` (D810SettingsWriteScreen::PanelShownValue), given the value behind each entry in the
// order they stand: the first entry of that value, else the first entry that cannot be picked; -1 when neither.
inline int D810PanelShownEntry(const std::vector<std::optional<std::int64_t>>& values, const std::optional<std::int64_t>& shown) {
    int first_unpickable = -1;
    for (std::size_t k = 0; k < values.size(); ++k) {
        if (!values[k]) {
            if (first_unpickable < 0) first_unpickable = static_cast<int>(k);
            continue;
        }
        if (shown && *values[k] == *shown) return static_cast<int>(k);
    }
    return first_unpickable;
}
inline std::vector<std::optional<std::int64_t>> D810PanelEntryValues(const std::vector<D810PanelEntry>& entries) {
    std::vector<std::optional<std::int64_t>> values;
    values.reserve(entries.size());
    for (const auto& entry : entries) values.push_back(entry.value);
    return values;
}
// The entries of a cell of the screen's panel (empty while there is no panel), the entry it shows, and a pick by entry: the camera
// agent's way (a pick from the operator app names an entry; the value is taken back from the agent's own read).
inline std::vector<D810PanelEntry> D810PanelEntriesOf(const D810SettingsWriteScreen& screen, D810Camera camera, D810ChoiceItem item) {
    const auto* model = screen.Panel();
    return model ? D810PanelCellEntries(model->At(camera, item)) : std::vector<D810PanelEntry>{};
}
inline int D810PanelShownEntryOf(const D810SettingsWriteScreen& screen, D810Camera camera, D810ChoiceItem item) {
    return D810PanelShownEntry(D810PanelEntryValues(D810PanelEntriesOf(screen, camera, item)), screen.PanelShownValue(camera, item));
}
inline bool D810PanelPickEntry(D810SettingsWriteScreen& screen, D810Camera camera, D810ChoiceItem item, std::size_t index) {
    const auto value = D810PanelEntryValue(D810PanelEntriesOf(screen, camera, item), index);
    return value && screen.PanelPick(camera, item, *value);
}

// The lines said after a press, and the log lines of a pick.
// "変更を取り消す": the number of changes dropped, or the panel's summary when there were none.
inline std::wstring D810PanelCancelText(std::size_t dropped, const D810SettingsWriteScreen& screen) {
    return dropped ? L"変更予定 " + std::to_wstring(dropped) + L" 件を取り消しました。何も書いていません。" : screen.PanelSummaryText();
}
// The confirm control took the plan: what runs now.
inline std::wstring D810ConfirmStartedText(const D810SettingsWriteScreen& screen, bool ready) {
    return screen.RunIsChosen() ? screen.OfferText(ready) : std::wstring(L"CAM-B に書いています（項目ごとに1回だけ）…");
}
// The screen's last event, or what the copy offers when there is none.
inline std::wstring D810StatusOrOfferText(const D810SettingsWriteScreen& screen, bool ready) {
    return screen.StatusLine().empty() ? screen.OfferText(ready) : screen.StatusLine();
}
// The way out of the settings screen, said to the operator app's control that returns to the preparation: it cannot be pressed while the
// settings panel stands, and the panel's own close control is the way back. `close_label`: the name of that control now (it says
// whether closing also restarts Live). The development window has no control that returns to the preparation and does not say this.
inline std::wstring D810LeaveHoldText(const std::wstring& close_label) {
    return L"撮影の準備に戻るには、先に「" + close_label + L"」を押してください。";
}
// The offer line as the operator app carries it: led by the way out (the reason the return to the preparation gives) exactly when the control
// that closes the panel can be pressed (`close_pressable`: it stands and is enabled, as the host reads the control); in every other state the offer
// alone, which already says what is running or what to press. The caller decides from the control it sends, so the sentence never names a
// control that cannot be pressed.
inline std::wstring D810OfferWithLeaveHold(const std::wstring& offer, bool close_pressable, const std::wstring& close_label) {
    return close_pressable ? D810LeaveHoldText(close_label) + std::wstring(1, L' ') + offer : offer;
}
inline std::string D810PanelPickLog(D810Camera camera, D810ChoiceItem item, bool accepted) {
    return std::string("settings_write_ui_pick item=") + D810WriteItemOf(D810ChoiceWriteItem(item)).name + " camera=" + D810CameraAlias(camera) +
        " accepted=" + std::to_string(accepted) + " setting_writes=0 camera_operations=0";
}
inline std::string D810PanelSameAsALog(D810ChoiceItem item, bool accepted) {
    return std::string("settings_write_ui_pick_same_as_a item=") + D810WriteItemOf(D810ChoiceWriteItem(item)).name + " accepted=" + std::to_string(accepted) +
        " setting_writes=0 camera_operations=0";
}

// A host that is asked to close while a write or reread still runs stays until the worker has closed its camera (the operator
// must not unplug or switch off the body meanwhile), and says so. Past the limit it says what to do. There is no control that
// closes sooner: the lease would then go before the worker's camera.
class D810SettingsCloseWait {
public:
    using Clock = std::chrono::steady_clock;
    // How long the closing host waits for a worker that does not end before it says what to do (longer than the longest write
    // time, 120 s for a plan of picked values, plus the watchdog's 12 s).
    std::chrono::milliseconds stuck_limit{150000};
    bool wait_shown{}, stuck_shown{};
    Clock::time_point wait_since{};
    unsigned stuck_notices{};
    enum class Notice : std::uint8_t { None, Waiting, Stuck };
    struct Step {
        // The host stays open.
        bool holds{};
        Notice notice{Notice::None};
        // The status line and the window title to show now (Waiting, Stuck), and the line to log (Stuck).
        std::wstring status;
        std::wstring title;
        std::string log;
    };
    // `busy`: a write or reread of the screen still runs.
    Step Hold(bool busy, Clock::time_point now) {
        Step step;
        if (!busy) return step;
        step.holds = true;
        if (!wait_shown) {
            wait_shown = true;
            wait_since = now;
            step.notice = Notice::Waiting;
            step.status = L"設定の書き込み・読み直しの終わりを待っています。終わるまで USB を抜かず、本体の電源を切らないでください。";
            step.title = L"A0 - 設定の書き込みの終わりを待っています（USB を抜かないでください）";
        } else if (!stuck_shown && now - wait_since >= stuck_limit) {
            stuck_shown = true;
            ++stuck_notices;
            step.notice = Notice::Stuck;
            step.status = L"応答がありません。タスクマネージャーでこのプログラムを終わらせてから、本体の電源を入れ直してください。"
                          L"次の起動では撮影が止まったまま始まる事があります。読み直して一致を確かめるまでは撮らないでください。";
            step.title = L"A0 - 応答がありません（設定の書き込み・読み直しが終わりません）";
            step.log = "settings_write_window_stuck=1 waited_seconds=" + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(now - wait_since).count()) +
                " forced_close=0";
        }
        return step;
    }
};
} // namespace a0::phase0::experimental
