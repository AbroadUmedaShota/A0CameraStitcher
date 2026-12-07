// The development preview and the operator app's Camera Agent make the same plan, the same writes, the same record, the same panel,
// the same controls and the same sentences for the camera settings write (#416, #351; design 5(a), 5(b)).
//
// This file holds:
//   - the development side, assembled without a window: the settings screen, the Live hold of the panel and the 23 controls, driven the way
//     the preview's window drives them (HandleSettingsWriteCommand and SettingsWriteTimer of src/phase0/experimental/wpd_settings_write_ui.hpp,
//     each press written out below with the shared call it makes), over the synthetic bodies of tests/settings_write_fake_bodies.hpp;
//   - the script catalog (a script is a list of presses and, for the cameras, a hook on the synthetic world; the same script goes to both sides);
//   - the operator side (RunOperator): the same script, as the pipe's JSON, through the real v3 dispatcher and session over the same world,
//     returning the same Outcome. The one thing it needs from the product is a boundary of the settings write that takes the world's record
//     and the world's access (MakeOperatorBoundary, the slot): the product's own factory builds its record and its access from the real
//     settings folder and the real cameras, and no product code is changed by this ticket. While the slot returns nothing the agreement test
//     and the pipe checks FAIL. A missing operator side is never read as an agreement;
//   - the tests that need no operator side: what the development side says and sends in each scene (written out by hand, not read from the
//     product), the rules of the write as checks of the writes that reached the bodies and of the record, the sentences' limits, the entry of a
//     drop-down and its value, the control that shows the comparison is not blind, and the source of the window (it calls the shared functions
//     and has no judgement of its own).
//
// Everything is synthetic: in-process WPD value objects and a record in memory. No device, no camera, no window, no pipe, and no file of the
// settings folder (the operator side's record store root is a folder of its own under the temporary folder). Argument 1 is the repository
// root; argument 2 is "dev" (everything that needs no operator side), "agreement" (the comparison with the operator side), "pipe" (the checks
// of the pipe over the operator side) or nothing (all three).
#include "a0/phase0/experimental/d810_settings_write_screen.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"
#include "a0/phase0/experimental/wpd_settings_write.hpp"
#include "d810_settings_write_test_access.hpp"
#include "record_root_test_seam.hpp"
#include "settings_write_fake_bodies.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
using namespace a0::phase0::experimental::test_fakes;
namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;

int checks = 0;
int failures = 0;

void Expect(bool ok, const std::string& what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAILED " << what << "\n";
    }
}

