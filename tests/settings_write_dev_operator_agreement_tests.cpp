// The development preview and the operator app's Camera Agent make the same plan, the same writes, the same record, the same panel,
// the same controls and the same sentences for the camera settings write (#416, #351; design 5(a), 5(b)).
//
// This file holds:
//   - the development side, assembled without a window: the settings screen, the Live hold of the panel and the 23 controls, driven the way
//     the preview's window drives them (HandleSettingsWriteCommand and SettingsWriteTimer of src/phase0/experimental/wpd_settings_write_ui.hpp,
//     each press written out below with the shared call it makes), over the synthetic bodies of tests/settings_write_fake_bodies.hpp;
//   - the script catalog (a script is a list of presses and, for the cameras, a hook on the synthetic world; the same script goes to both sides);
//   - the slot of the operator side (RunOperator): the later ticket gives it a body that runs the same script through the v3 dispatcher and
//     session over the same world and returns the same Outcome. Until then it returns nothing and the agreement test FAILS. A missing operator
//     side is never read as an agreement;
//   - the tests that need no operator side: what the development side says and sends in each scene (written out by hand, not read from the
//     product), the rules of the write as checks of the writes that reached the bodies and of the record, the sentences' limits, the entry of a
//     drop-down and its value, the control that shows the comparison is not blind, and the source of the window (it calls the shared functions
//     and has no judgement of its own).
//
// Everything is synthetic: in-process WPD value objects and a record in memory. No device, no camera, no window, no pipe, and no file of the
// settings folder. Argument 1 is the repository root; argument 2 is "dev" (everything that needs no operator side), "agreement" (the comparison
// with the operator side) or nothing (both).
#include "a0/phase0/experimental/d810_settings_write_screen.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"
#include "a0/phase0/experimental/wpd_settings_write.hpp"
#include "d810_settings_write_test_access.hpp"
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
#include <utility>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
using namespace a0::phase0::experimental::test_fakes;
namespace fs = std::filesystem;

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

// ---------------------------------------------------------------------------------------------------------------------
// What a side says after a press: everything the operator sees, as text, so that two sides can be compared line by line.
// ---------------------------------------------------------------------------------------------------------------------
struct Said {
    std::string frame;
    int step{};
    bool busy{};
    // The 23 controls ({shown, enabled} and the two names that change).
    std::vector<std::string> controls;
    // The line above the buttons, the line the "N 件を書き込む…" control says, the line the last press said, and the line under the panel.
    std::string offer, chosen_offer, notice, summary;
    // The plan the confirmation was made from: its steps and what was observed.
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
    std::string block_after_run;
    std::string block;
    std::string block_after_restart;
    bool close_failed{};
    // What the bodies were left with, and what each advertised.
    std::array<std::map<std::uint16_t, std::int64_t>, 2> final_values;
    std::array<std::map<std::uint16_t, std::vector<std::int64_t>>, 2> advertised;
    std::array<std::map<std::uint16_t, int>, 2> begins_by_code;
    int forbidden{};
    bool overlap{};
};

