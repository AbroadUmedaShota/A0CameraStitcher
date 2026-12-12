// The sentences of the shared settings parts on the v3 pipe (#416, #351): every sentence the shared settings parts of the
// development preview can make (the settings screen, its panel, the Live hold of the panel, the 23 controls and the lines around
// them) is carried by the camera agent as it is, in a field of the cameraSettings answer. A sentence there follows the rules of a
// sentence that may name a camera alias (IsWpdAgentV3Text) and is at most 512 bytes of UTF-8; a longer one makes the whole answer
// unwritable (the writer throws) and the operator app would distrust the Agent.
//
// What is checked:
//   1. every wide literal of the screen header, alone (the source is read, so a new literal is checked without a change here);
//   2. what the free functions make from every token of their tables and every item, camera and verdict;
//   3. the sentences the screen and the panel's Live hold put together from the parts in 1 and 2 inside their members
//      (written out below as the members write them; each names the member it follows).
// A sentence over the limit is not cut and not reworded here: the test fails and names it, and the words are a decision of the
// owner (the agreement does not cut a sentence either).
//
// What counts is the sentence the Agent puts in one field, not the sentence a window draws in one line. Where the window joins two
// sentences ("what the line said" + " " + "the stop sentence"), the Agent carries each in a field of its own, always, whatever the
// length of the two together: the line in `notice` (D810SettingsWriteScreen::StatusLineWithoutStop) and the stop sentence in
// `stopNotice` (StatusLineStop). Nothing is chosen between them, cut or left out, so each is checked alone against the 512 bytes, and
// the pair that is longer than 512 bytes once joined is named below (SplitPair). Where the window adds a sentence to the line it
// already shows (a Live stop or restart the panel asked for), the Agent carries the added sentence alone.
#include "a0/phase0/experimental/d810_settings_write_screen.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace a0::phase0::experimental;

int checks = 0;
int failures = 0;
// Panel read lines and stop sentences that are over 512 bytes once joined with a space (the window's one line), and that the Agent
// therefore carries as two fields, each under 512 bytes.
int split_pairs = 0;
std::size_t longest_pair = 0;
std::size_t longest = 0;
std::string longest_where;

std::string Utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) return "\xFF"; // not UTF-16 that can be written: refused by the text rule below
    std::string out(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length, nullptr, nullptr);
    return out;
}

void Sentence(const std::string& utf8, const std::string& where) {
    ++checks;
    if (utf8.size() > longest) {
        longest = utf8.size();
        longest_where = where;
    }
    if (utf8.size() > kWpdAgentMaxTextBytes) {
        ++failures;
        std::cerr << "FAIL over " << kWpdAgentMaxTextBytes << " bytes (" << utf8.size() << "): " << where << '\n';
        return;
    }
    if (!IsWpdAgentV3Text(utf8, true)) {
        ++failures;
        std::cerr << "FAIL not a pipe sentence: " << where << '\n';
    }
}
void Sentence(const std::wstring& text, const std::string& where) { Sentence(Utf8(text), where); }

void Expect(bool ok, const std::string& what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL " << what << '\n';
    }
}