std::string Utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) return "\xFF";
    std::string out(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length, nullptr, nullptr);
    return out;
}
bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
std::string Hex4(unsigned value) {
    char text[16];
    std::snprintf(text, sizeof text, "%04x", value);
    return text;
}
const char* Short(D810Camera camera) { return camera == D810Camera::A ? "A" : "B"; }
std::size_t Count(const std::string& text, const std::string& part) {
    std::size_t n = 0;
    if (part.empty()) return 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++n;
    return n;
}
std::string WithoutSpaces(const std::string& text) {
    std::string out;
    for (const char c : text)
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') out += c;
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The synthetic world: two bodies, the access over them, the record in memory (or a record that fails after some appends),
// and the controller of the product table. What reached a body is kept on a tape, in the order it happened.
// ---------------------------------------------------------------------------------------------------------------------
struct World {
    MemoryJournal memory;
    std::unique_ptr<FailingJournal> failing;
    D810CameraOwnership owner;
    std::unique_ptr<D810SettingsWriteController> controller;
    // CAM-A: M, ISO auto off, ISO 64, shutter 1667, aperture 800, white balance 4, metering 2.
    // CAM-B: the same modes, ISO 100, shutter 333, aperture 560, white balance 2, metering 3.
    FakeWriteBody a = Body(1667, 800, 64), b = Body(333, 560, 100);
    FakeAccess access;
    // "open A", "close B", "A 1016(500f)": the opens and closes and every request that reached a body.
    std::vector<std::string> tape;

    explicit World(int journal_appends_ok = -1) {
        D810SettingsJournal* used = &memory;
        if (journal_appends_ok >= 0) {
            failing = std::make_unique<FailingJournal>(memory, journal_appends_ok);
            used = failing.get();
        }
        controller = std::make_unique<D810SettingsWriteController>(*used, owner);
        access.bodies[0] = &a;
        access.bodies[1] = &b;
        // The bodies report the model and version that the product table names for them.
        const auto& table = kD810ProductWriteTable;
        access.model[1] = table.verified_model;
        access.firmware[1] = table.verified_firmware;
        if (D810TextPresent(table.verified_firmware_a)) {
            access.model[0] = table.verified_model;
            access.firmware[0] = table.verified_firmware_a;
        }
        a.props[0x5005].current = 4;
        a.props[0x500b].current = 2;
        a.after = [this](const std::string& entry) { tape.push_back("A " + entry); };
        b.after = [this](const std::string& entry) { tape.push_back("B " + entry); };
    }
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // The record that both sides write: the one in memory, or the one that fails after some appends.
    D810SettingsJournal& Journal() { return failing ? static_cast<D810SettingsJournal&>(*failing) : static_cast<D810SettingsJournal&>(memory); }
};

// The access the screen's worker is handed: the world's own, with the order of the opens and closes on the tape.
struct TapAccess final: D810SettingsCameraAccess {
    explicit TapAccess(World& world): world_(world) {}
    D810OpenedCamera Open(D810Camera camera) override {
        world_.tape.push_back(std::string("open ") + Short(camera));
        return world_.access.Open(camera);
    }
    bool Close(D810Camera camera) override {
        world_.tape.push_back(std::string("close ") + Short(camera));
        return world_.access.Close(camera);
    }
private:
    World& world_;
};
std::unique_ptr<D810SettingsCameraAccess> MakeTapAccess(World& world) { return std::make_unique<TapAccess>(world); }

// ---------------------------------------------------------------------------------------------------------------------
// What a side says after a press: everything the operator sees, as text, so that two sides can be compared line by line.
// ---------------------------------------------------------------------------------------------------------------------
struct Said {
    std::string frame;
    int step{};
    bool busy{};
    // The record holds the capture (the amber line of the preview).
    bool capture_held{};
    // The controls ({shown, enabled}, the names of the eight buttons; the 15 controls of the panel only while the panel stands).
    std::vector<std::string> controls;
    // The line above the buttons, the line the "N 件を書き込む…" control says, the line the last press said, and the line under the panel.
    // The pipe carries neither the line of the "N 件を書き込む…" control nor the plan: the operator side leaves `chosen_offer` and `plan` empty
    // and the comparison does not read them (the confirmation's own lines, `view`, are compared).
    std::string offer, chosen_offer, notice, summary;
    // The plan the confirmation was made from: its steps and what was observed (the development side only).
    std::vector<std::string> plan;
    // The panel: heads, the seven rows (label, values, difference, notes).
    std::vector<std::string> panel;
    // The ten drop-downs: their entries (label and whether a value stands behind it) and the entry they show.
    std::vector<std::string> cells;
    // The confirmation or the result: its title and lines.
    std::vector<std::string> view;
    bool operator==(const Said&) const = default;
};

struct Outcome {
    std::string origin;   // "dev" or "operator"
    std::string scenario;
    std::vector<Said> frames;
    // What each pick press named: the entry's place in its drop-down, never a value.
    std::vector<std::string> picks;
    // The title of the result after the confirm press settled.
    std::string result_title;
    // Everything that reached a body or was opened or closed, in order.
    std::vector<std::string> tape;
    // The record, with the operation ids and the times put out.
    std::vector<std::string> journal;
    // The block right after the confirm press settled (the run's own result), at the end of the script, and after a controller was made again.
    // The block after every press that settled, read from the record that both sides write (the operator side has no other way to read it).
    std::string block_after_run;
    std::string block;
    std::string block_after_restart;
    std::vector<std::string> block_trail;
    // The record holds the capture at the end of the script, and after the Agent (or the screen) was made again over the same record.
    bool capture_held{};
    bool capture_held_after_restart{};
    // The code the operator side's capture press is refused with once Live runs again (the session's own view of the hold). Operator side only.
    std::string capture_refusal;
    std::string capture_refusal_after_restart;
    bool close_failed{};
    // What the bodies were left with, and what each advertised.
    std::array<std::map<std::uint16_t, std::int64_t>, 2> final_values;
    std::array<std::map<std::uint16_t, std::vector<std::int64_t>>, 2> advertised;
    std::array<std::map<std::uint16_t, int>, 2> begins_by_code;
    int forbidden{};
    bool overlap{};
};

std::string BitsOf(bool shown, bool enabled) { return std::string(shown ? "shown" : "hidden") + (enabled ? "+enabled" : "+disabled"); }
std::string Bits(const D810ControlState& state) { return BitsOf(state.shown, state.enabled); }
std::string ItemName(std::size_t item) { return std::string(D810WriteItemOf(D810ChoiceWriteItem(kD810ChoiceItems[item])).name); }
// The controls of a frame, in one order for both sides: the eight buttons' states and the two names that change, the names of the other six,
// then (while the panel stands) the ten drop-downs' pick controls, CAM-A's first, and the five "same as A" controls.
std::vector<std::string> ControlsText(const D810SettingsControlStates& c, bool panel_stands) {
    std::vector<std::string> out;
    const auto add = [&](const std::string& name, const D810ControlState& state) { out.push_back(name + " " + Bits(state)); };
    add("copy", c.copy);
    add("reread", c.reread);
    add("confirm", c.confirm);
    add("discard", c.discard);
    add("panel_open", c.panel_open);
    add("panel_close", c.panel_close);
    out.push_back("panel_close_label " + Utf8(c.panel_close_label));
    add("panel_cancel", c.panel_cancel);
    add("panel_write", c.panel_write);
    out.push_back("panel_write_label " + Utf8(c.panel_write_label));
    out.push_back(std::string("label copy ") + Utf8(kD810CopyButtonLabel));
    out.push_back(std::string("label reread ") + Utf8(kD810RereadButtonLabel));
    out.push_back(std::string("label confirm ") + Utf8(kD810ConfirmButtonLabel));
    out.push_back(std::string("label discard ") + Utf8(kD810DiscardButtonLabel));
    out.push_back(std::string("label panel_open ") + Utf8(kD810PanelOpenLabel));
    out.push_back(std::string("label panel_cancel ") + Utf8(kD810PanelCancelLabel));
    if (!panel_stands) return out;
    for (std::size_t camera = 0; camera < 2; ++camera)
        for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item) add(std::string("pick ") + (camera == 0 ? "A " : "B ") + ItemName(item), c.picks[camera][item]);
    for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item) add(std::string("same_as_a ") + ItemName(item), c.same_as_a[item]);
    return out;
}
std::vector<std::string> PlanText(const D810SettingsWriteScreen& screen) {
    std::vector<std::string> out;
    const auto& plan = D810SettingsWriteTestAccess::Plan(screen);
    if (!plan) return out;
    out.push_back(std::string("source=") + (plan->source == D810PlanSource::Chosen ? "chosen" : "copy"));
    for (const auto& step : plan->steps)
        out.push_back(std::string("step ") + D810CameraAlias(step.camera) + " " + D810WriteItemOf(step.item).name + " code=" + Hex4(step.code) +
            " before=" + std::to_string(step.before) + " value=" + std::to_string(step.value));
    for (const auto& seen : plan->observed)
        out.push_back(std::string("observed ") + D810CameraAlias(seen.camera) + " code=" + Hex4(seen.code) + " value=" + std::to_string(seen.value));
    return out;
}
// The entries of a drop-down as the pipe carries them: the label and whether a value stands behind it (never the value itself).
using EntryView = std::pair<std::string, bool>;
std::vector<EntryView> EntryViewsOf(const std::vector<D810PanelEntry>& entries) {
    std::vector<EntryView> out;
    for (const auto& entry : entries) out.emplace_back(Utf8(entry.label), entry.value.has_value());
    return out;
}
std::string EntriesText(const std::vector<EntryView>& entries) {
    std::string out;
    for (const auto& entry : entries) out += "[" + entry.first + (entry.second ? "|pick" : "|-") + "]";
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The scripts. A script is the same for both sides: the presses (the operator's side names an entry of a drop-down, never a value; the
// harness looks the entry up from the value in the list the side itself shows) and hooks on the world (what the cameras do from then on).
// ---------------------------------------------------------------------------------------------------------------------
enum class Kind { OpenPanel, ClosePanel, Pick, PickSameAsA, CancelPicks, WriteChosen, Copy, Confirm, Discard, Reread, World };
struct Act {
    Kind kind{Kind::OpenPanel};
    D810Camera camera{D810Camera::B};
    D810ChoiceItem item{D810ChoiceItem::Iso};
    std::int64_t value{};
    std::function<void(World&)> world;
    std::string label;
};
Act Press(Kind kind, const std::string& label) {
    Act act;
    act.kind = kind;
    act.label = label;
    return act;
}
Act PickValue(D810Camera camera, D810ChoiceItem item, std::int64_t value) {
    Act act = Press(Kind::Pick, std::string("pick ") + Short(camera) + " " + D810WriteItemOf(D810ChoiceWriteItem(item)).name + " " + std::to_string(value));
    act.camera = camera;
    act.item = item;
    act.value = value;
    return act;
}
Act SameAsA(D810ChoiceItem item) {
    Act act = Press(Kind::PickSameAsA, std::string("same as A ") + D810WriteItemOf(D810ChoiceWriteItem(item)).name);
    act.item = item;
    return act;
}
Act OnWorld(const std::string& label, std::function<void(World&)> change) {
    Act act = Press(Kind::World, label);
    act.world = std::move(change);
    return act;
}

// What a scene has to do, written out by hand from the rules of the write (not read from the product).
struct Wanted {
    // The writes that reached the bodies, in order: "B 500f" is a write begin of code 0x500f on CAM-B.
    std::vector<std::string> begins;
    std::optional<std::string> block;
    std::string title_has, title_lacks;
    // What the bodies hold at the end for the codes the scene names: {code, value}.
    std::vector<std::pair<std::uint16_t, std::int64_t>> a_values, b_values;
    // The follow-up scenes only: the block after the settled press number n (the number of the act, from 0), and the presses after which the
    // settled frame shows a confirmation.
    std::vector<std::pair<std::size_t, std::string>> block_at;
    std::vector<std::size_t> confirmation_at;
};
struct Scenario {
    std::string name;
    int journal_appends_ok{-1};
    std::function<void(World&)> setup;
    std::vector<Act> acts;
    Wanted wanted;
};

std::vector<Scenario> Scenarios() {
    using Item = D810ChoiceItem;
    const auto A = D810Camera::A, B = D810Camera::B;
    std::vector<Scenario> all;
    const auto three_picks = [&] {
        // A fault scene: CAM-B's two items and one of CAM-A's. The first write fails; nothing else is to be sent, to either camera.
        return std::vector<Act>{Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), PickValue(B, Item::Aperture, 1100), PickValue(A, Item::Iso, 200),
            Press(Kind::WriteChosen, "write the picks"), Press(Kind::Confirm, "confirm"), Press(Kind::Reread, "reread"), Press(Kind::ClosePanel, "close the panel")};
    };
    {
        Scenario s;
        s.name = "match";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), PickValue(B, Item::Aperture, 1100), PickValue(A, Item::Metering, 4),
            Press(Kind::WriteChosen, "write the picks"), Press(Kind::Confirm, "confirm"), Press(Kind::Reread, "reread"), Press(Kind::ClosePanel, "close the panel")};
        s.wanted.begins = {"B 500f", "B 5007", "A 500b"};
        s.wanted.block = "none";
        s.wanted.title_has = "一致";
        s.wanted.title_lacks = "不一致";
        s.wanted.b_values = {{0x500f, 200}, {0x5007, 1100}, {0x500d, 333}, {0x5005, 2}, {0x500b, 3}};
        s.wanted.a_values = {{0x500b, 4}, {0x500f, 64}, {0x500d, 1667}, {0x5007, 800}, {0x5005, 4}};
        all.push_back(std::move(s));
    }
    {
        // The body answers the first write with another value than it was given: the read-back differs.
        Scenario s;
        s.name = "readback_differs";
        s.setup = [](World& w) { w.b.apply_as[0x500f] = 400; };
        s.acts = three_picks();
        s.wanted.begins = {"B 500f"};
        s.wanted.block = "mismatch";
        s.wanted.title_has = "不一致";
        s.wanted.b_values = {{0x500f, 400}, {0x5007, 560}};
        s.wanted.a_values = {{0x500f, 64}};
        all.push_back(std::move(s));
    }
    {
        // The body cannot be read after the write: the result cannot be known.
        Scenario s;
        s.name = "readback_unreadable";
        s.setup = [](World& w) { w.b.unreadable_after_write.insert(0x500f); };
        s.acts = three_picks();
        s.wanted.begins = {"B 500f"};
        s.wanted.block = "unknown";
        s.wanted.title_has = "不明";
        s.wanted.b_values = {{0x5007, 560}};
        s.wanted.a_values = {{0x500f, 64}};
        all.push_back(std::move(s));
    }
    {
        // The transfer fails after the begin was sent: the write is not known to have happened.
        Scenario s;
        s.name = "transfer_fails_after_send";
        s.setup = [](World& w) { w.b.data_fail.insert(0x500f); };
        s.acts = three_picks();
        s.wanted.begins = {"B 500f"};
        s.wanted.block = "unknown";
        s.wanted.title_has = "不明";
        s.wanted.b_values = {{0x500f, 100}, {0x5007, 560}};
        s.wanted.a_values = {{0x500f, 64}};
        all.push_back(std::move(s));
    }
    {
        // CAM-B cannot be closed after the write session (set just before the confirm press).
        Scenario s;
        s.name = "close_fails";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), Press(Kind::WriteChosen, "write the picks"),
            OnWorld("CAM-B can no longer be closed", [](World& w) { w.access.close_ok[1] = false; }), Press(Kind::Confirm, "confirm"), Press(Kind::Reread, "reread"),
            Press(Kind::ClosePanel, "close the panel")};
        s.wanted.begins = {"B 500f"};
        s.wanted.b_values = {{0x500f, 200}};
        s.wanted.a_values = {{0x500f, 64}};
        all.push_back(std::move(s));
    }
    {
        // The record takes the plan line and the first step line and then refuses: nothing is sent.
        Scenario s;
        s.name = "journal_unwritable";
        s.journal_appends_ok = 2;
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), PickValue(A, Item::Iso, 200), Press(Kind::WriteChosen, "write the picks"),
            Press(Kind::Confirm, "confirm"), Press(Kind::Reread, "reread"), Press(Kind::ClosePanel, "close the panel")};
        s.wanted.title_lacks = "一致";
        s.wanted.b_values = {{0x500f, 100}};
        s.wanted.a_values = {{0x500f, 64}};
        all.push_back(std::move(s));
    }
    {
        // The copy of CAM-A's settings to CAM-B (design 5(a) item 7): every item the table opens, in the table's order, on CAM-B only.
        Scenario s;
        s.name = "copy_a_to_b";
        s.acts = {Press(Kind::Copy, "copy A to B"), Press(Kind::Confirm, "confirm"), Press(Kind::Reread, "reread")};
        s.wanted.begins = {"B 500f", "B 500d", "B 5007", "B 5005", "B 500b"};
        s.wanted.block = "none";
        s.wanted.title_has = "一致";
        s.wanted.title_lacks = "不一致";
        s.wanted.b_values = {{0x500f, 64}, {0x500d, 1667}, {0x5007, 800}, {0x5005, 4}, {0x500b, 2}};
        s.wanted.a_values = {{0x500f, 64}, {0x500d, 1667}, {0x5007, 800}, {0x5005, 4}, {0x500b, 2}};
        all.push_back(std::move(s));
    }
    {
        // "Same as CAM-A": CAM-B takes CAM-A's pick. CAM-B is written first and CAM-A last, each item once.
        Scenario s;
        s.name = "same_as_a_both_cameras";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(A, Item::Iso, 200), SameAsA(Item::Iso), PickValue(B, Item::Aperture, 1100),
            Press(Kind::WriteChosen, "write the picks"), Press(Kind::Confirm, "confirm"), Press(Kind::ClosePanel, "close the panel")};
        s.wanted.begins = {"B 500f", "B 5007", "A 500f"};
        s.wanted.block = "none";
        s.wanted.title_has = "一致";
        s.wanted.b_values = {{0x500f, 200}, {0x5007, 1100}};
        s.wanted.a_values = {{0x500f, 200}};
        all.push_back(std::move(s));
    }
    {
        // The operator looks at the confirmation and says no: nothing is written.
        Scenario s;
        s.name = "discarded_confirmation";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), Press(Kind::WriteChosen, "write the picks"), Press(Kind::Discard, "discard"),
            Press(Kind::ClosePanel, "close the panel")};
        s.wanted.block = "none";
        s.wanted.b_values = {{0x500f, 100}};
        all.push_back(std::move(s));
    }
    {
        // Presses that have to be refused: a value the camera does not offer, a confirm with no plan, a write with no change, a pick that is cancelled.
        Scenario s;
        s.name = "refused_presses";
        s.acts = {Press(Kind::Confirm, "confirm with no plan"), Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 999),
            Press(Kind::WriteChosen, "write with no change"), PickValue(B, Item::Iso, 200), Press(Kind::CancelPicks, "cancel the picks"),
            Press(Kind::Confirm, "confirm with no plan"), Press(Kind::ClosePanel, "close the panel")};
        s.wanted.block = "none";
        s.wanted.b_values = {{0x500f, 100}};
        all.push_back(std::move(s));
    }
    return all;
}

// The scenes after the ten (design 5(b), the Agent's side of the block), run on both sides like the ten. Written from the rules that
// tests/d810_settings_write_tests.cpp holds for the controller (ChosenRelease, RereadReleases): a write that did not take blocks capture as a
// mismatch; a reread that reads every planned value on its camera releases it; a reread that cannot read an item changes nothing; a new plan
// may be made while a mismatch holds (only an unknown, unconfirmed or unreadable block refuses one).
std::vector<Scenario> FollowUps() {
    using Item = D810ChoiceItem;
    const auto A = D810Camera::A, B = D810Camera::B;
    std::vector<Scenario> all;
    // CAM-A answers its ISO write with the value it had: the read-back differs from the plan.
    const auto not_taken = [](World& w) { w.a.apply_as[0x500f] = 64; };
    {
        Scenario s;
        s.name = "chosen_release_by_planned_values";
        s.setup = not_taken;
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), PickValue(A, Item::Iso, 200), Press(Kind::WriteChosen, "write the picks"),
            Press(Kind::Confirm, "confirm"), Press(Kind::ClosePanel, "close the panel"),
            OnWorld("CAM-A is brought to its planned value", [](World& w) {
                w.a.apply_as.clear();
                w.a.props[0x500f].current = 200;
            }),
            Press(Kind::Reread, "reread")};
        s.wanted.begins = {"B 500f", "A 500f"};
        s.wanted.block = "mismatch";
        s.wanted.block_at = {{4, "mismatch"}, {7, "none"}};
        s.wanted.confirmation_at = {3};
        s.wanted.b_values = {{0x500f, 200}};
        s.wanted.a_values = {{0x500f, 200}};
        all.push_back(std::move(s));
    }
    {
        // An item that cannot be read leaves the block as it was; a plan made while the mismatch holds is offered, written once, and the
        // reread that finds both cameras at their planned values releases the block.
        Scenario s;
        s.name = "unreadable_keeps_the_block_and_a_fixing_plan_passes";
        s.setup = not_taken;
        using Prop = std::decay_t<decltype(std::declval<World&>().a.props.at(0x500f))>;
        const auto saved = std::make_shared<std::optional<Prop>>();
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), PickValue(A, Item::Iso, 200), Press(Kind::WriteChosen, "write the picks"),
            Press(Kind::Confirm, "confirm"), Press(Kind::ClosePanel, "close the panel"),
            OnWorld("CAM-A's ISO can no longer be read", [saved](World& w) {
                *saved = w.a.props.at(0x500f);
                w.a.props.erase(0x500f);
            }),
            Press(Kind::Reread, "reread"),
            OnWorld("CAM-A reads again and takes a write", [saved](World& w) {
                w.a.props[0x500f] = **saved;
                w.a.apply_as.clear();
            }),
            Press(Kind::OpenPanel, "open the panel again"), PickValue(A, Item::Iso, 200), Press(Kind::WriteChosen, "write the fixing pick"),
            Press(Kind::Confirm, "confirm the fixing plan"), Press(Kind::ClosePanel, "close the panel"), Press(Kind::Reread, "reread")};
        s.wanted.begins = {"B 500f", "A 500f", "A 500f"};
        s.wanted.block = "mismatch";
        s.wanted.block_at = {{4, "mismatch"}, {7, "mismatch"}, {14, "none"}};
        s.wanted.confirmation_at = {3, 11};
        s.wanted.b_values = {{0x500f, 200}};
        s.wanted.a_values = {{0x500f, 200}};
        all.push_back(std::move(s));
    }
    return all;
}