std::string Bits(const D810ControlState& state) { return std::string(state.shown ? "shown" : "hidden") + (state.enabled ? "+enabled" : "+disabled"); }
std::vector<std::string> ControlsText(const D810SettingsControlStates& c) {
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
    for (std::size_t camera = 0; camera < 2; ++camera)
        for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item)
            add(std::string("pick ") + (camera == 0 ? "A " : "B ") + D810WriteItemOf(D810ChoiceWriteItem(kD810ChoiceItems[item])).name, c.picks[camera][item]);
    for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item)
        add(std::string("same_as_a ") + D810WriteItemOf(D810ChoiceWriteItem(kD810ChoiceItems[item])).name, c.same_as_a[item]);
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
std::string EntriesText(const std::vector<D810PanelEntry>& entries) {
    std::string out;
    for (const auto& entry : entries) out += "[" + Utf8(entry.label) + "=" + (entry.value ? std::to_string(*entry.value) : std::string("-")) + "]";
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
        said.controls = ControlsText(D810SettingsControls(*screen, hold, host, true));
        said.offer = Utf8(screen->OfferText(host.ready));
        said.chosen_offer = Utf8(screen->ChosenOfferText(host.ready));
        said.notice = Utf8(status);
        said.summary = Utf8(screen->PanelSummaryText());
        said.plan = PlanText(*screen);
        if (screen->PanelOpen()) {
            said.panel.push_back(Utf8(kD810PanelTitle));
            std::string heads;
            for (const auto* head : kD810PanelHeaders) heads += Utf8(head) + "|";
            said.panel.push_back(heads);
            for (const auto& row : screen->PanelRows()) {
                std::string text = Utf8(row.label) + " | ";
                text += (row.choosable ? std::string("pick") : Utf8(row.value[0]) + " / " + Utf8(row.value[1])) + " | " + Utf8(row.difference) + " | " + Utf8(row.note[0]) + " / " + Utf8(row.note[1]);
                said.panel.push_back(text);
            }
            for (const auto camera : {D810Camera::A, D810Camera::B})
                for (const auto item : kD810ChoiceItems) {
                    const auto entries = D810PanelEntriesOf(*screen, camera, item);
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

// What was left in the world after a scene, as an Outcome (the part both sides read from the same world).
void TakeWorld(World& world, Outcome& out) {
    out.tape = world.tape;
    out.journal = MaskedJournal(world.memory.Read().text);
    out.block = D810CaptureBlockToken(world.controller->Block());
    {
        D810CameraOwnership other_owner;
        D810SettingsWriteController restarted(world.memory, other_owner);
        out.block_after_restart = D810CaptureBlockToken(restarted.Block());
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
            if (act.kind == Kind::Confirm) {
                if (dev.screen->View()) out.result_title = Utf8(dev.screen->View()->title);
                out.block_after_run = D810CaptureBlockToken(world.controller->Block());
            }
        }
        out.close_failed = dev.screen->CloseFailed();
        dev.screen->Wait();
    }
    TakeWorld(world, out);
    if (out.block_after_run.empty()) out.block_after_run = out.block;
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// The operator side: the insertion slot (the later ticket of #351/#416, T2 second half).
//
// The body of this function builds the real v3 session and dispatcher over the world of the scenario (the same fakes, the same table, the
// same record in memory, the same hook on the world), runs the scenario's script through the pipe's JSON, and returns the Outcome in the
// same terms as RunDev:
//   Kind::OpenPanel -> action openPanel      Kind::ClosePanel -> closePanel      Kind::Pick -> pick (the entry's place; seenPanelSerial)
//   Kind::PickSameAsA -> pickSameAsA          Kind::CancelPicks -> cancelPicks    Kind::WriteChosen -> planPicks
//   Kind::Copy -> copyAToB                    Kind::Confirm -> confirmWrite (seenViewSerial)     Kind::Discard -> discardPlan
//   Kind::Reread -> reread                    Kind::World -> act.world(world) on the shared world
// After each press: the frame "<n> <label> / pressed" is taken at once, the session is ticked until the write job is idle, then the frame
// "<n> <label> / settled" is taken. A frame is the cameraSettings answer's text (UTF-8 widened, never shortened) in the fields of Said.
//
// Until it returns a value the agreement test fails: nothing here is allowed to turn a missing operator side into a pass.
// ---------------------------------------------------------------------------------------------------------------------
std::optional<Outcome> RunOperator(const Scenario&) { return std::nullopt; }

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
        for (const auto& found : {DiffText(where + " name", x.frame, y.frame), DiffText(where + " step", std::to_string(x.step), std::to_string(y.step)),
                 DiffText(where + " busy", std::to_string(x.busy), std::to_string(y.busy)), DiffLines(where + " controls", x.controls, y.controls),
                 DiffText(where + " offer", x.offer, y.offer), DiffText(where + " chosen offer", x.chosen_offer, y.chosen_offer),
                 DiffText(where + " notice", x.notice, y.notice), DiffText(where + " summary", x.summary, y.summary), DiffLines(where + " plan", x.plan, y.plan),
                 DiffLines(where + " panel", x.panel, y.panel), DiffLines(where + " drop-downs", x.cells, y.cells), DiffLines(where + " view", x.view, y.view)})
            if (!found.empty()) return found;
    }
    for (const auto& found : {DiffLines("picks", a.picks, b.picks), DiffText("result title", a.result_title, b.result_title), DiffLines("tape", a.tape, b.tape),
             DiffLines("record", a.journal, b.journal), DiffText("block after the run", a.block_after_run, b.block_after_run), DiffText("block", a.block, b.block), DiffText("block after a restart", a.block_after_restart, b.block_after_restart),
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
void Agreement() {
    const auto scenarios = Scenarios();
    const auto& dev = DevOutcomes();
    for (std::size_t i = 0; i < scenarios.size(); ++i) {
        const auto operator_side = RunOperator(scenarios[i]);
        Expect(operator_side.has_value(), scenarios[i].name + ": the operator side is not wired (RunOperator returns nothing): the agreement is NOT proven");
        if (!operator_side) continue;
        Expect(operator_side->origin == "operator" && operator_side->scenario == scenarios[i].name, scenarios[i].name + ": the outcome is the operator side's, of this scene");
        const auto difference = FirstDifference(dev[i], *operator_side);
        Expect(difference.empty(), scenarios[i].name + ": the two sides agree: " + difference);
    }
}

} // namespace

int main(int argc, char** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const fs::path root = argc > 1 ? fs::path(argv[1]) : fs::current_path();
    const std::string mode = argc > 2 ? argv[2] : "all";
    const bool dev = mode == "all" || mode == "dev";
    const bool agreement = mode == "all" || mode == "agreement";
    if (!dev && !agreement) {
        std::cerr << "mode must be dev, agreement or empty\n";
        return 2;
    }
    try {
        if (dev) {
            DevScenes();
            DevRules();
            DevPlan();
            DevSentences();
            DevEntries();
            DevOversightControl();
            DevWindowSource(root);
        }
        if (agreement) Agreement();
    } catch (const std::exception& error) {
        std::cerr << "FAILED with an exception: " << error.what() << "\n";
        return 1;
    }
    std::cout << "settings write dev/operator agreement (" << mode << "): " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