std::string ReadSource(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open the screen header");
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

// The wide literals of the source, as UTF-8 (the source is UTF-8, and its literals hold no escape).
std::vector<std::string> WideLiterals(const std::string& source) {
    std::vector<std::string> out;
    static const std::regex literal("L\"((?:[^\"\\\\]|\\\\.)*)\"");
    for (auto it = std::sregex_iterator(source.begin(), source.end(), literal); it != std::sregex_iterator(); ++it) out.push_back((*it)[1]);
    return out;
}

// The tokens of a table of `{"token", L"..."}` entries in the source.
std::vector<std::string> Tokens(const std::string& source) {
    std::vector<std::string> out;
    static const std::regex entry("\\{\"([a-z_]+)\", L\"");
    for (auto it = std::sregex_iterator(source.begin(), source.end(), entry); it != std::sregex_iterator(); ++it) {
        if (std::find(out.begin(), out.end(), (*it)[1].str()) == out.end()) out.push_back((*it)[1]);
    }
    return out;
}

// The one literal of the source that starts with `start` (UTF-8). The parts the members put together are taken from the source.
std::wstring Part(const std::vector<std::string>& literals, std::string_view start) {
    std::vector<std::string> found;
    for (const auto& text : literals)
        if (text.starts_with(start) && std::find(found.begin(), found.end(), text) == found.end()) found.push_back(text);
    if (found.size() != 1U) throw std::runtime_error("a part of a sentence is not one literal: " + std::string(start));
    return D810WidenUtf8(found.front());
}

// The literal of the source that is exactly `text`.
std::wstring Exact(const std::vector<std::string>& literals, std::string_view text) {
    if (std::find(literals.begin(), literals.end(), text) == literals.end()) throw std::runtime_error("not a literal: " + std::string(text));
    return D810WidenUtf8(text);
}

std::wstring W(const std::string& text) { return D810WidenUtf8(text); }

constexpr std::array<D810WriteItem, kD810WriteItemCount> kItems{D810WriteItem::ExposureMode, D810WriteItem::IsoAuto,
    D810WriteItem::Iso, D810WriteItem::ShutterSpeed, D810WriteItem::Aperture, D810WriteItem::WhiteBalance, D810WriteItem::Metering,
    D810WriteItem::ExposureCompensation};

// Values whose text is long for each code: the raw form of the widest type, the excluded white balance values, Bulb and Time,
// exposures that do not name a fraction, and the ends of the bands.
std::vector<std::int64_t> LongValues() {
    return {0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 13, 64, 100, 1100, 12800, 25600, 0x7fff, 0x8010, 0x8011, 0x8012, 0x8013, 0xfffe, 0xffff,
        9999, 10000, 12345, 300000, 0x7fffffff, 0xfffffffd, 0xfffffffe, 0xffffffff, -1, -32768};
}

void CheckWords(const std::vector<std::string>& literals) {
    for (const auto& text : literals) Sentence(text, "literal: " + text.substr(0, 60));
    for (const auto item : kItems) Sentence(D810WriteItemLabel(item), "item label");
    for (const auto* header : kD810PanelHeaders) Sentence(header, "column head");
    Sentence(kD810PanelTitle, "panel title");
    for (std::size_t dirty = 0; dirty <= 2U * kD810ChoiceItemCount; ++dirty) Sentence(D810PanelWriteLabel(dirty), "write label");
    for (const bool restart : {false, true}) Sentence(D810PanelCloseButtonLabel(restart), "close label");
    Sentence(D810SettingsPanelLiveHold::kLiveStopNotice, "Live stop notice");
}

void CheckBlocks() {
    for (const auto block : {D810CaptureBlock::None, D810CaptureBlock::Mismatch, D810CaptureBlock::Unknown, D810CaptureBlock::Unconfirmed,
             D810CaptureBlock::Unreadable})
        for (const bool chosen : {false, true})
            for (const bool damaged : {false, true})
                Sentence(D810CaptureBlockText(block, chosen, damaged), "capture block " + std::to_string(static_cast<int>(block)) +
                    (chosen ? " chosen" : " copy") + (damaged ? " damaged" : ""));
    // A mismatch that names the items that differ, at the longest list that is said (all wide characters, three bytes each in UTF-8).
    for (const bool damaged : {false, true})
        Sentence(D810CaptureBlockText(D810CaptureBlock::Mismatch, false, damaged, std::wstring(kD810MaxJoinedItemLabels, L'あ')),
            std::string("capture block mismatch with the longest list of items") + (damaged ? " damaged" : ""));
}

void CheckReasons(const std::vector<std::string>& literals, const std::vector<std::string>& tokens) {
    // The longest tail a token is given by the controller: a camera and the longest item name.
    const std::vector<std::string> tails{"", ":CAM-B", ":CAM-A", ":CAM-B:exposure_compensation", ":exposure_compensation:CAM-B",
        ":CAM-B:exposure_compensation:CAM-A"};
    const auto confirm_refused = Part(literals, "確定できませんでした。何も書いていません: ");
    const auto stopped = Part(literals, "止めた理由: ");
    const auto panel_old = Part(literals, "設定の画面の値は読み直せていません（前の値のままです）。");
    for (const auto& token : tokens)
        for (const auto& tail : tails) {
            const auto reason = token + tail;
            const auto told = D810WriteReasonText(reason);
            Sentence(told, "reason " + reason);
            for (const bool chosen : {false, true}) {
                Sentence(D810PlanReasonText(reason, chosen), "plan reason " + reason);
                // ApplyRun: the line of the reason the run stopped for.
                const auto* chosen_text = chosen ? D810ChosenReasonText(reason.substr(0, reason.find(':'))) : nullptr;
                Sentence(stopped + (chosen_text ? std::wstring(chosen_text) + L"（" + D810WidenAscii(reason) + L"）" : told),
                    "stop reason " + reason);
            }
            Sentence(confirm_refused + told, "confirm refused " + reason);  // ConfirmShownPlan
            Sentence(panel_old + told, "panel not read again " + reason);    // ApplyReread
            Sentence(D810PanelLockText(token.c_str()), "lock " + token);
            for (const auto item : kItems) Sentence(D810WriteSkippedLine(item, reason), "skipped " + reason);
        }
    for (const char* camera : {"CAM-A", "CAM-B"})
        for (const char* what : {"iso_auto_not_off", "exposure_mode_not_manual_set_on_body"})
            Sentence(D810PlanReasonText(std::string(what) + ":" + camera, true), std::string("precondition ") + what);
    for (const auto& spec : kD810WriteItems)
        for (const char* camera : {"CAM-A", "CAM-B"})
            for (const char* why : {"unreadable", "content_dependent", "not_planned_value", "not_manual", "not_off", "other"}) {
                Sentence(D810ChosenDifferenceText(std::string(spec.name) + ":" + camera + ":" + why), "difference");
            }
    for (const char* special : {"record_unreadable", "nothing_planned", "white_balance:unreadable", "x"})
        Sentence(D810ChosenDifferenceText(special), "difference");
}

void CheckValues() {
    for (const auto& spec : kD810WriteItems)
        for (const auto before : LongValues())
            for (const auto value : LongValues()) {
                const D810WriteStep step{D810Camera::B, spec.item, spec.codes[0], before, value};
                Sentence(D810WriteStepLine(step), std::string("step line ") + spec.name);
            }
    for (const auto item : kD810ChoiceItems)
        for (const auto value : LongValues()) {
            Sentence(W(D810ChoiceLabel(item, value)), "entry label");
            Sentence(W(D810ChoiceCurrentText(item, value)), "current text");
            Sentence(D810ChoiceValueText(D810ChoiceWriteItem(item), static_cast<std::uint16_t>(D810SettingOf(D810ChoiceSettingId(item)).code), value),
                "choice value");
        }
}

// The longest confirmation and result of picked values: every item on both cameras, values with long texts, values the
// application cannot set again (no reading: the plain value text), CAM-A written.
void CheckChosenViews() {
    D810WritePlan plan;
    plan.source = D810PlanSource::Chosen;
    for (const auto camera : {D810Camera::B, D810Camera::A})
        for (const auto item : kD810ChoiceItems) {
            const auto write_item = D810ChoiceWriteItem(item);
            plan.steps.push_back({camera, write_item, D810WriteItemOf(write_item).codes[0], 0xfffffffe, 0xffffffff});
        }
    const std::array<D810SettingsSnapshot, 2> no_reading{};
    const auto view = BuildD810ChosenConfirmation(plan, no_reading, nullptr);
    Sentence(view.title, "chosen confirmation title");
    for (const auto& line : view.lines) Sentence(line, "chosen confirmation line");
    for (const auto verdict : {D810WriteVerdict::NotSent, D810WriteVerdict::Match, D810WriteVerdict::Mismatch, D810WriteVerdict::Unknown}) {
        D810WriteRun run;
        for (const auto& step : plan.steps) run.steps.push_back({step, verdict != D810WriteVerdict::NotSent, 0xffffffff, verdict});
        for (const auto& line : D810ChosenRunLines(run)) Sentence(line, "chosen run line");
    }
}

// The pair that does not fit one field joined: a mismatch of a copy held with a damaged record, opened on a panel. Joined with a
// space (the window's one line) it is over 512 bytes; the Agent carries the line in `notice` and the stop sentence with its advice in
// `stopNotice`, and both are carried whole.
void SplitPair(const std::wstring& panel_read) {
    const auto stop = D810CaptureBlockText(D810CaptureBlock::Mismatch, false, true);
    const auto line_bytes = Utf8(panel_read).size();
    const auto stop_bytes = Utf8(stop).size();
    Expect(line_bytes + 1U + stop_bytes > kWpdAgentMaxTextBytes, "the pair of a held copy mismatch and a damaged record is over 512 bytes joined");
    Expect(line_bytes <= kWpdAgentMaxTextBytes && stop_bytes <= kWpdAgentMaxTextBytes,
        "the line and the stop sentence of that pair are each at most 512 bytes: both are carried, one in each field");
    Sentence(panel_read, "split pair, notice");
    Sentence(stop, "split pair, stopNotice");
    Expect(stop.find(kD810RecordDamagedAdvice) != std::wstring::npos, "the stop sentence of that pair holds the advice on the damaged record");
}

// The sentences the members put together. Each block names the member it follows.
void CheckMembers(const std::vector<std::string>& literals) {
    std::vector<std::wstring> blocks;
    for (const auto block : {D810CaptureBlock::Mismatch, D810CaptureBlock::Unknown, D810CaptureBlock::Unconfirmed, D810CaptureBlock::Unreadable})
        for (const bool chosen : {false, true})
            for (const bool damaged : {false, true}) {
                // A damaged record is never told by the values written (D810ReleasesByPlannedValues): chosen and damaged together
                // do not come from the controller.
                if (chosen && damaged) continue;
                blocks.push_back(D810CaptureBlockText(block, chosen, damaged));
            }
    // ApplyPanelRead: the status line after the panel was read, with the stop sentence when capture is held. The line goes in `notice`
    // and the stop sentence in `stopNotice`, every time; each is checked alone. A pair that is over 512 bytes joined (the window's
    // one line) is counted: it is the case the two fields are for.
    const auto panel_read = Part(literals, "両台の設定を読みました（読み取りのみ）。");
    Sentence(panel_read, "panel read line (notice) without a stop sentence");
    for (const auto& block : blocks) {
        const auto joined_bytes = Utf8(panel_read).size() + 1U + Utf8(block).size();
        if (joined_bytes > kWpdAgentMaxTextBytes) {
            ++split_pairs;
            longest_pair = std::max(longest_pair, joined_bytes);
        }
        Sentence(panel_read, "panel read line (notice) with a stop sentence: " + Utf8(block).substr(0, 60));
        Sentence(block, "stop sentence (stopNotice): " + Utf8(block).substr(0, 60));
    }
    SplitPair(panel_read);

    // ApplyReread: a reread title with the picks it dropped.
    const auto dropped = Part(literals, "（書いていない変更 ") + L"10" + Part(literals, " 件を捨てました）");
    for (const auto& text : literals)
        if (text.starts_with("読み直し")) Sentence(W(text) + dropped, "reread status line " + text.substr(0, 40));

    // PanelSummaryText: the note of a removed follow, then the line of the panel.
    const auto removed = Part(literals, ": CAM-B はその値を受け付けないため、「A と同じ」を外しました。");
    std::vector<std::wstring> cores{Part(literals, "書き込みのあと、または書き込みの途中で止まったあとです。「設定を読み直す」を押して、最新"),
        Part(literals, "この版では、値を選んで書くことはできません"), Part(literals, "値を選ぶと「変更予定」になります。"),
        Part(literals, "変更予定 ") + L"10" + Part(literals, " 件（まだ何も書いていません）。")};
    for (const auto item : kD810ChoiceItems)
        for (const auto& core : cores) Sentence(D810ChoiceItemLabel(item) + removed + L" " + core, "panel summary with a note");

    // D810SettingsPanelLiveHold::PressClose: what closing did (ClosePress::said, which the Agent carries for a restart of Live, without the
    // space the window puts before it), and with why Live stays stopped (ClosePress::text for LiveStays).
    const std::vector<std::wstring> closed{Part(literals, "設定の画面を閉じました。"),
        L"書いていない変更 10" + Part(literals, " 件を捨てて、設定の画面を閉じました。")};
    for (const auto& text : closed) {
        Sentence(text, "close and restart");
        for (const auto& why : literals)
            if (why.starts_with(" ") && why.find("再開") != std::string::npos) Sentence(text + W(why), "close, Live stays");
    }

    // OfferText: what a copy writes, every item named.
    std::wstring every;
    for (const auto item : kItems) every += (every.empty() ? L"" : L"・") + std::wstring(D810WriteItemLabel(item));
    const auto copy_offer = Part(literals, "「A の設定を B に写す」: 両台の露出の 5 項目") + every + Part(literals, " だけで、ほかは読むだけです。");
    Sentence(copy_offer, "copy offer");

    // D810OfferWithLeaveHold: the offer of the operator app while the panel stands and can be closed is led by the way out (the reason of the
    // control that returns to the preparation) and a space. The offers that the screen can have then are every one of OfferText that is not a
    // running step: the close failure, no enabled row, a hold of the record (a mismatch alone is not one: it lets a plan through, so its
    // text is never the offer), the table that is not valid, the screen that is not ready, and the copy. Both names of the close control.
    std::vector<std::wstring> idle_offers{Part(literals, "カメラとの接続を閉じられませんでした。この画面を閉じて、本体・USB接続を確認してください。"),
        Part(literals, "「A の設定を B に写す」は押せません") + Part(literals, "書く相手の本体（機種・版）も確かめていないため"),
        Part(literals, "「A の設定を B に写す」は今は押せません"), Part(literals, "「A の設定を B に写す」は、両台のライブを止めて切断を確かめた後に"), copy_offer};
    for (const auto block : {D810CaptureBlock::Unknown, D810CaptureBlock::Unconfirmed, D810CaptureBlock::Unreadable})
        for (const bool damaged : {false, true}) idle_offers.push_back(D810CaptureBlockText(block, false, damaged));
    for (const auto& label : {std::wstring(kD810PanelCloseLabel), std::wstring(kD810PanelCloseRestartLabel)}) {
        const auto leave = Part(literals, "撮影の準備に戻るには、先に「") + label + Part(literals, "」を押してください。");
        Expect(leave == D810LeaveHoldText(label), "the way out that the members put together is the one the shared function makes");
        Sentence(leave, "way out of the settings screen");
        for (const auto& offer : idle_offers) Sentence(leave + L" " + offer, "offer led by the way out: " + Utf8(offer).substr(0, 60));
    }

    // Finish: the last line of a result when a camera could not be closed (every read, a run and a failure of the worker), whole, and without its
    // first sentence where the title says it (the read before a write).
    const auto close_live = Part(literals, "カメラとの接続を閉じられなかったため、ライブは再開できません。");
    const auto close_next = Part(literals, "撮影もできません。この画面を閉じて、");
    Sentence(close_live + close_next, "last line of a result: a camera could not be closed");
    Sentence(close_next, "last line of a result: the title already says the close failure");
    Sentence(Part(literals, "何も書いていません。書く前に読んだあと、"), "title: a camera could not be closed after the read before a write");

    // ApplyRun: the titles (the most steps a plan of picked values has: five items on two cameras) and the lines of a copy.
    const std::wstring counted = L"5" + Part(literals, " 項目・") + L"10" + Exact(literals, " 件");
    const auto who = Exact(literals, "選んだ値");
    Sentence(Part(literals, "選んだ値を書きました") + Part(literals, ": 一致（") + counted + Part(literals, "、読み戻した値が書いた値と同じ）"), "title match");
    Sentence(who + Part(literals, "の書き込み") + Part(literals, ": 不一致（送った") + L" " + counted + L"）", "title mismatch");
    Sentence(who + Part(literals, "の書き込み") + Part(literals, ": 不明（結果を確かめられません。送った") + L" " + counted + L"）", "title unknown");
    for (const auto& spec : kD810WriteItems)
        for (const auto verdict : {D810WriteVerdict::Match, D810WriteVerdict::Mismatch, D810WriteVerdict::Unknown}) {
            const D810WriteStep step{D810Camera::B, spec.item, spec.codes[0], 0xfffffffe, 0xffffffff};
            Sentence(L"  " + D810WriteStepLine(step) + Part(literals, " / 結果: ") + D810WriteVerdictText(verdict) + L"（読み戻し " +
                D810WriteValueText(step.code, 0xffffffff) + L"）", std::string("copy result line ") + spec.name);
        }
    // Apply, ApplyRun, ApplyReread and D810PanelCancelText: the counts of the picks dropped.
    Sentence(Part(literals, "設定の画面で選んでいた変更 ") + L"10" + Part(literals, " 件の下書きは捨てました。"), "picks dropped on a failure");
    Sentence(Part(literals, "設定の画面で選んでいた、書いていない変更 ") + L"10" + Part(literals, " 件は捨てました。"), "picks dropped by a copy");
    Sentence(L"書いていない変更 10" + Part(literals, " 件を捨てました。設定の画面は、読み直した値になりました。"), "picks dropped by a reread");
    Sentence(Part(literals, "変更予定 ") + L"10" + Part(literals, " 件を取り消しました。何も書いていません。"), "picks cancelled");

    // D810SettingsCloseWait: the lines of a host that waits to close.
    D810SettingsCloseWait wait;
    const auto now = D810SettingsCloseWait::Clock::now();
    for (const auto& step : {wait.Hold(true, now), wait.Hold(true, now + wait.stuck_limit)}) {
        Sentence(step.status, "close wait status");
        Sentence(step.title, "close wait title");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: settings_write_wire_text_tests <d810_settings_write_screen.hpp>\n";
        return 2;
    }
    try {
        const auto source = ReadSource(argv[1]);
        const auto literals = WideLiterals(source);
        if (literals.size() < 200U) throw std::runtime_error("the screen header was not read whole");
        CheckWords(literals);
        CheckBlocks();
        CheckReasons(literals, Tokens(source));
        CheckValues();
        CheckChosenViews();
        CheckMembers(literals);
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "FAIL unexpected exception: " << error.what() << '\n';
    }
    std::cout << "checks=" << checks << " failures=" << failures << " longest=" << longest << " (" << longest_where << ") split_pairs=" << split_pairs << " longest_pair=" << longest_pair << "\n";
    return failures == 0 ? 0 : 1;
}