// ---------------------------------------------------------------------------------------------------------------------
// The record, with the operation ids and the times put out.
// ---------------------------------------------------------------------------------------------------------------------
std::vector<std::string> MaskedJournal(const std::string& text) {
    static const std::regex op("op=([0-9a-f]{16})");
    static const std::regex when(" t=[^ ]+");
    std::vector<std::string> out;
    std::map<std::string, int> ids;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::smatch found;
        if (std::regex_search(line, found, op)) {
            const auto id = ids.emplace(found[1].str(), static_cast<int>(ids.size()) + 1).first->second;
            line = std::regex_replace(line, op, "op=#" + std::to_string(id));
        }
        line = std::regex_replace(line, when, " t=T");
        out.push_back(line);
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The development side without its window: the presses of HandleSettingsWriteCommand and the tick of SettingsWriteTimer, each written
// out with the shared call the window makes. Item 10 of the design (the window's source) holds the window to these calls.
// ---------------------------------------------------------------------------------------------------------------------
struct DevHost {
    World& world;
    D810SettingsPanelLiveHold hold;
    D810SettingsHostConditions host;
    std::wstring status; // the window's capture_status
    std::vector<std::string> log;
    std::unique_ptr<D810SettingsWriteScreen> screen;
    D810SettingsPanelLiveHold::Clock::time_point now{};

    explicit DevHost(World& w): world(w) {
        // Live is stopped and closed (nothing runs but the screen); no capture; nothing failed.
        host.shown = true;
        host.live_stoppable = false;
        host.live_stopped_and_closed = true;
        D810SettingsWriteScreen::Options options;
        options.log = [this](const std::string& line) { log.push_back(line); };
        options.now = [] { return std::string("2000-01-01T00:00:00Z"); };
        screen = std::make_unique<D810SettingsWriteScreen>(*world.controller, [this] { return std::make_unique<TapAccess>(world); }, options);
        UpdateHost();
        status = screen->StatusLine();
    }
    // CanReadSettings: nothing else holds the cameras, and no camera failed to close.
    void UpdateHost() { host.ready = !screen->Busy() && !host.close_failed; }

    void Tick() {
        if (screen->Poll()) {
            status = screen->StatusLine();
            if (screen->CloseFailed()) host.close_failed = true;
        }
        UpdateHost();
        const bool ready = host.ready;
        const auto pending = hold.PendingTick(*screen, host, now);
        if (pending.step == D810SettingsPanelLiveHold::PendingStep::GaveUp) {
            status = pending.text;
            log.push_back(pending.log);
        } else if (pending.step == D810SettingsPanelLiveHold::PendingStep::ReadNow) {
            screen->RequestPanelOpen(ready);
            status = screen->OfferText(ready);
        }
        hold.Settle(*screen);
    }
    void Settle() {
        for (int i = 0; i < 4000; ++i) {
            Tick();
            if (!screen->Busy()) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        Expect(false, "the screen's worker did not finish");
    }

    // The place of the entry that stands for `value` in the drop-down the screen shows; one past the end when no entry does.
    std::size_t EntryOf(D810Camera camera, D810ChoiceItem item, std::int64_t value) const {
        const auto entries = D810PanelEntriesOf(*screen, camera, item);
        for (std::size_t k = 0; k < entries.size(); ++k)
            if (entries[k].value && *entries[k].value == value) return k;
        return entries.size();
    }

    void PressAct(const Act& act, std::vector<std::string>& picks) {
        UpdateHost();
        auto& s = *screen;
        const bool ready = host.ready;
        switch (act.kind) {
        case Kind::OpenPanel: {
            const auto press = hold.PressOpen(s, host);
            if (press.action == D810SettingsPanelLiveHold::OpenAction::ReadNow) {
                s.RequestPanelOpen(ready);
                status = s.OfferText(ready);
            } else if (press.action == D810SettingsPanelLiveHold::OpenAction::Refused) status = press.text;
            // StopLive: the window sends the Live stop by its own button. Live does not run in this host, so it is never offered.
            break;
        }
        case Kind::ClosePanel: {
            const auto press = hold.PressClose(s, host);
            if (press.action == D810SettingsPanelLiveHold::CloseAction::RestartLive) status += press.text;
            else if (press.action == D810SettingsPanelLiveHold::CloseAction::LiveStays) status = press.text;
            break;
        }
        case Kind::Pick: {
            // The drop-down's entry is looked up from the value in the list the panel shows; the pick is made from that entry, as the window does.
            const auto entries = D810PanelEntriesOf(s, act.camera, act.item);
            const auto index = EntryOf(act.camera, act.item, act.value);
            const auto value = D810PanelEntryValue(entries, index);
            const bool accepted = value && s.PanelPick(act.camera, act.item, *value);
            picks.push_back(std::string("pick ") + Short(act.camera) + " " + D810WriteItemOf(D810ChoiceWriteItem(act.item)).name + " entry=" + std::to_string(index) +
                " of " + std::to_string(entries.size()) + " accepted=" + std::to_string(accepted));
            status = s.PanelSummaryText();
            break;
        }
        case Kind::PickSameAsA: {
            const bool accepted = s.PanelPickSameAsA(act.item);
            picks.push_back(std::string("same as A ") + D810WriteItemOf(D810ChoiceWriteItem(act.item)).name + " accepted=" + std::to_string(accepted));
            status = s.PanelSummaryText();
            break;
        }
        case Kind::CancelPicks: {
            const auto dropped = s.PanelCancelAll();
            status = D810PanelCancelText(dropped, s);
            break;
        }
        case Kind::WriteChosen:
            if (s.RequestChosen(ready)) status = s.OfferText(ready);
            else status = s.ChosenOfferText(ready);
            break;
        case Kind::Copy:
            s.RequestCopy(ready);
            status = s.OfferText(ready);
            break;
        case Kind::Confirm:
            if (s.ConfirmShownPlan(ready)) status = D810ConfirmStartedText(s, ready);
            else status = D810StatusOrOfferText(s, ready);
            break;
        case Kind::Discard:
            s.DiscardPlan();
            status = s.StatusLine();
            break;
        case Kind::Reread:
            if (s.PanelOpen() ? s.RequestPanelReread(ready) : s.RequestReread(ready)) status = s.OfferText(ready);
            break;
        case Kind::World:
            act.world(world);
            break;
        }
    }

    Said Capture(const std::string& frame) {
        UpdateHost();
        Said said;
        said.frame = frame;
        said.step = static_cast<int>(screen->Step());
        said.busy = screen->Busy();
        said.capture_held = !screen->Status().capture_allowed;
        const bool panel_stands = screen->PanelOpen() && screen->Panel() != nullptr;
        said.controls = ControlsText(D810SettingsControls(*screen, hold, host, true), panel_stands);
        said.offer = Utf8(screen->OfferText(host.ready));
        said.chosen_offer = Utf8(screen->ChosenOfferText(host.ready));
        said.notice = Utf8(status);
        // The pipe carries the line under the panel with the panel only.
        said.summary = panel_stands ? Utf8(screen->PanelSummaryText()) : std::string();
        said.plan = PlanText(*screen);
        if (panel_stands) {
            said.panel.push_back(Utf8(kD810PanelTitle));
            std::string heads;
            for (const auto* head : kD810PanelHeaders) heads += Utf8(head) + "|";
            said.panel.push_back(heads);
            for (const auto& row : screen->PanelRows()) {
                // A row that is only read is drawn by the preview with the words after the value (kD810PanelReadOnlySuffix), as the pipe sends it.
                const std::string read_only = Utf8(row.value[0] + kD810PanelReadOnlySuffix) + " / " + Utf8(row.value[1] + kD810PanelReadOnlySuffix);
                std::string text = Utf8(row.label) + " | ";
                text += (row.choosable ? std::string("pick") : read_only) + " | " + Utf8(row.difference) + " | " + Utf8(row.note[0]) + " / " + Utf8(row.note[1]);
                said.panel.push_back(text);
            }
            for (const auto camera : {D810Camera::A, D810Camera::B})
                for (const auto item : kD810ChoiceItems) {
                    const auto entries = EntryViewsOf(D810PanelEntriesOf(*screen, camera, item));
                    said.cells.push_back(std::string(Short(camera)) + " " + D810WriteItemOf(D810ChoiceWriteItem(item)).name + ": " + EntriesText(entries) +
                        " shown=" + std::to_string(D810PanelShownEntryOf(*screen, camera, item)));
                }
        }
        if (const auto* view = screen->View()) {
            said.view.push_back(view->confirmation ? "confirmation" : "result");
            said.view.push_back(Utf8(view->title));
            for (const auto& line : view->lines) said.view.push_back(Utf8(line));
        }
        return said;
    }
};

// The block, and whether capture is allowed, as a controller made now over the record (both sides write the same record; this is the only
// reading of it that the operator side has outside the pipe).
struct RecordState {
    std::string block;
    bool capture_allowed{};
};
RecordState RecordStateOf(World& world) {
    D810CameraOwnership other_owner;
    D810SettingsWriteController restarted(world.memory, other_owner);
    return {D810CaptureBlockToken(restarted.Block()), restarted.CaptureAllowed()};
}

// What was left in the world after a scene, as an Outcome (the part both sides read from the same world). The block at the end is set by
// each side (the development side from its own controller, the operator side from the record).
void TakeWorld(World& world, Outcome& out) {
    out.tape = world.tape;
    out.journal = MaskedJournal(world.memory.Read().text);
    {
        const auto restarted = RecordStateOf(world);
        out.block_after_restart = restarted.block;
        out.capture_held_after_restart = !restarted.capture_allowed;
    }
    FakeWriteBody* bodies[2] = {&world.a, &world.b};
    for (std::size_t i = 0; i < 2; ++i) {
        for (const auto& [code, prop] : bodies[i]->props) {
            out.final_values[i][code] = prop.current;
            out.advertised[i][code] = prop.values;
        }
        out.begins_by_code[i] = bodies[i]->begins_by_code;
        out.forbidden += bodies[i]->forbidden;
    }
    out.overlap = world.access.overlap;
}

Outcome RunDev(const Scenario& scenario) {
    Outcome out;
    out.origin = "dev";
    out.scenario = scenario.name;
    World world(scenario.journal_appends_ok);
    if (scenario.setup) scenario.setup(world);
    {
        DevHost dev(world);
        out.frames.push_back(dev.Capture("start"));
        for (std::size_t i = 0; i < scenario.acts.size(); ++i) {
            const auto& act = scenario.acts[i];
            const auto name = std::to_string(i) + " " + act.label;
            dev.PressAct(act, out.picks);
            out.frames.push_back(dev.Capture(name + " / pressed"));
            dev.Settle();
            out.frames.push_back(dev.Capture(name + " / settled"));
            out.block_trail.push_back(RecordStateOf(world).block);
            if (act.kind == Kind::Confirm) {
                if (dev.screen->View()) out.result_title = Utf8(dev.screen->View()->title);
                out.block_after_run = D810CaptureBlockToken(world.controller->Block());
            }
        }
        out.close_failed = dev.screen->CloseFailed();
        out.capture_held = !dev.screen->Status().capture_allowed;
        dev.screen->Wait();
    }
    TakeWorld(world, out);
    out.block = D810CaptureBlockToken(world.controller->Block());
    if (out.block_after_run.empty()) out.block_after_run = out.block;
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The operator side (#351, #416; design 5(a), 5(b), 5(c)): the real v3 dispatcher and session over the world of the scene, the script sent
// as the pipe's JSON, the Outcome read back in the same terms as RunDev:
//   Kind::OpenPanel -> openPanel      Kind::ClosePanel -> closePanel      Kind::Pick -> pick (the entry's place; seenPanelSerial)
//   Kind::PickSameAsA -> pickSameAsA  Kind::CancelPicks -> cancelPicks    Kind::WriteChosen -> planPicks
//   Kind::Copy -> copyAToB            Kind::Confirm -> confirmWrite (seenViewSerial)     Kind::Discard -> discardPlan (seenViewSerial)
//   Kind::Reread -> reread            Kind::World -> act.world(world) on the shared world
// After each press: the frame "<n> <label> / pressed" is taken at once (a cameraSettings query), the session is ticked until the screen is
// idle, then the frame "<n> <label> / settled" is taken. A frame is the answer's text in the fields of Said.
// ---------------------------------------------------------------------------------------------------------------------

// THE SLOT: the boundary of the settings write that the session is given, built over this scene's world: the world's record
// (world.Journal()), the world's access (MakeTapAccess(world), one for each worker), an end of life that outlasts the scene, and a parent that
// is alive. The product's factory (MakeWpdAgentSettingsWrite, src/phase0/wpd_agent_settings_write.cpp) has no such entrance: it opens the
// record in the real settings folder and finds the real cameras through the lease, and the class behind it is local to that translation unit.
// This ticket changes no product code, so the slot returns nothing and every test that needs it FAILS by name. What the next ticket has to give,
// as one function declared next to MakeWpdAgentSettingsWrite in wpd_agent_settings_write.hpp (forward declarations only), defined beside the
// factory (which then calls it), and linked here:
//     WpdAgentSettingsWriteBoundary MakeWpdAgentSettingsWriteOver(D810SettingsJournal& journal,
//         std::function<std::unique_ptr<D810SettingsCameraAccess>()> access, std::chrono::steady_clock::time_point expires,
//         std::function<bool()> parent_alive, std::function<void(std::string_view)> log);
// Linking that translation unit needs the hardware lease and the camera access of the Agent; the isolation lists that name who may link
// them belong to the ticket after this one (I2).
std::optional<WpdAgentSettingsWriteBoundary> MakeOperatorBoundary(World& world) {
    (void)world;
    return std::nullopt;
}

const std::vector<std::string> kHostAliases{"CAM-A", "CAM-B"};

// A folder of its own for the session's record store root (the seam of the record store tests); never the real folder.
class HostSandbox final {
public:
    HostSandbox() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = parent_ / ("a0-settings-agreement-" + std::to_string(stamp));
        if (!fs::create_directory(directory_)) throw std::runtime_error("the test folder of the operator side is not exclusive");
        records::test_seam::SetKnownFolderBase(directory_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }
    ~HostSandbox() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-settings-agreement-")) {
            std::error_code ignored;
            fs::remove_all(directory_, ignored);
        }
    }
    HostSandbox(const HostSandbox&) = delete;
    HostSandbox& operator=(const HostSandbox&) = delete;

private:
    fs::path parent_;
    fs::path directory_;
};

// Stage 2 of the Agent without cameras: two stopped Live sessions that may be started (so that the settings screen is shown and ready), or
// two that run (so that the session's own view of the capture can be read once the script is over). Nothing is sent to a camera by it.
class StoppedStage2 final {
public:
    explicit StoppedStage2(bool& live) : live_(live) {}
    std::vector<std::string> RegisteredAliases() { return kHostAliases; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}}; }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        WpdAgentV2StatePayload state;
        for (const auto& alias : kHostAliases) {
            WpdAgentCameraStatus camera;
            camera.alias = alias;
            camera.state = live_ ? WpdAgentCameraState::Live : WpdAgentCameraState::Stopped;
            state.cameras.push_back(camera);
            state.level.push_back({alias, "カメラ", WpdAgentV2LevelMark::None, "水準器"});
        }
        state.presses = {{WpdAgentV2Press::StartLive, !live_, !live_ ? "" : "ライブを開始できません"},
            {WpdAgentV2Press::StopLive, live_, live_ ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, live_, live_ ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.step_cameras = {{"CAM-B", "右の映像"}};
        return state;
    }
    bool Press(const WpdAgentV2Request&) { return false; }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string&) { return WpdAgentV2Rejection::LiveViewFrameUnavailable; }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() { return WpdAgentV2Rejection::CompositeFrameUnavailable; }
    void Tick() {}
    void RequestStop() {}
    void StopAndClose() {}

private:
    bool& live_;
};

// The wire's field of the second part of the status line. P2b (the ticket that splits the status line into `notice` and a field of its own)
// gives it a name; until it is taken in, the line is in `notice` alone and this returns nothing.
// P2b を取り込んだら名を合わせる: return settings.<the stop field> here (assumed name: stopNotice), and nothing else in this file changes.
std::string StopNoticeOf(const WpdAgentV3CameraSettings& settings) {
    (void)settings;
    return {};
}
// The dev side's one line, StatusLine(), as the operator app puts it back together from the pipe: the notice (StatusLineWithoutStop()), then a
// space and the stop part when there is one.
std::string NoticeOf(const WpdAgentV3CameraSettings& settings) {
    const auto stop = StopNoticeOf(settings);
    return stop.empty() ? settings.notice : settings.notice + " " + stop;
}

const WpdAgentV3CameraSettingsCell* CellOf(const WpdAgentV3CameraSettings& settings, D810Camera camera, D810ChoiceItem item) {
    if (!settings.panel) return nullptr;
    // The rows of the panel: the exposure mode, ISO auto, then the five that may be picked in the order of D810ChoiceItem.
    const auto row = 2U + static_cast<std::size_t>(item);
    if (row >= settings.panel->rows.size()) return nullptr;
    const auto& cameras = settings.panel->rows[row].cameras;
    const auto index = camera == D810Camera::A ? 0U : 1U;
    return index < cameras.size() ? &cameras[index] : nullptr;
}
// The entry that stands for `value`, looked up the way the preview's harness looks it up (a pick names the entry, not the value): the first entry
// that can be picked and whose label is the label of the value. One past the end when none is.
std::size_t EntryOfValue(const WpdAgentV3CameraSettings& settings, D810Camera camera, D810ChoiceItem item, std::int64_t value) {
    const auto* cell = CellOf(settings, camera, item);
    if (!cell) return 0;
    const auto label = D810ChoiceLabel(item, value);
    for (std::size_t k = 0; k < cell->entries.size(); ++k)
        if (cell->entries[k].pickable && cell->entries[k].label == label) return k;
    return cell->entries.size();
}

// What the operator sees in one cameraSettings answer, in the fields of Said and in the order the development side writes them.
Said FrameOf(const WpdAgentV3CameraSettings& settings, const std::string& frame) {
    using Control = WpdAgentV3CameraSettingsControl;
    Said said;
    said.frame = frame;
    said.step = static_cast<int>(settings.step);
    said.busy = settings.busy;
    said.capture_held = settings.capture_held;
    const auto& buttons = settings.controls;
    const auto button = [&](Control control) -> const WpdAgentV3CameraSettingsButton& { return buttons.at(static_cast<std::size_t>(control)); };
    const auto add = [&](const std::string& name, Control control) {
        said.controls.push_back(name + " " + BitsOf(button(control).state.shown, button(control).state.enabled));
    };
    add("copy", Control::CopyAToB);
    add("reread", Control::Reread);
    add("confirm", Control::ConfirmWrite);
    add("discard", Control::DiscardPlan);
    add("panel_open", Control::OpenPanel);
    add("panel_close", Control::ClosePanel);
    said.controls.push_back("panel_close_label " + button(Control::ClosePanel).label);
    add("panel_cancel", Control::CancelPicks);
    add("panel_write", Control::PlanPicks);
    said.controls.push_back("panel_write_label " + button(Control::PlanPicks).label);
    said.controls.push_back("label copy " + button(Control::CopyAToB).label);
    said.controls.push_back("label reread " + button(Control::Reread).label);
    said.controls.push_back("label confirm " + button(Control::ConfirmWrite).label);
    said.controls.push_back("label discard " + button(Control::DiscardPlan).label);
    said.controls.push_back("label panel_open " + button(Control::OpenPanel).label);
    said.controls.push_back("label panel_cancel " + button(Control::CancelPicks).label);
    said.offer = settings.offer;
    said.notice = NoticeOf(settings);
    if (settings.panel) {
        const auto& panel = *settings.panel;
        said.summary = panel.summary;
        for (std::size_t camera = 0; camera < 2; ++camera)
            for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item) {
                const auto* cell = CellOf(settings, camera == 0 ? D810Camera::A : D810Camera::B, kD810ChoiceItems[item]);
                said.controls.push_back(std::string("pick ") + (camera == 0 ? "A " : "B ") + ItemName(item) + " " +
                    (cell && cell->pick ? BitsOf(cell->pick->shown, cell->pick->enabled) : std::string("missing")));
            }
        for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item) {
            const auto row = 2U + item;
            const bool stands = row < panel.rows.size() && panel.rows[row].same_as_a.has_value();
            said.controls.push_back("same_as_a " + ItemName(item) + " " +
                (stands ? BitsOf(panel.rows[row].same_as_a->state.shown, panel.rows[row].same_as_a->state.enabled) : std::string("missing")));
        }
        said.panel.push_back(panel.title);
        std::string heads;
        for (const auto& head : panel.headers) heads += head + "|";
        said.panel.push_back(heads);
        for (const auto& row : panel.rows) {
            const auto& one = row.cameras.at(0);
            const auto& two = row.cameras.at(1);
            std::string text = row.label + " | ";
            text += (row.same_as_a ? std::string("pick") : one.value + " / " + two.value) + " | " + row.difference + " | " + one.note + " / " + two.note;
            said.panel.push_back(text);
        }
        for (const auto camera : {D810Camera::A, D810Camera::B})
            for (const auto item : kD810ChoiceItems) {
                const auto* cell = CellOf(settings, camera, item);
                std::vector<EntryView> entries;
                if (cell)
                    for (const auto& entry : cell->entries) entries.emplace_back(entry.label, entry.pickable);
                const auto shown = cell && cell->selected ? static_cast<int>(*cell->selected) : -1;
                said.cells.push_back(std::string(Short(camera)) + " " + D810WriteItemOf(D810ChoiceWriteItem(item)).name + ": " + EntriesText(entries) +
                    " shown=" + std::to_string(shown));
            }
    }
    if (settings.view) {
        said.view.push_back(settings.view->confirmation ? "confirmation" : "result");
        said.view.push_back(settings.view->title);
        for (const auto& line : settings.view->lines) said.view.push_back(line);
    }
    return said;
}

// The real v3 dispatcher and session over the boundary of the slot, in a record store root of its own.
class OperatorHost {
public:
    using Stage3 = WpdAgentStage3Boundaries<StoppedStage2>;
    using HostSession = WpdCameraAgentV3Session<StoppedStage2>;
    using HostDispatcher = WpdCameraAgentV3Dispatcher<HostSession>;
    struct Reply {
        bool success{};
        // The name of the refusal's code (a press code, or the code of a request that was refused as a whole); empty when taken.
        std::string code;
    };

    explicit OperatorHost(WpdAgentSettingsWriteBoundary boundary) : boundary_(boundary) {
        sandbox_ = std::make_unique<HostSandbox>();
        Stage3 stage3{records::TrustedRecordRoot::ForKnownFolder(), [] { return std::string(64, 'a'); }};
        // The record of an earlier write is the screen's own (its boundary says it holds capture); the shared reader of the real settings folder is
        // never asked.
        stage3.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        stage3.settings_write = std::move(boundary);
        session_ = std::make_unique<HostSession>(std::move(stage3), live_);
        dispatcher_ = std::make_unique<HostDispatcher>(*session_, 1, [] { return true; });
    }
    ~OperatorHost() { (void)Shutdown(); }
    OperatorHost(const OperatorHost&) = delete;
    OperatorHost& operator=(const OperatorHost&) = delete;

    WpdAgentV3CameraSettings Query() {
        WpdAgentV3Request request;
        request.request_id = "agreement-query";
        request.operation = WpdAgentV3Operation::CameraSettings;
        const auto parsed = ParseWpdAgentV3Response(dispatcher_->Handle(BuildWpdAgentV3Request(request)),
            WpdAgentV3ResponseExpectation::ForCameraSettings(request.request_id, kHostAliases));
        if (!parsed.ok || !parsed.response.success) throw std::runtime_error("the cameraSettings answer is not a valid success");
        return std::get<WpdAgentV3CameraSettings>(parsed.response.payload);
    }
    // A CameraSettings press: `request` carries the action and its fields; the rest of the envelope is filled here.
    Reply Press(WpdAgentV3Request request) {
        request.request_id = "agreement-press";
        request.operation = WpdAgentV3Operation::Press;
        request.press = WpdAgentV3Press::CameraSettings;
        request.press_id = NextPressId();
        return Send(request);
    }
    // A request as it was built, whatever it is (the press id is not touched).
    Reply Send(const WpdAgentV3Request& request) {
        const auto parsed = ParseWpdAgentV3Response(dispatcher_->Handle(BuildWpdAgentV3Request(request)),
            WpdAgentV3ResponseExpectation::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
        if (!parsed.ok) throw std::runtime_error("the press answer is not valid");
        Reply reply;
        reply.success = parsed.response.success;
        if (!reply.success) {
            if (const auto* refusal = std::get_if<WpdAgentV3RefusalPayload>(&parsed.response.payload)) reply.code = std::string(WpdAgentV3PressCodeName(refusal->code));
            else reply.code = parsed.response.result_code;
        }
        return reply;
    }
    void Tick() { dispatcher_->Tick(); }
    // Ticks until the screen's worker is done (the development side's Settle).
    void Settle() {
        for (int i = 0; i < 4000; ++i) {
            dispatcher_->Tick();
            if (!Query().busy) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        Expect(false, "the screen's worker did not finish (operator side)");
    }
    bool CloseFailed() const { return boundary_.close_failed(); }

    // The session's own view of the capture, once Live runs again: the code its capture press is refused with, or "allowed".
    std::string CaptureRefusal() {
        AcknowledgeHolds();
        live_ = true;
        const auto state = StateOf();
        live_ = false;
        const auto& code = state.capture.allowed.code;
        return code ? std::string(WpdAgentV3PressCodeName(*code)) : std::string("allowed");
    }
    bool Shutdown() {
        if (shut_ || !dispatcher_) return true;
        shut_ = true;
        return dispatcher_->Shutdown();
    }

    static std::string HoldCodeName() { return std::string(WpdAgentV3PressCodeName(WpdAgentV3PressCode::SettingsWriteHold)); }
    static std::string SerialChangedName() { return std::string(WpdAgentV3PressCodeName(WpdAgentV3PressCode::SeenSerialChanged)); }

private:
    std::string NextPressId() {
        const auto id = std::to_string(++sequence_);
        return std::string(32 - id.size(), '0') + id;
    }
    WpdAgentV3StatePayload StateOf() {
        WpdAgentV3Request request;
        request.request_id = "agreement-state";
        request.operation = WpdAgentV3Operation::State;
        const auto parsed = ParseWpdAgentV3Response(dispatcher_->Handle(BuildWpdAgentV3Request(request)),
            WpdAgentV3ResponseExpectation::ForState(request.request_id, kHostAliases));
        if (!parsed.ok || !parsed.response.success) throw std::runtime_error("the state answer is not a valid success");
        return std::get<WpdAgentV3StatePayload>(parsed.response.payload);
    }
    // The root of the record store is new in this folder: its hold is released once, as the operator does, before the capture is asked about.
    void AcknowledgeHolds() {
        if (acknowledged_) return;
        const auto state = StateOf();
        if (!state.holds.empty()) {
            WpdAgentV3Request request;
            request.request_id = "agreement-hold";
            request.operation = WpdAgentV3Operation::Press;
            request.press = WpdAgentV3Press::ReleaseCameraHold;
            request.press_id = NextPressId();
            request.seen_hold_serial = state.holds.front().hold_serial;
            (void)Send(request);
        }
        acknowledged_ = true;
    }

    WpdAgentSettingsWriteBoundary boundary_;
    std::unique_ptr<HostSandbox> sandbox_;
    bool live_{};
    std::unique_ptr<HostSession> session_;
    std::unique_ptr<HostDispatcher> dispatcher_;
    unsigned sequence_{};
    bool acknowledged_{};
    bool shut_{};
};

// The press of an act as a request: the entry and the serials come from the answer the operator saw last (the panel and the confirmation it
// was shown), never from the world.
WpdAgentV3Request RequestFor(const Act& act, const WpdAgentV3CameraSettings& seen) {
    using Action = WpdAgentV3CameraSettingsAction;
    WpdAgentV3Request request;
    request.seen_panel_serial = seen.panel ? seen.panel->serial : 1U;
    request.seen_view_serial = seen.view ? seen.view->serial : 1U;
    request.settings_item = static_cast<WpdAgentV3CameraSettingsItem>(act.item);
    switch (act.kind) {
    case Kind::OpenPanel: request.settings_action = Action::OpenPanel; break;
    case Kind::ClosePanel: request.settings_action = Action::ClosePanel; break;
    case Kind::Pick:
        request.settings_action = Action::Pick;
        request.camera_alias = D810CameraAlias(act.camera);
        request.settings_entry = static_cast<std::uint32_t>(std::min<std::size_t>(EntryOfValue(seen, act.camera, act.item, act.value), kWpdAgentV3CameraSettingsMaxEntry));
        break;
    case Kind::PickSameAsA: request.settings_action = Action::PickSameAsA; break;
    case Kind::CancelPicks: request.settings_action = Action::CancelPicks; break;
    case Kind::WriteChosen: request.settings_action = Action::PlanPicks; break;
    case Kind::Copy: request.settings_action = Action::CopyAToB; break;
    case Kind::Confirm: request.settings_action = Action::ConfirmWrite; break;
    case Kind::Discard: request.settings_action = Action::DiscardPlan; break;
    case Kind::Reread: request.settings_action = Action::Reread; break;
    case Kind::World: break;
    }
    return request;
}

// The line a pick leaves in Outcome::picks, in the development side's words. The operator side cannot see whether the screen took the pick; it
// reads it from what the pipe shows (the press was taken, the entry stands for a value, and the control of that drop-down could be pressed).
std::string PickLine(const Act& act, const WpdAgentV3CameraSettings& seen, const WpdAgentV3Request& request, bool taken) {
    if (act.kind == Kind::Pick) {
        const auto* cell = CellOf(seen, act.camera, act.item);
        const std::size_t listed = cell ? cell->entries.size() : 0U;
        const bool accepted = taken && cell && request.settings_entry < listed && cell->entries[request.settings_entry].pickable && cell->pick &&
            cell->pick->shown && cell->pick->enabled;
        return std::string("pick ") + Short(act.camera) + " " + D810WriteItemOf(D810ChoiceWriteItem(act.item)).name + " entry=" + std::to_string(request.settings_entry) +
            " of " + std::to_string(listed) + " accepted=" + std::to_string(accepted);
    }
    const auto row = 2U + static_cast<std::size_t>(act.item);
    const bool stands = seen.panel && row < seen.panel->rows.size() && seen.panel->rows[row].same_as_a.has_value();
    const bool accepted = taken && stands && seen.panel->rows[row].same_as_a->state.shown && seen.panel->rows[row].same_as_a->state.enabled;
    return std::string("same as A ") + D810WriteItemOf(D810ChoiceWriteItem(act.item)).name + " accepted=" + std::to_string(accepted);
}

std::optional<Outcome> RunOperator(const Scenario& scenario) {
    World world(scenario.journal_appends_ok);
    if (scenario.setup) scenario.setup(world);
    auto boundary = MakeOperatorBoundary(world);
    if (!boundary) return std::nullopt;
    Outcome out;
    out.origin = "operator";
    out.scenario = scenario.name;
    {
        OperatorHost host(std::move(*boundary));
        out.frames.push_back(FrameOf(host.Query(), "start"));
        for (std::size_t i = 0; i < scenario.acts.size(); ++i) {
            const auto& act = scenario.acts[i];
            const auto name = std::to_string(i) + " " + act.label;
            if (act.kind == Kind::World) {
                act.world(world);
            } else {
                const auto seen = host.Query();
                const auto request = RequestFor(act, seen);
                const auto reply = host.Press(request);
                if (act.kind == Kind::Pick || act.kind == Kind::PickSameAsA) out.picks.push_back(PickLine(act, seen, request, reply.success));
            }
            out.frames.push_back(FrameOf(host.Query(), name + " / pressed"));
            host.Settle();
            const auto settled = host.Query();
            out.frames.push_back(FrameOf(settled, name + " / settled"));
            out.block_trail.push_back(RecordStateOf(world).block);
            if (act.kind == Kind::Confirm) {
                if (settled.view) out.result_title = settled.view->title;
                out.block_after_run = out.block_trail.back();
            }
        }
        out.capture_held = host.Query().capture_held;
        out.capture_refusal = host.CaptureRefusal();
        out.close_failed = host.CloseFailed();
        (void)host.Shutdown();
    }
    TakeWorld(world, out);
    out.block = RecordStateOf(world).block;
    if (out.block_after_run.empty()) out.block_after_run = out.block;
    // The Agent is made again over the same record: the block is still held, and the session still refuses the capture for it.
    auto again = MakeOperatorBoundary(world);
    if (!again) return std::nullopt;
    {
        OperatorHost rebuilt(std::move(*again));
        out.capture_held_after_restart = rebuilt.Query().capture_held;
        out.capture_refusal_after_restart = rebuilt.CaptureRefusal();
        (void)rebuilt.Shutdown();
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The comparison: the first difference between two sides, as text (empty when they agree).
// ---------------------------------------------------------------------------------------------------------------------
std::string DiffLines(const std::string& where, const std::vector<std::string>& l, const std::vector<std::string>& r) {
    if (l == r) return {};
    for (std::size_t k = 0; k < std::max(l.size(), r.size()); ++k) {
        const std::string x = k < l.size() ? l[k] : std::string("(none)");
        const std::string y = k < r.size() ? r[k] : std::string("(none)");
        if (x != y) return where + " line " + std::to_string(k) + ": [" + x + "] vs [" + y + "]";
    }
    return where;
}
std::string DiffText(const std::string& where, const std::string& l, const std::string& r) { return l == r ? std::string() : where + ": [" + l + "] vs [" + r + "]"; }
std::string FirstDifference(const Outcome& a, const Outcome& b) {
    if (a.frames.size() != b.frames.size()) return "the number of frames: " + std::to_string(a.frames.size()) + " vs " + std::to_string(b.frames.size());
    for (std::size_t i = 0; i < a.frames.size(); ++i) {
        const auto& x = a.frames[i];
        const auto& y = b.frames[i];
        const std::string where = "frame " + std::to_string(i) + " (" + x.frame + ")";
        // The pipe carries neither the plan nor the line of the "N 件を書き込む…" control (Said::plan, Said::chosen_offer): what the plan is shows in the
        // confirmation (`view`), in the tape and in the record, which are compared.
        for (const auto& found : {DiffText(where + " name", x.frame, y.frame), DiffText(where + " step", std::to_string(x.step), std::to_string(y.step)),
                 DiffText(where + " busy", std::to_string(x.busy), std::to_string(y.busy)), DiffText(where + " capture held", std::to_string(x.capture_held), std::to_string(y.capture_held)),
                 DiffLines(where + " controls", x.controls, y.controls), DiffText(where + " offer", x.offer, y.offer),
                 DiffText(where + " notice", x.notice, y.notice), DiffText(where + " summary", x.summary, y.summary),
                 DiffLines(where + " panel", x.panel, y.panel), DiffLines(where + " drop-downs", x.cells, y.cells), DiffLines(where + " view", x.view, y.view)})
            if (!found.empty()) return found;
    }
    for (const auto& found : {DiffLines("picks", a.picks, b.picks), DiffText("result title", a.result_title, b.result_title), DiffLines("tape", a.tape, b.tape),
             DiffLines("record", a.journal, b.journal), DiffText("block after the run", a.block_after_run, b.block_after_run), DiffText("block", a.block, b.block), DiffText("block after a restart", a.block_after_restart, b.block_after_restart),
             DiffLines("block after each press", a.block_trail, b.block_trail), DiffText("capture held at the end", std::to_string(a.capture_held), std::to_string(b.capture_held)),
             DiffText("capture held after a restart", std::to_string(a.capture_held_after_restart), std::to_string(b.capture_held_after_restart)),
             DiffText("close failed", std::to_string(a.close_failed), std::to_string(b.close_failed))})
        if (!found.empty()) return found;
    if (a.final_values != b.final_values) return "what the bodies were left with";
    if (a.begins_by_code != b.begins_by_code) return "the write begins per code";
    if (a.forbidden != b.forbidden || a.overlap != b.overlap) return "forbidden requests or overlapping opens";
    return {};
}

// ---------------------------------------------------------------------------------------------------------------------
// Tests that need no operator side
// ---------------------------------------------------------------------------------------------------------------------
std::vector<std::string> BeginsOf(const Outcome& out) {
    std::vector<std::string> begins;
    for (const auto& entry : out.tape)
        if (entry.size() >= 12 && entry.compare(2, 5, "1016(") == 0) begins.push_back(entry.substr(0, 1) + " " + entry.substr(7, 4));
    return begins;
}
// The code of each pickable item on the bodies (the synthetic bodies of Body() hold these).
std::uint16_t CodeOf(D810ChoiceItem item) {
    switch (item) {
    case D810ChoiceItem::Iso: return 0x500f;
    case D810ChoiceItem::ShutterSpeed: return 0x500d;
    case D810ChoiceItem::Aperture: return 0x5007;
    case D810ChoiceItem::WhiteBalance: return 0x5005;
    case D810ChoiceItem::Metering: return 0x500b;
    }
    return 0;
}
const std::set<std::string> kTableCodes{"500f", "500d", "5007", "5005", "500b"};

const std::vector<Outcome>& DevOutcomes() {
    static const std::vector<Outcome> outcomes = [] {
        std::vector<Outcome> all;
        for (const auto& scenario : Scenarios()) all.push_back(RunDev(scenario));
        return all;
    }();
    return outcomes;
}

const std::vector<Outcome>& FollowUpOutcomes() {
    static const std::vector<Outcome> outcomes = [] {
        std::vector<Outcome> all;
        for (const auto& scenario : FollowUps()) all.push_back(RunDev(scenario));
        return all;
    }();
    return outcomes;
}

// Design 5(b) on the development side, past the ten: the block after the presses the scenes name (released by the planned values, kept by an
// item that cannot be read), the confirmation that a fixing plan is offered while a mismatch holds, and what the bodies were left with.
// The expectations are in FollowUps(), written from the rules of the controller.
void DevFollowUps() {
    const auto scenarios = FollowUps();
    const auto& outcomes = FollowUpOutcomes();
    Expect(scenarios.size() == outcomes.size() && scenarios.size() == 2, "follow-ups: the catalog has its two scenes");
    for (std::size_t i = 0; i < scenarios.size() && i < outcomes.size(); ++i) {
        const auto& want = scenarios[i].wanted;
        const auto& out = outcomes[i];
        const auto name = scenarios[i].name;
        Expect(BeginsOf(out) == want.begins, name + ": the writes that reached the bodies, in order");
        if (want.block) Expect(out.block_after_run == *want.block, name + ": the capture block after the run is " + *want.block + " (is " + out.block_after_run + ")");
        for (const auto& [act, block] : want.block_at) {
            const bool there = act < out.block_trail.size();
            Expect(there && out.block_trail[act] == block, name + ": the capture block after press " + std::to_string(act) + " is " + block + " (is " + (there ? out.block_trail[act] : std::string("not taken")) + ")");
        }
        for (const auto act : want.confirmation_at) {
            // The frames: the start, then the pressed and the settled frame of each press.
            const auto frame = 2U + 2U * act;
            const bool there = frame < out.frames.size();
            Expect(there && !out.frames[frame].view.empty() && out.frames[frame].view.front() == "confirmation", name + ": a confirmation stands after press " + std::to_string(act));
        }
        Expect(out.block_after_restart == out.block, name + ": a controller made again over the same record holds the same block");
        Expect(out.capture_held == (out.block != "none") && out.capture_held_after_restart == out.capture_held, name + ": the screen holds the capture exactly while a block is held, also after a restart");
        for (const auto& [code, value] : want.a_values) Expect(out.final_values[0].count(code) && out.final_values[0].at(code) == value, name + ": CAM-A holds the expected value of " + Hex4(code));
        for (const auto& [code, value] : want.b_values) Expect(out.final_values[1].count(code) && out.final_values[1].at(code) == value, name + ": CAM-B holds the expected value of " + Hex4(code));
        Expect(out.forbidden == 0 && !out.overlap, name + ": no forbidden request reached a body and no two cameras were open at once");
    }
}

// Design 5(b), the scenes, and 5(a) item 7 (the copy): what the development side does and says. The expectations are in Scenarios(),
// written from the rules of the write.
void DevScenes() {
    const auto scenarios = Scenarios();
    const auto& outcomes = DevOutcomes();
    Expect(scenarios.size() == outcomes.size() && scenarios.size() == 10, "the catalog has its ten scenes");
    for (std::size_t i = 0; i < scenarios.size() && i < outcomes.size(); ++i) {
        const auto& want = scenarios[i].wanted;
        const auto& out = outcomes[i];
        const auto name = scenarios[i].name;
        Expect(BeginsOf(out) == want.begins, name + ": the writes that reached the bodies, in order (B first, CAM-A last, one per item, none after a failure)");
        if (want.block) Expect(out.block_after_run == *want.block, name + ": the capture block after the run is " + *want.block + " (is " + out.block_after_run + ")");
        Expect(out.block_after_restart == out.block, name + ": a controller made again over the same record holds the same block");
        if (!want.title_has.empty()) Expect(Has(out.result_title, want.title_has), name + ": the result's title says " + want.title_has + " (is: " + out.result_title + ")");
        if (!want.title_lacks.empty()) Expect(!Has(out.result_title, want.title_lacks), name + ": the result's title does not say " + want.title_lacks + " (is: " + out.result_title + ")");
        for (const auto& [code, value] : want.a_values) Expect(out.final_values[0].count(code) && out.final_values[0].at(code) == value, name + ": CAM-A holds the expected value of " + Hex4(code));
        for (const auto& [code, value] : want.b_values) Expect(out.final_values[1].count(code) && out.final_values[1].at(code) == value, name + ": CAM-B holds the expected value of " + Hex4(code));
    }
}

// The rules of the write, as checks of what reached the bodies and of the record, over every scene.
void DevRules() {
    const auto& outcomes = DevOutcomes();
    for (const auto& out : outcomes) {
        const auto name = out.scenario;
        const auto begins = BeginsOf(out);
        // Each item once, never again: no code is begun twice on a camera (no resend, no write back).
        for (std::size_t i = 0; i < 2; ++i)
            for (const auto& [code, n] : out.begins_by_code[i]) Expect(n <= 1, name + ": code " + Hex4(code) + " was begun at most once");
        // B first, A last.
        bool seen_a = false, b_after_a = false;
        for (const auto& begin : begins) {
            if (begin[0] == 'A') seen_a = true;
            else if (seen_a) b_after_a = true;
        }
        Expect(!b_after_a, name + ": no CAM-B write after a CAM-A write");
        // Only the five items of the table, and nothing else was begun: not the exposure mode, not ISO auto, not the exposure compensation.
        for (const auto& begin : begins) Expect(kTableCodes.count(begin.substr(2, 4)) == 1, name + ": a write begin is of one of the five table codes (" + begin + ")");
        for (const int other : {0x500e, 0xd054, 0x5010, 0xd200, 0xd14e})
            for (std::size_t i = 0; i < 2; ++i)
                Expect(out.begins_by_code[i].count(static_cast<std::uint16_t>(other)) == 0, name + ": the code " + Hex4(static_cast<unsigned>(other)) + " was never begun");
        Expect(out.forbidden == 0 && !out.overlap, name + ": no forbidden request reached a body and no two cameras were open at once");
        // Only values the camera advertised: what a body holds for a code that was written is among the values it advertised.
        for (std::size_t i = 0; i < 2; ++i)
            for (const auto& [code, n] : out.begins_by_code[i]) {
                if (n == 0) continue;
                const auto& list = out.advertised[i].at(code);
                Expect(std::find(list.begin(), list.end(), out.final_values[i].at(code)) != list.end(), name + ": the value left at " + Hex4(code) + " is one the body advertised");
            }
        // The opens and closes are paired and one at a time.
        std::vector<std::string> open;
        bool paired = true;
        for (const auto& entry : out.tape) {
            if (entry.rfind("open ", 0) == 0) {
                paired = paired && open.empty();
                open.push_back(entry.substr(5));
            } else if (entry.rfind("close ", 0) == 0) {
                paired = paired && open.size() == 1 && open.back() == entry.substr(6);
                open.clear();
            }
        }
        Expect(paired && open.empty(), name + ": every camera that was opened was closed, one at a time");
        // The record has no identifier of a camera.
        for (const auto& line : out.journal) Expect(!Has(line, "usb#") && !Has(line, "vid_") && !Has(line, "ctx-"), name + ": the record holds no identifier");
        // The picks named entries by place (design: never values).
        for (const auto& pick : out.picks) Expect(Has(pick, "entry="), name + ": a pick names an entry");
    }
    // The failure scenes stop at the failing item, to both cameras: nothing after it, however much was planned.
    for (const auto& out : outcomes)
        if (out.scenario == "readback_differs" || out.scenario == "readback_unreadable" || out.scenario == "transfer_fails_after_send") {
            Expect(BeginsOf(out) == std::vector<std::string>{"B 500f"}, out.scenario + ": after the first item failed, nothing more was sent to either camera");
        }
}

// The picked values of a scene reach the plan as the scene's script says: the plan of "match" lists CAM-B's two items first and CAM-A's last,
// with the value read before and the value picked.
void DevPlan() {
    const auto& outcomes = DevOutcomes();
    for (const auto& out : outcomes) {
        if (out.scenario != "match") continue;
        std::vector<std::string> plan;
        for (const auto& frame : out.frames)
            if (!frame.plan.empty()) {
                plan = frame.plan;
                break;
            }
        Expect(!plan.empty() && plan[0] == "source=chosen", "plan: the plan of the picks is a plan of picked values");
        std::vector<std::string> steps;
        for (const auto& line : plan)
            if (line.rfind("step ", 0) == 0) steps.push_back(line);
        Expect(steps == std::vector<std::string>{"step CAM-B iso code=500f before=100 value=200", "step CAM-B aperture code=5007 before=560 value=1100",
                       "step CAM-A metering code=500b before=2 value=4"},
            "plan: CAM-B's items first, CAM-A's last, each with the value read and the value picked");
        Expect(std::any_of(plan.begin(), plan.end(), [](const auto& line) { return line.rfind("observed ", 0) == 0; }), "plan: what was observed is part of the plan");
    }
    for (const auto& out : outcomes)
        if (out.scenario == "copy_a_to_b") {
            std::vector<std::string> plan;
            for (const auto& frame : out.frames)
                if (!frame.plan.empty()) {
                    plan = frame.plan;
                    break;
                }
            Expect(!plan.empty() && plan[0] == "source=copy", "plan: the copy is a plan of the copy kind");
            std::size_t steps = 0;
            bool all_b = true;
            for (const auto& line : plan)
                if (line.rfind("step ", 0) == 0) {
                    ++steps;
                    all_b = all_b && line.rfind("step CAM-B ", 0) == 0;
                }
            Expect(steps == 5 && all_b, "plan: a copy writes the five items, all of them to CAM-B");
        }
}

// Item 8 on the development side: every sentence of every frame fits the 512 bytes of a pipe sentence and the rules of a sentence that may name a camera.
void DevSentences() {
    std::size_t longest = 0, counted = 0;
    const auto sentence = [&](const std::string& text, const std::string& where) {
        ++counted;
        longest = std::max(longest, text.size());
        Expect(text.size() <= kWpdAgentMaxTextBytes, where + ": at most " + std::to_string(kWpdAgentMaxTextBytes) + " bytes (is " + std::to_string(text.size()) + ")");
        Expect(IsWpdAgentV3Text(text, true), where + ": follows the rules of a pipe sentence");
    };
    for (const auto& out : DevOutcomes())
        for (const auto& frame : out.frames) {
            const auto where = out.scenario + " / " + frame.frame;
            sentence(frame.offer, where + " offer");
            sentence(frame.chosen_offer, where + " chosen offer");
            sentence(frame.notice, where + " notice");
            sentence(frame.summary, where + " summary");
            for (const auto& line : frame.view) sentence(line, where + " view");
        }
    Expect(counted > 500, "sentences: more than five hundred sentences were looked at (" + std::to_string(counted) + ")");
}

// Item 6 on the development side: the entries of a drop-down and the value behind entry k. A pick names an entry; the value is taken back from the
// list of the side itself; an entry that stands for no value, and a place outside the list, pick nothing.
void DevEntries() {
    World world;
    DevHost dev(world);
    std::vector<std::string> picks;
    dev.PressAct(Press(Kind::OpenPanel, "open"), picks);
    dev.Settle();
    auto& screen = *dev.screen;
    Expect(screen.PanelOpen() && screen.PanelEditable(), "entries: the panel is open and can be picked");
    for (const auto camera : {D810Camera::A, D810Camera::B})
        for (const auto item : kD810ChoiceItems) {
            const auto entries = D810PanelEntriesOf(screen, camera, item);
            const std::string cell = std::string(Short(camera)) + " " + D810WriteItemOf(D810ChoiceWriteItem(item)).name;
            Expect(!entries.empty(), cell + ": the drop-down has entries");
            // Every entry that stands for a value stands for a value the camera advertised (written out in Body(), not read from the cell).
            const auto& advertised = (camera == D810Camera::A ? world.a : world.b).props.at(CodeOf(item)).values;
            std::size_t listed = 0;
            for (const auto& entry : entries)
                if (entry.value) {
                    ++listed;
                    Expect(std::find(advertised.begin(), advertised.end(), *entry.value) != advertised.end(), cell + ": an entry stands for a value the camera advertised");
                }
            Expect(listed >= 3, cell + ": at least three values can be picked");
            std::size_t accepted_here = 0;
            for (std::size_t k = 0; k < entries.size() + 2; ++k) {
                const bool accepted = D810PanelPickEntry(screen, camera, item, k);
                if (k >= entries.size() || !entries[k].value) Expect(!accepted, cell + ": entry " + std::to_string(k) + " stands for no value and picks nothing");
                if (accepted && k < entries.size()) {
                    ++accepted_here;
                    Expect(screen.PanelShownValue(camera, item) == entries[k].value, cell + ": entry " + std::to_string(k) + " picks the value behind it");
                    Expect(D810PanelShownEntryOf(screen, camera, item) >= 0, cell + ": a drop-down that shows a pick shows an entry");
                }
                screen.PanelCancelAll();
            }
            Expect(accepted_here >= 1, cell + ": at least one entry can be picked");
        }
    Expect(screen.PanelDirty() == 0, "entries: nothing is left picked");
    Expect(world.a.write_begins + world.b.write_begins == 0, "entries: picking sent nothing");
}

// Item 9: the control that shows the comparison can see a change. One advertised value of CAM-B's ISO is changed in the fake body (200 becomes 800): the
// drop-down's entries change, a pick of 800 is taken where it was refused, the plan has a step with 800 in it, and the comparison of two outcomes
// names the difference.
void DevOversightControl() {
    Scenario pick_800;
    pick_800.name = "control";
    pick_800.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(D810Camera::B, D810ChoiceItem::Iso, 800), Press(Kind::WriteChosen, "write the picks")};
    const auto before = RunDev(pick_800);
    Scenario changed = pick_800;
    changed.setup = [](World& w) {
        auto& values = w.b.props[0x500f].values;
        std::replace(values.begin(), values.end(), static_cast<std::int64_t>(200), static_cast<std::int64_t>(800));
    };
    const auto after = RunDev(changed);
    Expect(!FirstDifference(before, after).empty(), "control: the comparison names a difference when one advertised value is changed");
    const auto cell_of = [](const Outcome& out) {
        for (const auto& frame : out.frames)
            for (const auto& cell : frame.cells)
                if (cell.rfind("B iso:", 0) == 0) return cell;
        return std::string();
    };
    Expect(!cell_of(before).empty() && cell_of(before) != cell_of(after), "control: the entries of the drop-down change with the advertised values");
    Expect(before.picks.size() == 1 && Has(before.picks[0], "accepted=0"), "control: a value that is not advertised is refused");
    Expect(after.picks.size() == 1 && Has(after.picks[0], "accepted=1"), "control: the changed value is taken");
    const auto plan_of = [](const Outcome& out) {
        for (const auto& frame : out.frames)
            if (!frame.plan.empty()) return frame.plan;
        return std::vector<std::string>{};
    };
    Expect(plan_of(before).empty() && !plan_of(after).empty() && plan_of(after).size() > 1 && Has(plan_of(after)[1], "value=800"), "control: the plan follows the advertised values");
    // The same scene twice gives no difference: the comparison is not noisy.
    Expect(FirstDifference(RunDev(pick_800), RunDev(pick_800)).empty(), "control: the same scene run twice agrees with itself");
}

// Item 10: the window's source. The window calls the shared functions and has no judgement of its own. The comparison of presses and ticks above is
// of the assembly in this file; this reads the window so that the assembly stays the window's.
std::string ReadFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}
std::string Region(const std::string& flat, const std::string& head, const std::string& end) {
    const auto at = flat.find(head);
    if (at == std::string::npos || flat.find(head, at + 1) != std::string::npos) return {};
    const auto stop = flat.find(end, at);
    return stop == std::string::npos ? std::string{} : flat.substr(at, stop - at);
}
void DevWindowSource(const fs::path& root) {
    const auto path = root / "src" / "phase0" / "experimental" / "wpd_settings_write_ui.hpp";
    const auto text = ReadFile(path);
    Expect(!text.empty(), "window source: the preview's settings write window is found");
    if (text.empty()) return;
    const auto flat = WithoutSpaces(text);
    // The shared state and decisions are held by the window, each once.
    Expect(Count(flat, "D810SettingsPanelLiveHoldsettings_panel_live;") == 1, "window source: the panel's Live hold is the shared one");
    Expect(Count(flat, "D810SettingsCloseWaitsettings_write_close_wait;") == 1, "window source: the close wait is the shared one");
    Expect(Count(flat, "settings_write_close_wait.Hold(SettingsWriteBusy(),Clock::now())") == 1, "window source: the close wait is asked once, with the clock");
    Expect(Count(flat, "D810SettingsHostConditionshost;") == 1, "window source: the host's conditions are the shared structure, made in one place");
    // The 23 controls, the entries of a drop-down and the entry it shows come from the shared functions.
    Expect(Count(flat, "D810SettingsControls(screen,settings_panel_live,host,SettingsWriteConfirmPressable(GetParent(settings_confirm_button)),settings_panel_cell_broken)") == 1,
        "window source: the controls are the shared function's");
    Expect(Count(flat, "D810PanelCellEntries(cell)") == 1, "window source: the entries of a drop-down are the shared function's");
    Expect(Count(flat, "D810PanelShownEntry(listed,shown)") == 1, "window source: the entry a drop-down shows is the shared function's");
    // What a press does and says.
    Expect(Count(flat, "settings_panel_live.PressOpen(screen,host)") == 1 && Count(flat, "settings_panel_live.PressClose(screen,host)") == 1, "window source: open and close are the Live hold's presses");
    Expect(Count(flat, "settings_panel_live.PendingTick(screen,host,Clock::now())") == 1 && Count(flat, "settings_panel_live.Settle(screen)") == 1, "window source: the tick is the Live hold's");
    Expect(Count(flat, "settings_panel_live.LiveStopTaken(Clock::now())") == 1, "window source: the clock is read for the Live stop once");
    Expect(Count(flat, "D810PanelCancelText(dropped,screen)") == 1, "window source: the cancel line is the shared one");
    Expect(Count(flat, "D810ConfirmStartedText(screen,ready)") == 1 && Count(flat, "D810StatusOrOfferText(screen,ready)") == 2, "window source: the confirm lines are the shared ones");
    Expect(Count(flat, "D810PanelPickLog(") == 1 && Count(flat, "D810PanelSameAsALog(") == 1, "window source: the pick log lines are the shared ones");
    Expect(Count(flat, "D810SettingsPanelLiveHold::kLiveStopNotice") == 1 && Count(flat, "kLiveStopNotice=") == 0, "window source: the notice of the Live stop is not defined here");
    // The handler and the timer decide nothing themselves: no question of what is offered, and the only sentence of their own is the one
    // about the window that is too small (the operator app has no such sentence).
    const auto handler = Region(flat, "boolHandleSettingsWriteCommand(intid,WORDcode,HWNDcontrol){", "voidSettingsWriteTimer(){");
    const auto timer = Region(flat, "voidSettingsWriteTimer(){", "boolSettingsWriteTextFits(");
    Expect(!handler.empty() && !timer.empty(), "window source: the handler and the timer are found, once each");
    for (const char* question : {".CopyOffered(", ".RereadOffered(", ".PanelOpenOffered(", ".PanelCloseOffered(", ".ConfirmOffered(", ".ChosenOffered(", ".PanelSameAsAOffered(", ".PanelEditable("}) {
        Expect(Count(handler, question) == 0, std::string("window source: the press handler does not ask ") + question);
        Expect(Count(timer, question) == 0, std::string("window source: the timer does not ask ") + question);
    }
    Expect(Count(handler, "L\"") == 1, "window source: the press handler has one sentence of its own (the window too small to draw the confirmation)");
    Expect(Count(handler, "ConfirmationShown()?L\"") == 1, "window source: that sentence is said only while a confirmation is up");
    Expect(Count(timer, "L\"") == 0, "window source: the timer has no sentence of its own");
    Expect(Count(timer, "D810SettingsControls(") == 1 && Count(timer, ".PendingTick(") == 1 && Count(timer, ".Settle(") == 1 && Count(timer, "Clock::now()") == 1,
        "window source: the timer takes the controls, the pending tick, the settle and the clock from the shared parts, once each");
    Expect(Count(handler, "Clock::now()") == 1, "window source: the press handler reads the clock once (the Live stop)");
}

// ---------------------------------------------------------------------------------------------------------------------
// The agreement: the same script on both sides gives the same said, sent and recorded. Fails while the operator side is not wired.
// ---------------------------------------------------------------------------------------------------------------------
// The block that a scene's rules say is held at its end: the last block the scene names, else the block after the run.
std::optional<std::string> FinalBlockWanted(const Wanted& wanted) {
    if (!wanted.block_at.empty()) return wanted.block_at.back().second;
    return wanted.block;
}

// Design 5(b), the Agent's side of one scene: the session refuses the capture with settingsWriteHold exactly while the scene's rules say a block is
// held, and an Agent made again over the same record still does.
void CheckOperatorCapture(const Scenario& scene, const Outcome& dev, const Outcome& operator_side) {
    const auto hold = OperatorHost::HoldCodeName();
    const bool refused = operator_side.capture_refusal == hold;
    const bool refused_again = operator_side.capture_refusal_after_restart == hold;
    if (const auto wanted = FinalBlockWanted(scene.wanted))
        Expect(refused == (*wanted != "none"), scene.name + ": the capture press is refused with " + hold + " exactly while a block is held (block " + *wanted + ", refused with " + operator_side.capture_refusal + ")");
    Expect(refused == dev.capture_held, scene.name + ": the session refuses the capture when the development side holds it (refused with " + operator_side.capture_refusal + ")");
    Expect(refused_again == refused, scene.name + ": an Agent made again over the same record refuses the capture as before (before: " + operator_side.capture_refusal + ", after: " + operator_side.capture_refusal_after_restart + ")");
}

void AgreeOn(const std::vector<Scenario>& scenarios, const std::vector<Outcome>& dev) {
    for (std::size_t i = 0; i < scenarios.size(); ++i) {
        std::optional<Outcome> operator_side;
        try {
            operator_side = RunOperator(scenarios[i]);
        } catch (const std::exception& error) {
            Expect(false, scenarios[i].name + ": the operator side stopped with an exception: " + error.what());
            continue;
        }
        Expect(operator_side.has_value(), scenarios[i].name + ": the operator side is not wired (MakeOperatorBoundary returns nothing): the agreement is NOT proven");
        if (!operator_side) continue;
        Expect(operator_side->origin == "operator" && operator_side->scenario == scenarios[i].name, scenarios[i].name + ": the outcome is the operator side's, of this scene");
        const auto difference = FirstDifference(dev[i], *operator_side);
        Expect(difference.empty(), scenarios[i].name + ": the two sides agree: " + difference);
        CheckOperatorCapture(scenarios[i], dev[i], *operator_side);
    }
}

void Agreement() {
    AgreeOn(Scenarios(), DevOutcomes());
    AgreeOn(FollowUps(), FollowUpOutcomes());
}

// ---------------------------------------------------------------------------------------------------------------------
// The checks of the pipe over the operator side (design 5(c)): what a press of the operator app may and may not do to the screen. Each press is
// the JSON of the pipe through the real dispatcher and session; the cameras are the synthetic bodies. Fails while the slot is empty.
// ---------------------------------------------------------------------------------------------------------------------
struct PipeCase {
    std::string name;
    std::function<void(World&)> setup;
    std::function<void(OperatorHost&, World&)> run;
};

// What a draft is, as far as the operator sees it: the ten drop-downs with the entry each shows, and the states of the controls.
std::pair<std::vector<std::string>, std::vector<std::string>> DraftOf(const WpdAgentV3CameraSettings& settings) {
    const auto frame = FrameOf(settings, "draft");
    return {frame.cells, frame.controls};
}
WpdAgentV3Request PanelPress(WpdAgentV3CameraSettingsAction action, std::uint32_t seen_panel_serial) {
    WpdAgentV3Request request;
    request.settings_action = action;
    request.seen_panel_serial = seen_panel_serial;
    request.seen_view_serial = 1;
    return request;
}
WpdAgentV3Request PickPress(D810Camera camera, D810ChoiceItem item, std::size_t entry, std::uint32_t seen_panel_serial) {
    auto request = PanelPress(WpdAgentV3CameraSettingsAction::Pick, seen_panel_serial);
    request.camera_alias = D810CameraAlias(camera);
    request.settings_item = static_cast<WpdAgentV3CameraSettingsItem>(item);
    request.settings_entry = static_cast<std::uint32_t>(entry);
    return request;
}
WpdAgentV3CameraSettings OpenedPanel(OperatorHost& host) {
    WpdAgentV3Request request;
    request.settings_action = WpdAgentV3CameraSettingsAction::OpenPanel;
    Expect(host.Press(request).success, "pipe: the panel can be opened");
    host.Settle();
    auto settings = host.Query();
    Expect(settings.panel.has_value(), "pipe: the panel stands after it was opened");
    return settings;
}

void PipeChecks() {
    using Action = WpdAgentV3CameraSettingsAction;
    const auto B = D810Camera::B;
    using Item = D810ChoiceItem;
    std::vector<PipeCase> cases;
    cases.push_back({"a pick of an entry beyond the drop-down changes no draft", {}, [](OperatorHost& host, World& world) {
        const auto before = OpenedPanel(host);
        const auto* cell = CellOf(before, B, Item::Iso);
        Expect(cell != nullptr && !cell->entries.empty(), "pipe: CAM-B's ISO drop-down has entries");
        if (!cell || !before.panel) return;
        // The place one past the last entry, and the highest place the pipe allows.
        for (const std::size_t entry : {cell->entries.size(), static_cast<std::size_t>(kWpdAgentV3CameraSettingsMaxEntry)}) {
            (void)host.Press(PickPress(B, Item::Iso, entry, before.panel->serial));
            host.Settle();
            Expect(DraftOf(host.Query()) == DraftOf(before), "pipe: a pick of entry " + std::to_string(entry) + " (of " + std::to_string(cell->entries.size()) + ") left the draft as it was");
        }
        Expect(world.a.write_begins + world.b.write_begins == 0, "pipe: a pick sent nothing to a camera");
    }});
    cases.push_back({"a pick of an entry that stands for no value changes no draft",
        [](World& world) {
            // CAM-B reads an ISO that it does not advertise: the drop-down shows it as an entry that cannot be picked.
            auto& prop = world.b.props[0x500f];
            prop.values.erase(std::remove(prop.values.begin(), prop.values.end(), prop.current), prop.values.end());
        },
        [](OperatorHost& host, World&) {
            const auto before = OpenedPanel(host);
            const auto* cell = CellOf(before, B, Item::Iso);
            if (!cell || !before.panel) return Expect(false, "pipe: CAM-B's ISO drop-down is shown");
            std::size_t unpickable = cell->entries.size();
            for (std::size_t k = 0; k < cell->entries.size(); ++k)
                if (!cell->entries[k].pickable) unpickable = k;
            Expect(unpickable < cell->entries.size(), "pipe: an entry that stands for no value is shown (the ISO the camera reads is not one it advertises)");
            if (unpickable >= cell->entries.size()) return;
            (void)host.Press(PickPress(B, Item::Iso, unpickable, before.panel->serial));
            host.Settle();
            Expect(DraftOf(host.Query()) == DraftOf(before), "pipe: a pick of the entry that stands for no value left the draft as it was");
        }});
    cases.push_back({"a pick that names an old panel is refused and changes no draft", {}, [](OperatorHost& host, World&) {
        const auto old_panel = OpenedPanel(host);
        if (!old_panel.panel) return;
        (void)host.Press(PanelPress(Action::Reread, old_panel.panel->serial));
        host.Settle();
        const auto now = host.Query();
        Expect(now.panel.has_value() && now.panel->serial != old_panel.panel->serial, "pipe: reading the panel again gives it a new serial");
        if (!now.panel || now.panel->serial == old_panel.panel->serial) return;
        const auto entry = EntryOfValue(now, B, Item::Iso, 200);
        const auto reply = host.Press(PickPress(B, Item::Iso, entry, old_panel.panel->serial));
        Expect(!reply.success && reply.code == OperatorHost::SerialChangedName(), "pipe: a pick that saw the old panel is refused with " + OperatorHost::SerialChangedName() + " (was: " + reply.code + ")");
        host.Settle();
        Expect(DraftOf(host.Query()) == DraftOf(now), "pipe: the refused pick left the draft as it was");
    }});
    cases.push_back({"a pick on a locked cell changes no draft", {}, [](OperatorHost& host, World&) {
        const auto panel = OpenedPanel(host);
        if (!panel.panel) return;
        Expect(host.Press(PickPress(B, Item::Iso, EntryOfValue(panel, B, Item::Iso, 200), panel.panel->serial)).success, "pipe: a pick is taken while the panel is editable");
        Expect(host.Press(PanelPress(Action::PlanPicks, panel.panel->serial)).success, "pipe: the picks can be planned");
        host.Settle();
        const auto locked = host.Query();
        Expect(locked.view.has_value() && locked.view->confirmation && locked.panel.has_value(), "pipe: a confirmation stands over the panel");
        if (!locked.panel) return;
        const auto* cell = CellOf(locked, B, Item::Aperture);
        Expect(cell != nullptr && cell->pick.has_value() && !cell->pick->enabled, "pipe: the drop-downs are locked while a confirmation stands");
        (void)host.Press(PickPress(B, Item::Aperture, EntryOfValue(locked, B, Item::Aperture, 1100), locked.panel->serial));
        host.Settle();
        Expect(DraftOf(host.Query()) == DraftOf(locked), "pipe: a pick on a locked cell left the draft as it was");
    }});
    cases.push_back({"a confirmation of an old view writes nothing", {}, [](OperatorHost& host, World& world) {
        const auto panel = OpenedPanel(host);
        if (!panel.panel) return;
        (void)host.Press(PickPress(B, Item::Iso, EntryOfValue(panel, B, Item::Iso, 200), panel.panel->serial));
        (void)host.Press(PanelPress(Action::PlanPicks, panel.panel->serial));
        host.Settle();
        const auto shown = host.Query();
        Expect(shown.view.has_value() && shown.view->confirmation, "pipe: a confirmation stands");
        if (!shown.view) return;
        auto stale = PanelPress(Action::ConfirmWrite, 1);
        stale.seen_view_serial = shown.view->serial + 1U;
        const auto reply = host.Press(stale);
        Expect(!reply.success && reply.code == OperatorHost::SerialChangedName(), "pipe: a confirmation that saw another view is refused with " + OperatorHost::SerialChangedName() + " (was: " + reply.code + ")");
        host.Settle();
        Expect(world.a.write_begins + world.b.write_begins == 0, "pipe: the refused confirmation wrote nothing (the bodies received no write)");
        Outcome seen;
        seen.tape = world.tape;
        Expect(BeginsOf(seen).empty(), "pipe: the tape of the bodies holds no write");
        // The control: the confirmation that saw this view is taken and does write, so that the check above could have seen a write.
        auto fresh = PanelPress(Action::ConfirmWrite, 1);
        fresh.seen_view_serial = shown.view->serial;
        Expect(host.Press(fresh).success, "pipe: a confirmation that saw this view is taken");
        host.Settle();
        Expect(world.b.write_begins == 1, "pipe: the confirmation of this view wrote the one pick to CAM-B");
    }});
    for (const auto& one : cases) {
        World world;
        if (one.setup) one.setup(world);
        auto boundary = MakeOperatorBoundary(world);
        Expect(boundary.has_value(), "pipe: " + one.name + ": the operator side is not wired (MakeOperatorBoundary returns nothing): NOT proven");
        if (!boundary) continue;
        try {
            OperatorHost host(std::move(*boundary));
            one.run(host, world);
            (void)host.Shutdown();
        } catch (const std::exception& error) {
            Expect(false, "pipe: " + one.name + ": the operator side stopped with an exception: " + error.what());
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const fs::path root = argc > 1 ? fs::path(argv[1]) : fs::current_path();
    const std::string mode = argc > 2 ? argv[2] : "all";
    const bool dev = mode == "all" || mode == "dev";
    const bool agreement = mode == "all" || mode == "agreement";
    const bool pipe = mode == "all" || mode == "pipe";
    if (!dev && !agreement && !pipe) {
        std::cerr << "mode must be dev, agreement, pipe or empty\n";
        return 2;
    }
    try {
        if (dev) {
            DevScenes();
            DevFollowUps();
            DevRules();
            DevPlan();
            DevSentences();
            DevEntries();
            DevOversightControl();
            DevWindowSource(root);
        }
        if (agreement) Agreement();
        if (pipe) PipeChecks();
    } catch (const std::exception& error) {
        std::cerr << "FAILED with an exception: " << error.what() << "\n";
        return 1;
    }
    std::cout << "settings write dev/operator agreement (" << mode << "): " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
