// The development preview and the operator app's Camera Agent make the same plan, the same writes, the same record, the same panel,
// the same controls and the same sentences for the camera settings write (#416, #351; design 5(a), 5(b)).
//
// This file holds:
//   - the development side, assembled without a window: the settings screen, the Live hold of the panel and the 23 controls, driven the way
//     the preview's window drives them (HandleSettingsWriteCommand and SettingsWriteTimer of src/phase0/experimental/wpd_settings_write_ui.hpp,
//     each press written out below with the shared call it makes), over the synthetic bodies of tests/settings_write_fake_bodies.hpp;
//   - the script catalog (a script is a list of presses and, for the cameras, a hook on the synthetic world; the same script goes to both sides);
//   - the operator side (RunOperator): the same script, as the pipe's JSON, through the real v3 dispatcher and session over the same world,
//     returning the same Outcome. The boundary of the settings write that the session is given is the product's own, made over the world's
//     record and the world's access by its entrance MakeWpdAgentSettingsWriteOver (MakeOperatorBoundary): the Agent's translation unit is
//     compiled into this test, and the factory that opens the real settings folder and finds the real cameras is never called here;
//   - the tests that need no operator side: what the development side says and sends in each scene (written out by hand, not read from the
//     product), the rules of the write as checks of the writes that reached the bodies and of the record, the sentences' limits, the entry of a
//     drop-down and its value, the control that shows the comparison is not blind, and the source of the window (it calls the shared functions
//     and has no judgement of its own);
//   - the checks of the pipe over the operator side (a stale serial, a record that changes behind the screen, a close that waits).
//
// The Live of the two cameras is a small model that both sides are given (LiveModel): a scene may start with Live running, and a stop or a start
// that the panel or a person asks for takes a few ticks of the host. The Live scenes (LiveScenes) are the ways in that the operator app meets in
// daily use: the panel opened while Live runs, the stop it sends, the read once both sessions are closed, the restart that closing gives back, a
// stop that is given up, and a restart that comes from outside. What each side said and sent to Live is compared frame by frame, as for the other
// scenes; the window puts the settings write's sentence after its own line and the Agent says it alone (the shared parts' own notes decide that:
// d810_settings_write_screen.hpp, D810SettingsPanelLiveHold), so the window's part is taken out of its line before the comparison. The
// expectations of those scenes are written from the window's code. One scene (live_start_while_the_panel_stands) is written from the window
// where the Agent differs, and is red for as long as the Agent takes a start of Live while the panel stands.
//
// Where the development side here is the preview's window: the window's own code (src/phase0/experimental/wpd_settings_write_ui.hpp) is the
// authority. A press, a tick and a close of DevHost are written out from HandleSettingsWriteCommand, SettingsWriteTimer and
// SettingsWriteHoldsWindow, and DevWindowSource reads the window to hold each of those facts. Where DevHost and the window differ, DevHost is wrong.
//
// Everything is synthetic: in-process WPD value objects and a record in memory. No device, no camera, no window, no pipe, and no file of the
// settings folder (the operator side's record store root is a folder of its own under the temporary folder). Argument 1 is the repository
// root; argument 2 is "dev" (everything that needs no operator side), "agreement" (the comparison with the operator side), "pipe" (the checks
// of the pipe over the operator side) or nothing (all three).
#include "a0/phase0/experimental/d810_settings_write_screen.hpp"
#include "a0/phase0/experimental/wpd_agent_settings_write.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"
#include "a0/phase0/experimental/wpd_settings_write.hpp"
#include "d810_settings_write_test_access.hpp"
#include "record_root_test_seam.hpp"
#include "settings_write_fake_bodies.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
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
std::string JoinLines(const std::vector<std::string>& lines) {
    std::string text;
    for (const auto& line : lines) text += line + "\n";
    return text;
}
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
    // The lines the operator side's boundary logs (the screen's worker may log too, so a lock): kept for the checks that read them.
    std::mutex log_mutex;
    std::vector<std::string> agent_log;
    void AgentSays(std::string_view line) {
        const std::lock_guard<std::mutex> lock(log_mutex);
        agent_log.emplace_back(line);
    }
    std::vector<std::string> AgentLog() {
        const std::lock_guard<std::mutex> lock(log_mutex);
        return agent_log;
    }
    // A camera that something other than the screen's own operation had opened could not be confirmed closed (the window's stage A read; the
    // Agent's own opening of the registered cameras). A scene sets it, and it holds from then on: the window's `settings_close_failed` and the
    // Agent's `extras.camera_close_unconfirmed` read it.
    std::atomic<bool> close_unconfirmed{false};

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
// The Live of the two cameras, as the host of either side sees it. The window's Live sessions and the Agent's stage 2 are not made here: both
// sides are given a model of their own that does what the scenes need of them and nothing else. A stop or a start that was taken moves on by
// one tick of the host and ends after kLiveTicks ticks (the sessions close and open in the background). The stop and the start that reached
// the model are kept, in order: they are what each side sent to Live.
// ---------------------------------------------------------------------------------------------------------------------
class LiveModel {
public:
    enum class State { Stopped, Starting, Live, Stopping };
    static constexpr int kLiveTicks = 3;

    State state() const { return state_; }
    bool Stopped() const { return state_ == State::Stopped; }
    bool Running() const { return state_ == State::Live; }
    bool Moving() const { return state_ == State::Starting || state_ == State::Stopping; }
    // A stop is taken only while both sessions run, and a start only while both are stopped and closed.
    bool Stop() {
        if (state_ != State::Live) return false;
        state_ = State::Stopping;
        ticks_left_ = kLiveTicks;
        calls_.push_back("StopLive");
        return true;
    }
    bool Start() {
        if (state_ != State::Stopped) return false;
        state_ = State::Starting;
        ticks_left_ = kLiveTicks;
        calls_.push_back("StartLive");
        return true;
    }
    // One tick of the host: a stop or a start that was taken moves on.
    void Tick() {
        if (!Moving()) return;
        if (--ticks_left_ > 0) return;
        state_ = state_ == State::Stopping ? State::Stopped : State::Live;
    }
    // The harness's own way to put the model in a state, with no call kept: the start of a scene, and the look at what the session says of the
    // capture once the script is over.
    void Force(State state) {
        state_ = state;
        ticks_left_ = 0;
    }
    const std::vector<std::string>& Calls() const { return calls_; }
    std::string Name() const {
        switch (state_) {
        case State::Stopped: return "stopped";
        case State::Starting: return "starting";
        case State::Live: return "live";
        case State::Stopping: return "stopping";
        }
        return "unknown";
    }

private:
    State state_{State::Stopped};
    int ticks_left_{};
    std::vector<std::string> calls_;
};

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
    // The state of the Live model of the side (LiveModel::Name): stopped, starting, live or stopping.
    std::string live;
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
    // What the side sent to Live (the stop and the start that reached the Live model), in order.
    std::vector<std::string> live_calls;
    // The development side only (not compared): the window's whole status line in each frame, in the order of `frames`. The Agent has no such line.
    std::vector<std::string> window_lines;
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
// OpenPanelTwice: the open control pressed twice with nothing between (the second press meets the read the first one started).
// LiveStart, LiveStop: the Live button of the host pressed by hand, from outside the settings screen (the window's "ライブ再開" / "ライブ停止"; the
// Agent's StartLive / StopLive press). Idle: no press at all, only the ticks of the host.
enum class Kind { OpenPanel, OpenPanelTwice, ClosePanel, Pick, PickSameAsA, CancelPicks, WriteChosen, Copy, Confirm, Discard, Reread, World, Idle, LiveStart, LiveStop };
struct Act {
    Kind kind{Kind::OpenPanel};
    D810Camera camera{D810Camera::B};
    D810ChoiceItem item{D810ChoiceItem::Iso};
    std::int64_t value{};
    std::function<void(World&)> world;
    std::string label;
    // After the press (and the "pressed" frame): this many ticks of the host, the same on both sides; then, when `settle` is set, ticks until the
    // screen is idle (at least one). The default is the one the scenes before the Live scenes have: no tick of its own, then settle.
    int ticks{0};
    bool settle{true};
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
// The same act, with `ticks` ticks of the host after it and, when `settle` is set, ticks until the screen is idle.
Act WithTicks(Act act, int ticks, bool settle) {
    act.ticks = ticks;
    act.settle = settle;
    return act;
}
// No press: `ticks` ticks of the host and nothing else.
Act IdleTicks(int ticks, const std::string& label) { return WithTicks(Press(Kind::Idle, label), ticks, false); }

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
    // What a frame says (the number of the frame: 0 is the start, then Pressed(act) and Settled(act) for each act): the sentence the settings
    // write itself says (the Agent's `notice`; on the window's side, what the settings write put into the window's line), whole or a part of it.
    std::vector<std::pair<std::size_t, std::string>> notice_at, notice_has_at;
    // The state of the Live of the cameras, whether the panel stands, and whether a confirmation or a result stands.
    std::vector<std::pair<std::size_t, std::string>> live_at;
    std::vector<std::pair<std::size_t, bool>> panel_at, view_at;
    // A part the confirmation or the result at that frame has, or does not have (its title and lines, whole lines or a part of one).
    std::vector<std::pair<std::size_t, std::string>> view_has_at, view_lacks_at;
    // The development side only: a part of the window's whole status line (the Live button's own line comes first, the settings write's after it).
    std::vector<std::pair<std::size_t, std::string>> window_has_at;
    // What was sent to Live, in order ("StopLive", "StartLive"), by each side.
    std::optional<std::vector<std::string>> live_calls;
    // A camera could not be confirmed closed at the end of the script.
    std::optional<bool> close_failed;
};
struct Scenario {
    std::string name;
    int journal_appends_ok{-1};
    std::function<void(World&)> setup;
    // The Live of the cameras when the script starts.
    LiveModel::State live_at_start{LiveModel::State::Stopped};
    std::vector<Act> acts;
    Wanted wanted;
};

// The number of the frame that follows the press of act `act` (from 0): frame 0 is the start, then each act gives its pressed frame and its
// settled frame.
constexpr std::size_t Pressed(std::size_t act) { return 1U + 2U * act; }
constexpr std::size_t Settled(std::size_t act) { return 2U + 2U * act; }

// ---------------------------------------------------------------------------------------------------------------------
// The sentences of the Live scenes, written out by hand from the window's code and the shared decision (not read from the product). Where the
// sentence is the window's, the source and line it stands in are named; where it is the shared decision's, the function is.
// ---------------------------------------------------------------------------------------------------------------------
// D810SettingsPanelLiveHold::LiveStopTaken's notice (d810_settings_write_screen.hpp), added by the open handler after the stop was taken.
const std::string kLiveStopSaid = "（止まったら、両台の設定を読んで、設定の画面を開きます）";
// The window's own line while the Live button stops both sessions (wpd_dual_preview_session.hpp, PressLiveSession, the stop branch).
const std::string kWindowStopLine = "両台のライブビューを停止・切断しています…";
// The window's own line while the Live button starts both sessions again (wpd_dual_preview_session.hpp, PressLiveSession, the restart branch).
const std::string kWindowRestartLine = "ライブビューを再開しています。撮影・AFの自動実行はありません。";
// D810SettingsWriteScreen: the status line after the read for the panel ended (a capture block adds its own sentence after it).
const std::string kPanelReadSaid = "両台の設定を読みました（読み取りのみ）。値を選ぶだけでは、カメラには何も送りません。";
// D810SettingsWriteScreen::Finish: the last line of every result when a camera could not be closed, and the line about Live that the read for the panel
// gives when the cameras are fine (it is not said then).
const std::string kCloseFailedLastLine = "カメラとの接続を閉じられなかったため、ライブは再開できません。撮影もできません。この画面を閉じて、本体・USB接続を確認してください。";
const std::string kPanelReadLiveLine = "ライブは止まっています。「ライブ再開」で再開できます。";
// D810SettingsPanelLiveHold::PressOpen, capture held: the panel does not stop Live by itself.
const std::string kHeldRefusalSaid = "撮影を止めている間は、設定の画面を開くために、ライブを自動では止めません。先に「ライブ停止」を押してください。";
// D810SettingsPanelLiveHold::PressOpen, Live runs, nothing holds capture: but the screen is not ready.
const std::string kCannotOpenSaid = "今は設定の画面を開けません（撮影・読み取りの途中、または両台の切断を確かめられていません）。";
// D810SettingsPanelLiveHold::PendingTick, given up for a reason other than the time (a capture, a failure, a close, a held capture).
const std::string kGivenUpSaid = "設定の画面は開きませんでした。撮影の止めが掛かっているか、撮影の失敗・窓を閉じる途中・切断の失敗のためです。ライブは「ライブ停止」「ライブ再開」で操作できます。";
// D810SettingsWriteScreen::ClosePanel: the line after closing a panel that held one draft that was not written, and one that held none.
const std::string kClosedWithOneSaid = "書いていない変更 1 件を捨てて、設定の画面を閉じました。";
const std::string kClosedSaid = "設定の画面を閉じました。";
// D810SettingsPanelLiveHold::PressClose, Live stays, capture held (what follows the line of the close, after a space).
const std::string kStaysHeldSaid = "撮影を止めているため、ライブは自動では再開しません。「ライブ再開」で再開できます。";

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
        // CAM-B cannot be closed after the write session. The failure is set when the write's begin reaches CAM-B, not before the confirm press:
        // a run reads every camera it relies on again before it sends anything (wpd_settings_write.hpp, Runner::Verify), and a camera that cannot be
        // closed after that read ends the run before the first send (see close_fails_before_the_write). Here the item is written and read back
        // in the session, and then the close fails: the write is sent, so its result is not known (WriteCamera, run.sent set: `unknown`).
        Scenario s;
        s.name = "close_fails";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), Press(Kind::WriteChosen, "write the picks"),
            OnWorld("CAM-B can no longer be closed once its write has begun",
                [](World& w) {
                    const auto tape_it = w.b.after;
                    w.b.after = [&w, tape_it](const std::string& entry) {
                        tape_it(entry);
                        if (entry == "1016(500f)") w.access.close_ok[1] = false;
                    };
                }),
            Press(Kind::Confirm, "confirm"), Press(Kind::Reread, "reread"), Press(Kind::ClosePanel, "close the panel")};
        s.wanted.begins = {"B 500f"};
        s.wanted.block = "unknown";
        s.wanted.close_failed = true;
        s.wanted.b_values = {{0x500f, 200}};
        s.wanted.a_values = {{0x500f, 64}};
        all.push_back(std::move(s));
    }
    {
        // CAM-B cannot be closed once the run has read it again (set just before the confirm press): the read that every run makes first does not
        // complete, so the run ends before it sends anything (Runner::Verify returns reread_incomplete; ReadCamera is not `ok` after a failed close).
        // Nothing reaches either body, and a run that sent nothing holds no capture (the end line says not_sent; d810_capture_block_reader.hpp).
        Scenario s;
        s.name = "close_fails_before_the_write";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), Press(Kind::WriteChosen, "write the picks"),
            OnWorld("CAM-B can no longer be closed", [](World& w) { w.access.close_ok[1] = false; }), Press(Kind::Confirm, "confirm"), Press(Kind::Reread, "reread"),
            Press(Kind::ClosePanel, "close the panel")};
        s.wanted.block = "none";
        s.wanted.close_failed = true;
        s.wanted.b_values = {{0x500f, 100}};
        s.wanted.a_values = {{0x500f, 64}};
        // What the result says (act 4, the confirm press): that nothing was written, why it stopped, the close failure and what follows (Live and
        // capture do not come back; the body and the USB connection are to be checked), and not that capture is free. Both sides say the same
        // (the frames are compared); the sentences are the screen's own (d810_settings_write_screen.hpp, ApplyRun).
        s.wanted.notice_has_at = {{Settled(4), "何も書いていません。"}, {Settled(4), "カメラとの接続を閉じられなかったため、ライブは再開できません。"},
            {Settled(6), "カメラとの接続を閉じられなかったため、ライブは再開できません。"}};
        s.wanted.view_at = {{Settled(4), true}};
        s.wanted.view_has_at = {{Settled(4), "止めた理由: "}, {Settled(4), "再送も、前の値への書き戻しもしていません。"},
            {Settled(4), "撮影もできません。この画面を閉じて、本体・USB接続を確認してください。"}};
        s.wanted.view_lacks_at = {{Settled(4), "撮影の止めはありません。"}};
        // Live was stopped when the panel opened and is not restarted by the close: nothing was sent to Live.
        s.wanted.live_at = {{Settled(4), "stopped"}, {Settled(6), "stopped"}};
        s.wanted.live_calls = std::vector<std::string>{};
        all.push_back(std::move(s));
    }
    {
        // CAM-B cannot be closed after the read made for "N 件を書き込む…" (the usual path of every write of picked values): the read does not
        // complete and no confirmation comes. A camera that cannot be closed ends every result the same way (the last line of Finish): Live and
        // capture do not come back, whatever the record says, so the result does not say that capture is free.
        Scenario s;
        s.name = "close_fails_in_the_read_of_the_picks";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200),
            OnWorld("CAM-B can no longer be closed", [](World& w) { w.access.close_ok[1] = false; }), Press(Kind::WriteChosen, "write the picks"),
            Press(Kind::ClosePanel, "close the panel")};
        s.wanted.block = "none";
        s.wanted.close_failed = true;
        s.wanted.b_values = {{0x500f, 100}};
        s.wanted.a_values = {{0x500f, 64}};
        s.wanted.view_at = {{Settled(3), true}};
        s.wanted.view_has_at = {{Settled(3), "書く前の読み取りを最後まで終えられませんでした。何も書いていません。"}, {Settled(3), kCloseFailedLastLine}};
        s.wanted.view_lacks_at = {{Settled(3), "撮影の止めはありません。"}};
        s.wanted.live_at = {{Settled(3), "stopped"}, {Settled(4), "stopped"}};
        s.wanted.live_calls = std::vector<std::string>{};
        all.push_back(std::move(s));
    }
    {
        // CAM-B cannot be closed after the read that opens the panel: the panel does not open, and the result does not say that Live can be
        // restarted by the control for it (the host refuses the restart) nor that capture is free.
        Scenario s;
        s.name = "close_fails_in_the_read_of_the_panel";
        s.acts = {OnWorld("CAM-B can no longer be closed", [](World& w) { w.access.close_ok[1] = false; }), Press(Kind::OpenPanel, "open the panel")};
        s.wanted.block = "none";
        s.wanted.close_failed = true;
        s.wanted.b_values = {{0x500f, 100}};
        s.wanted.a_values = {{0x500f, 64}};
        s.wanted.panel_at = {{Settled(1), false}};
        s.wanted.view_at = {{Settled(1), true}};
        s.wanted.view_has_at = {{Settled(1), "設定の画面は開きません。何も書いていません。"}, {Settled(1), kCloseFailedLastLine}};
        s.wanted.view_lacks_at = {{Settled(1), "撮影の止めはありません。"}, {Settled(1), kPanelReadLiveLine}};
        s.wanted.live_at = {{Settled(1), "stopped"}};
        s.wanted.live_calls = std::vector<std::string>{};
        all.push_back(std::move(s));
    }
    {
        // CAM-B cannot be closed after the read of a copy.
        Scenario s;
        s.name = "close_fails_in_the_read_of_a_copy";
        s.acts = {OnWorld("CAM-B can no longer be closed", [](World& w) { w.access.close_ok[1] = false; }), Press(Kind::Copy, "copy A to B")};
        s.wanted.block = "none";
        s.wanted.close_failed = true;
        s.wanted.b_values = {{0x500f, 100}};
        s.wanted.a_values = {{0x500f, 64}};
        s.wanted.view_at = {{Settled(1), true}};
        s.wanted.view_has_at = {{Settled(1), "両台の設定を読めませんでした。何も書いていません。"}, {Settled(1), kCloseFailedLastLine}};
        s.wanted.view_lacks_at = {{Settled(1), "撮影の止めはありません。"}};
        s.wanted.live_calls = std::vector<std::string>{};
        all.push_back(std::move(s));
    }
    {
        // CAM-B cannot be closed after the reread.
        Scenario s;
        s.name = "close_fails_in_the_reread";
        s.acts = {OnWorld("CAM-B can no longer be closed", [](World& w) { w.access.close_ok[1] = false; }), Press(Kind::Reread, "reread")};
        s.wanted.block = "none";
        s.wanted.close_failed = true;
        s.wanted.b_values = {{0x500f, 100}};
        s.wanted.a_values = {{0x500f, 64}};
        s.wanted.view_at = {{Settled(1), true}};
        s.wanted.view_has_at = {{Settled(1), "読み直しを最後まで終えられませんでした。撮影の止めは変えていません。"}, {Settled(1), kCloseFailedLastLine}};
        s.wanted.view_lacks_at = {{Settled(1), "撮影の止めはありません。"}};
        s.wanted.live_calls = std::vector<std::string>{};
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

// The scenes after those of Scenarios(), run on both sides like them. The first two are design 5(b), the Agent's side of the block, written from the rules
// that tests/d810_settings_write_tests.cpp holds for the controller (ChosenRelease, RereadReleases): a write that did not take blocks capture as a
// mismatch; a reread that reads every planned value on its camera releases it; a reread that cannot read an item changes nothing; a new plan
// may be made while a mismatch holds (only an unknown, unconfirmed or unreadable block refuses one). The other three hold what the Agent has to
// say as the preview's window does: the first line when a block was left by an earlier run, the open control pressed while a read runs, and the
// discard control pressed while no confirmation stands.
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
    {
        // A block left by an earlier run holds capture from the start and the first line says why (the preview: InstallSettingsWriteHost,
        // wpd_settings_write_ui.hpp, `if(!status.capture_allowed)capture_status=D810CaptureBlockText(...)`). The record is an operation that ended
        // with a mismatch, written with the shared formatters, so that no line of it is unreadable. Nothing is written in this scene: the panel
        // is opened and closed, and the block is the one the record had.
        Scenario s;
        s.name = "starts_with_a_block_in_the_record";
        s.setup = [](World& w) {
            D810WritePlan plan;
            plan.source = D810PlanSource::Chosen;
            w.memory.Append(FormatD810JournalPlan(1, "2000-01-01T00:00:00Z", plan));
            w.memory.Append(FormatD810JournalEnd(1, "2000-01-01T00:00:00Z", D810WriteVerdict::Mismatch, 0, "stopped"));
        };
        s.acts = {Press(Kind::OpenPanel, "open the panel"), Press(Kind::ClosePanel, "close the panel")};
        s.wanted.block = "mismatch";
        all.push_back(std::move(s));
    }
    {
        // The open control pressed again while the read the first press started still runs: the screen is not ready then (the preview's
        // CanReadSettings is false while SettingsWriteBusy), so the shared Live hold refuses with its own sentence. The second press is taken
        // and says that sentence; it starts nothing.
        Scenario s;
        s.name = "open_pressed_again_while_the_read_runs";
        s.acts = {Press(Kind::OpenPanelTwice, "open the panel twice"), Press(Kind::ClosePanel, "close the panel")};
        s.wanted.block = "none";
        all.push_back(std::move(s));
    }
    {
        // A discard press while no confirmation stands. The window's handler of the discard button is
        // `screen.DiscardPlan();capture_status=screen.StatusLine();` (wpd_settings_write_ui.hpp, read by DevWindowSource), and DiscardPlan() does
        // nothing while no confirmation stands: the press changes nothing and the line becomes the screen's own status line, which is the
        // line the read of the panel left. Design 2.5 says a press that cannot do anything now is taken and the line says what the window says;
        // only a confirmation that is not the one the operator saw is refused. The pick comes first, so that the line this press leaves
        // (the screen's status line) is told from the line the pick left (the summary). The preview's button is shown only while a confirmation
        // stands, so a human cannot reach this press in the window; the operator app may send it.
        Scenario s;
        s.name = "discard_with_no_plan";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), PickValue(B, Item::Iso, 200), Press(Kind::Discard, "discard with no plan"),
            Press(Kind::ClosePanel, "close the panel")};
        s.wanted.block = "none";
        s.wanted.notice_at = {{Settled(2), kPanelReadSaid}};
        s.wanted.b_values = {{0x500f, 100}};
        all.push_back(std::move(s));
    }
    return all;
}

// The scenes in which the Live of the cameras moves (#416, ADR-0050 (g)): the panel opened while Live runs, and what stands in its way. Both
// sides are given the same model of Live (LiveModel: a stop or a start that is taken ends after three ticks of the host) and the same script;
// what each side sends to Live, in which order, and what it says in every frame (the panel opening after the tick that sees Live stopped
// included) are compared like the rest. The expectations are written from the window's code (wpd_settings_write_ui.hpp, the handlers of the
// open and close controls and the timer; wpd_dual_preview_session.hpp, PressLiveSession) and from the shared decision
// (D810SettingsPanelLiveHold), not from what the Agent does; the window's own code is the authority where the two differ.
//   live_open_pick_close_restart: open while Live runs, pick, close: Live is stopped for the panel and started again by the close.
//   live_capture_held_at_open: open while the record holds the capture: the panel does not stop Live by itself and says so; Live is stopped
//     by hand, the panel opens, and closing it leaves Live stopped and says why.
//   live_gave_up_on_a_camera_close_failure: open while Live runs, and a camera cannot be confirmed closed before Live has stopped: the panel is
//     given up (a cause other than the thirty seconds; the clock is not the harness's to move), and a later open is refused.
//   live_start_while_the_panel_stands (the window refuses; see the comment of the scene): the Live button pressed by hand while the panel stands.
//   live_start_clears_the_result: the Live button pressed by hand while a result stands and the panel does not: the result ends with the restart.
std::vector<Scenario> LiveScenes() {
    using Item = D810ChoiceItem;
    const auto B = D810Camera::B;
    constexpr int kTicks = LiveModel::kLiveTicks;
    std::vector<Scenario> all;
    {
        Scenario s;
        s.name = "live_open_pick_close_restart";
        s.live_at_start = LiveModel::State::Live;
        // Act 0: the open control stops Live (the window presses the Live button; the Agent sends StopLive) and the hold waits; after the third
        // tick Live is stopped and closed, the same tick reads both cameras (PendingTick: ReadNow), and the settle ends with the panel open.
        // Act 2: the close control gives Live back (the Live button's restart path; the Agent's StartLive); three ticks later Live runs.
        s.acts = {WithTicks(Press(Kind::OpenPanel, "open the panel while Live runs"), kTicks, true), PickValue(B, Item::Iso, 200),
            WithTicks(Press(Kind::ClosePanel, "close the panel"), kTicks, true)};
        s.wanted.block = "none";
        s.wanted.live_calls = std::vector<std::string>{"StopLive", "StartLive"};
        // wpd_settings_write_ui.hpp, the handler of the open control: `capture_status+=kLiveStopNotice` after the stop was taken, so the
        // window's line is the Live button's line and then the notice; the Agent's `notice` is the notice alone (SetNotice replaces).
        s.wanted.live_at = {{Pressed(0), "stopping"}, {Settled(0), "stopped"}, {Settled(1), "stopped"}, {Pressed(2), "starting"}, {Settled(2), "live"}};
        s.wanted.notice_at = {{Pressed(0), kLiveStopSaid}, {Settled(0), kPanelReadSaid}, {Pressed(2), kClosedWithOneSaid}, {Settled(2), kClosedWithOneSaid}};
        s.wanted.window_has_at = {{Pressed(0), kWindowStopLine + kLiveStopSaid}, {Settled(0), kPanelReadSaid},
            // The close control: the Live button's restart line, then a space and the line of the close (`capture_status+=press.text`).
            {Pressed(2), kWindowRestartLine + " " + kClosedWithOneSaid}};
        s.wanted.panel_at = {{Pressed(0), false}, {Settled(0), true}, {Settled(1), true}, {Pressed(2), false}, {Settled(2), false}};
        all.push_back(std::move(s));
    }
    {
        Scenario s;
        s.name = "live_capture_held_at_open";
        s.live_at_start = LiveModel::State::Live;
        // A record that holds the capture (an operation that ended with a mismatch, written with the shared formatters).
        s.setup = [](World& w) {
            D810WritePlan plan;
            plan.source = D810PlanSource::Chosen;
            w.memory.Append(FormatD810JournalPlan(1, "2000-01-01T00:00:00Z", plan));
            w.memory.Append(FormatD810JournalEnd(1, "2000-01-01T00:00:00Z", D810WriteVerdict::Mismatch, 0, "stopped"));
        };
        s.acts = {Press(Kind::OpenPanel, "open the panel while the capture is held"), WithTicks(Press(Kind::LiveStop, "stop Live by hand"), kTicks, true),
            Press(Kind::OpenPanel, "open the panel"), Press(Kind::ClosePanel, "close the panel")};
        s.wanted.block = "mismatch";
        s.wanted.live_calls = std::vector<std::string>{"StopLive"};
        // The shared PressOpen: held capture, Live runs: nothing is sent to Live and the line says to stop it first.
        s.wanted.notice_at = {{Settled(0), kHeldRefusalSaid}, {Settled(1), kHeldRefusalSaid}, {Settled(3), kClosedSaid + " " + kStaysHeldSaid}};
        s.wanted.notice_has_at = {{Settled(2), kPanelReadSaid}};
        s.wanted.live_at = {{Settled(0), "live"}, {Pressed(1), "stopping"}, {Settled(1), "stopped"}, {Settled(3), "stopped"}};
        // The Live button's own line stands where the settings write said nothing (PressLiveSession's stop branch).
        s.wanted.window_has_at = {{Settled(0), kHeldRefusalSaid}, {Settled(1), kWindowStopLine}, {Settled(3), kClosedSaid + " " + kStaysHeldSaid}};
        s.wanted.panel_at = {{Settled(0), false}, {Settled(1), false}, {Settled(2), true}, {Settled(3), false}};
        all.push_back(std::move(s));
    }
    {
        Scenario s;
        s.name = "live_gave_up_on_a_camera_close_failure";
        s.live_at_start = LiveModel::State::Live;
        // Act 1: a camera that something else had opened cannot be confirmed closed, while Live is still stopping for the panel (the first tick
        // after it is the one PendingTick gives up in); act 2 lets Live finish stopping; act 3 presses the open control again.
        s.acts = {WithTicks(Press(Kind::OpenPanel, "open the panel while Live runs"), 0, false),
            WithTicks(OnWorld("a camera cannot be confirmed closed", [](World& w) { w.close_unconfirmed.store(true); }), 1, false),
            IdleTicks(kTicks, "let Live finish stopping"), Press(Kind::OpenPanel, "open the panel again")};
        s.wanted.block = "none";
        s.wanted.close_failed = true;
        s.wanted.live_calls = std::vector<std::string>{"StopLive"};
        // The shared PendingTick: a failed close is a reason to give up that is not the time; the sentence is the one for the other reasons.
        s.wanted.notice_at = {{Settled(0), kLiveStopSaid}, {Settled(1), kGivenUpSaid}, {Settled(2), kGivenUpSaid}, {Settled(3), kCannotOpenSaid}};
        s.wanted.live_at = {{Settled(0), "stopping"}, {Settled(1), "stopping"}, {Settled(2), "stopped"}, {Settled(3), "stopped"}};
        s.wanted.window_has_at = {{Settled(0), kWindowStopLine + kLiveStopSaid}, {Settled(1), kGivenUpSaid}, {Settled(3), kCannotOpenSaid}};
        s.wanted.panel_at = {{Settled(1), false}, {Settled(2), false}, {Settled(3), false}};
        all.push_back(std::move(s));
    }
    {
        // THE DIVERGENCE (this scene goes red on the Agent as it is). The window refuses to restart Live while the panel stands: its Live button
        // can be pressed only when CanRestartPreview(), which has `!PanelHoldsLive()` (wpd_dual_preview_ui.hpp; the panel "stands where the Live
        // area was: Live is not restarted by hand while it is open (closing it is the way out)"), and PressLiveSession checks the same. So the
        // press changes nothing: no start is sent, the panel stays, and the window's line is not touched. The Agent takes the StartLive press while
        // the panel stands (its press table says StartLive is allowed whenever the cameras are stopped, and the session's Press has no check
        // for the panel), starts Live and ends the panel (ClearSettingsView). The window is the authority; this is written from it.
        Scenario s;
        s.name = "live_start_while_the_panel_stands";
        s.acts = {Press(Kind::OpenPanel, "open the panel"), WithTicks(Press(Kind::LiveStart, "press the Live button by hand while the panel stands"), kTicks, true)};
        s.wanted.block = "none";
        s.wanted.live_calls = std::vector<std::string>{};
        s.wanted.notice_at = {{Settled(0), kPanelReadSaid}, {Settled(1), kPanelReadSaid}};
        s.wanted.live_at = {{Settled(0), "stopped"}, {Pressed(1), "stopped"}, {Settled(1), "stopped"}};
        s.wanted.window_has_at = {{Settled(1), kPanelReadSaid}};
        s.wanted.panel_at = {{Settled(0), true}, {Pressed(1), true}, {Settled(1), true}};
        all.push_back(std::move(s));
    }
    {
        // The Live button pressed by hand with Live stopped and no panel: a restart (CanRestartPreview), which first discards the view
        // (DiscardSettingsView). The result of the reread ends with it, on both sides.
        Scenario s;
        s.name = "live_start_clears_the_result";
        s.acts = {Press(Kind::Reread, "reread"), WithTicks(Press(Kind::LiveStart, "press the Live button by hand"), kTicks, true)};
        s.wanted.block = "none";
        s.wanted.live_calls = std::vector<std::string>{"StartLive"};
        s.wanted.view_at = {{Settled(0), true}, {Pressed(1), false}, {Settled(1), false}};
        s.wanted.live_at = {{Settled(0), "stopped"}, {Pressed(1), "starting"}, {Settled(1), "live"}};
        s.wanted.window_has_at = {{Pressed(1), kWindowRestartLine}};
        s.wanted.panel_at = {{Settled(0), false}, {Settled(1), false}};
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
    // The window's capture_status (the whole line: the Live button's own line, and what the settings write put after it or in its place).
    std::wstring status;
    // What the settings write itself said last: the line the Agent's `notice` is. It is `status` where the window assigns a sentence of the
    // settings write, and only the sentence that the settings write added where the window adds to the line of the Live button.
    std::wstring own_line;
    std::vector<std::string> log;
    std::unique_ptr<D810SettingsWriteScreen> screen;
    D810SettingsPanelLiveHold::Clock::time_point now{};
    // The window's count of idle ticks (settings_write_refresh_ticks) and its close wait (settings_write_close_wait), and whether it was asked
    // to close (`closing`).
    unsigned refresh_ticks{};
    D810SettingsCloseWait close_wait;
    bool closing{};
    // The Live of the cameras, as this host sees it (the window's sessions: preview_joined is "stopped", CanFocus of both is "live").
    LiveModel live;

    explicit DevHost(World& w, LiveModel::State live_at_start = LiveModel::State::Stopped): world(w) {
        live.Force(live_at_start);
        // No capture runs or failed; no other read runs; the window is not closing (host.capture_running, capture_failed, other_read_busy and
        // closing stay false). The rest of the conditions follow the Live model and the screen (UpdateHost).
        D810SettingsWriteScreen::Options options;
        options.log = [this](const std::string& line) { log.push_back(line); };
        options.now = [] { return std::string("2000-01-01T00:00:00Z"); };
        screen = std::make_unique<D810SettingsWriteScreen>(*world.controller, [this] { return std::make_unique<TapAccess>(world); }, options);
        UpdateHost();
        // InstallSettingsWriteHost (wpd_settings_write_ui.hpp:123): a block left by an earlier run holds capture from the start and the line says why;
        // with none, nothing is said (the screen's own status line is empty at its start, and the window's first line is the preview's own hint of its
        // capture buttons, which the settings write has no part in).
        const auto& first = screen->Status();
        if (!first.capture_allowed) Say(D810CaptureBlockText(first.block, first.chosen_history, first.history_damaged));
    }
    // The window assigns a sentence of the settings write to its line.
    void Say(std::wstring text) {
        status = text;
        own_line = std::move(text);
    }
    // The conditions of SettingsHostNow (wpd_settings_write_ui.hpp), read now. `shown`: preview_joined && !closing (both sessions stopped and
    // joined); `live_stoppable`: both sessions run and answer; `live_stopped_and_closed`: LiveStoppedAndClosed; `ready`: CanReadSettings (nothing
    // else holds the cameras, no camera failed to close, both sessions stopped and closed).
    void UpdateHost() {
        // A camera that something other than the screen's own operation had opened could not be confirmed closed: the window learns it from
        // the stage A read (settings_close_failed), and never forgets it.
        if (world.close_unconfirmed.load()) host.close_failed = true;
        host.shown = live.Stopped() && !closing;
        host.live_stoppable = live.Running() && !closing;
        host.live_stopped_and_closed = live.Stopped();
        host.ready = live.Stopped() && !screen->Busy() && !host.close_failed;
    }
    // The press of the Live button (wpd_dual_preview_session.hpp, PressLiveSession): refused while a read of the settings runs; a restart when
    // CanRestartPreview (no read, no failed close, no panel standing, Live stopped and closed), after the settings view was discarded; a stop
    // when both sessions run. The restart and the stop are the Live model's. A press the window does nothing for does nothing.
    void PressLiveButton() {
        UpdateHost();
        if (screen->Busy()) {
            log.push_back("ui_live_restart_refused=1 settings_read_in_progress=1");
            return;
        }
        const bool can_restart = !host.close_failed && !screen->PanelOpen() && live.Stopped();
        if (can_restart) {
            // DiscardSettingsView: the panel's hold on Live and the confirmation or the panel end (a restart of Live ends them).
            hold.Clear();
            screen->ClearView();
            live.Start();
            status = L"ライブビューを再開しています。撮影・AFの自動実行はありません。";
            ++live_restarts;
        } else if (live.Running()) {
            if (live.Stop()) ++live_stops;
            status = L"両台のライブビューを停止・切断しています…";
        }
    }
    // The window's manual_preview_restarts and manual_preview_stops.
    unsigned live_restarts{}, live_stops{};

    void Tick() {
        live.Tick(); // the Live sessions close and open meanwhile
        if (closing) screen->Stop(); // Only set. The worker ends and closes its camera.
        if (screen->Poll()) {
            Say(screen->StatusLine());
            if (screen->CloseFailed()) host.close_failed = true;
        } else if (!screen->Busy() && ++refresh_ticks >= 40U) {
            // SettingsWriteTimer (wpd_settings_write_ui.hpp:462): an idle screen reads the record again at its fortieth idle tick.
            refresh_ticks = 0;
            screen->Refresh();
        }
        UpdateHost();
        const bool ready = host.ready;
        const auto pending = hold.PendingTick(*screen, host, now);
        if (pending.step == D810SettingsPanelLiveHold::PendingStep::GaveUp) {
            Say(pending.text);
            log.push_back(pending.log);
        } else if (pending.step == D810SettingsPanelLiveHold::PendingStep::ReadNow) {
            screen->RequestPanelOpen(ready);
            Say(screen->OfferText(ready));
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
    // The window asked to close (wpd_dual_preview_ui.hpp:2226 and SettingsWriteHoldsWindow): `closing` is set, every tick stops the screen first and
    // takes a finished result, and the window stays while the screen is busy, by the shared close wait asked once for each tick with the clock. The
    // window's own sentences of the wait (its status line and title) have no place here; the line a wait that is too long logs is kept in `log`.
    void Close() {
        closing = true;
        host.closing = true;
        for (int i = 0; i < 4000; ++i) {
            const auto step = close_wait.Hold(screen->Busy(), D810SettingsCloseWait::Clock::now());
            if (!step.log.empty()) log.push_back(step.log);
            if (!step.holds) return;
            Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        Expect(false, "the screen's worker did not end after the window asked to close");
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
                Say(s.OfferText(ready));
            } else if (press.action == D810SettingsPanelLiveHold::OpenAction::StopLive) {
                // The window presses the Live button (the stop path of PressLiveSession); when that stop was taken it tells the hold, adds the
                // notice to the line the Live button said, and logs (wpd_settings_write_ui.hpp, the handler of the open control).
                const auto stops_before = live_stops;
                PressLiveButton();
                if (live_stops == stops_before + 1U) {
                    hold.LiveStopTaken(now);
                    status += D810SettingsPanelLiveHold::kLiveStopNotice;
                    own_line = D810SettingsPanelLiveHold::kLiveStopNotice;
                    log.push_back(D810SettingsPanelLiveHold::kLiveStopLog);
                }
            } else {
                Say(press.text);
            }
            break;
        }
        case Kind::OpenPanelTwice: {
            // Two presses of the open control with no tick between: the second one is made while the screen's worker of the first still stands
            // (Busy() holds until Poll takes it), so the host is not ready at its head.
            Act once = act;
            once.kind = Kind::OpenPanel;
            PressAct(once, picks);
            PressAct(once, picks);
            break;
        }
        case Kind::ClosePanel: {
            const auto press = hold.PressClose(s, host);
            if (press.action == D810SettingsPanelLiveHold::CloseAction::RestartLive) {
                // The panel stopped Live and took its place: it is logged, Live starts again by the Live button's own path (the restart branch of
                // PressLiveSession), and then the line of the close is added to the line the Live button said.
                log.push_back(press.log);
                PressLiveButton();
                status += press.text;
                own_line = press.said;
            } else if (press.action == D810SettingsPanelLiveHold::CloseAction::LiveStays) Say(press.text);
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
            Say(s.PanelSummaryText());
            break;
        }
        case Kind::PickSameAsA: {
            const bool accepted = s.PanelPickSameAsA(act.item);
            picks.push_back(std::string("same as A ") + D810WriteItemOf(D810ChoiceWriteItem(act.item)).name + " accepted=" + std::to_string(accepted));
            Say(s.PanelSummaryText());
            break;
        }
        case Kind::CancelPicks: {
            const auto dropped = s.PanelCancelAll();
            Say(D810PanelCancelText(dropped, s));
            break;
        }
        case Kind::WriteChosen:
            if (s.RequestChosen(ready)) Say(s.OfferText(ready));
            else Say(s.ChosenOfferText(ready));
            break;
        case Kind::Copy:
            s.RequestCopy(ready);
            Say(s.OfferText(ready));
            break;
        case Kind::Confirm:
            // The confirm button is pressable only while a confirmation stands drawn whole (SettingsWriteConfirmPressable; this host draws it whole).
            // With none standing the handler (wpd_settings_write_ui.hpp:383-392) calls nothing of the screen's and says the shared
            // D810StatusOrOfferText line; with one standing it asks the screen to confirm it.
            if (!s.ConfirmationShown()) Say(D810StatusOrOfferText(s, ready));
            else if (s.ConfirmShownPlan(ready)) Say(D810ConfirmStartedText(s, ready));
            else Say(D810StatusOrOfferText(s, ready));
            break;
        case Kind::Discard:
            s.DiscardPlan();
            Say(s.StatusLine());
            break;
        case Kind::Reread:
            if (s.PanelOpen() ? s.RequestPanelReread(ready) : s.RequestReread(ready)) Say(s.OfferText(ready));
            break;
        case Kind::World:
            act.world(world);
            break;
        case Kind::Idle:
            break;
        case Kind::LiveStart:
            // The Live button of the window, pressed by hand while both sessions are stopped: a restart, unless something stands in the way
            // (CanRestartPreview: among others, the panel standing).
            Expect(live.Stopped(), "the Live start press is made while both sessions are stopped (" + act.label + ")");
            PressLiveButton();
            break;
        case Kind::LiveStop:
            Expect(live.Running(), "the Live stop press is made while both sessions run (" + act.label + ")");
            PressLiveButton();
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
        // What the settings write said (the Agent has no line of the Live button; the window's whole line is kept apart, in window_lines).
        said.notice = Utf8(own_line);
        said.live = live.Name();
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
        DevHost dev(world, scenario.live_at_start);
        out.frames.push_back(dev.Capture("start"));
        out.window_lines.push_back(Utf8(dev.status));
        for (std::size_t i = 0; i < scenario.acts.size(); ++i) {
            const auto& act = scenario.acts[i];
            const auto name = std::to_string(i) + " " + act.label;
            dev.PressAct(act, out.picks);
            out.frames.push_back(dev.Capture(name + " / pressed"));
            out.window_lines.push_back(Utf8(dev.status));
            for (int tick = 0; tick < act.ticks; ++tick) dev.Tick();
            if (act.settle) dev.Settle();
            out.frames.push_back(dev.Capture(name + " / settled"));
            out.window_lines.push_back(Utf8(dev.status));
            out.block_trail.push_back(RecordStateOf(world).block);
            if (act.kind == Kind::Confirm) {
                if (dev.screen->View()) out.result_title = Utf8(dev.screen->View()->title);
                out.block_after_run = D810CaptureBlockToken(world.controller->Block());
            }
        }
        // The screen's own close failure, or the camera that something else had opened and could not be confirmed closed (UpdateHost).
        dev.UpdateHost();
        out.close_failed = dev.screen->CloseFailed() || dev.host.close_failed;
        out.capture_held = !dev.screen->Status().capture_allowed;
        out.live_calls = dev.live.Calls();
        dev.Close();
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

// The boundary of the settings write that the session is given, built over this scene's world by the product's own entrance
// (MakeWpdAgentSettingsWriteOver, src/phase0/wpd_agent_settings_write.cpp): the world's record (world.Journal(), which the development side's
// controller reads too), the world's access (MakeTapAccess(world), one for each worker of the screen), an end of life that outlasts the scene,
// a parent that is alive, and a log that the world keeps. The product's factory (MakeWpdAgentSettingsWrite) is not called: it opens the record in
// the real settings folder and finds the real cameras. The one thing of the factory's that the scenes need is the extra it hands over: a camera
// that the Agent itself opened outside the screen's operation and could not confirm closed (World::close_unconfirmed). The world outlives the
// boundary in every caller (the host that holds the boundary is destroyed first).
WpdAgentSettingsWriteBoundary MakeOperatorBoundary(World& world) {
    WpdAgentSettingsWriteExtras extras;
    extras.camera_close_unconfirmed = [&world] { return world.close_unconfirmed.load(); };
    auto boundary = MakeWpdAgentSettingsWriteOver(world.Journal(), [&world] { return MakeTapAccess(world); },
        std::chrono::steady_clock::now() + std::chrono::hours(24), [] { return true; }, [&world](std::string_view line) { world.AgentSays(line); },
        std::move(extras));
    Expect(boundary.supported(), "the product's boundary over the world's record and access has every function");
    return boundary;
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

// Stage 2 of the Agent without cameras: the Live of the two cameras is the model that the scene gives (LiveModel: the same one that the
// window's host of DevHost has). A stop or a start that the session sends is taken as the model takes it, and ticks with the session. Nothing
// is sent to a camera by it.
class ModelStage2 final {
public:
    explicit ModelStage2(LiveModel& live) : live_(live) {}
    std::vector<std::string> RegisteredAliases() { return kHostAliases; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}, {WpdAgentV2StepSize::Pixel, "1 px"}}; }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        const bool running = live_.Running();
        const bool stopped = live_.Stopped();
        WpdAgentV2StatePayload state;
        for (const auto& alias : kHostAliases) {
            WpdAgentCameraStatus camera;
            camera.alias = alias;
            switch (live_.state()) {
            case LiveModel::State::Stopped: camera.state = WpdAgentCameraState::Stopped; break;
            case LiveModel::State::Starting: camera.state = WpdAgentCameraState::Starting; break;
            case LiveModel::State::Live: camera.state = WpdAgentCameraState::Live; break;
            case LiveModel::State::Stopping: camera.state = WpdAgentCameraState::Stopping; break;
            }
            state.cameras.push_back(camera);
            state.level.push_back({alias, "カメラ", WpdAgentV2LevelMark::None, "水準器"});
        }
        // A start is allowed only while both are stopped and closed, a stop and a step only while both run: a press that cannot be taken says why.
        state.presses = {{WpdAgentV2Press::StartLive, stopped, stopped ? "" : "ライブを開始できません"},
            {WpdAgentV2Press::StopLive, running, running ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, running, running ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.step_cameras = {{"CAM-B", "右の映像"}};
        return state;
    }
    bool Press(const WpdAgentV2Request& request) {
        if (request.press == WpdAgentV2Press::StartLive) return live_.Start();
        if (request.press == WpdAgentV2Press::StopLive) return live_.Stop();
        return false;
    }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string&) { return WpdAgentV2Rejection::LiveViewFrameUnavailable; }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() { return WpdAgentV2Rejection::CompositeFrameUnavailable; }
    void Tick() { live_.Tick(); }
    void RequestStop() {}
    void StopAndClose() {}

private:
    LiveModel& live_;
};

// The wire's field of the second part of the status line (`stopNotice`): the sentence that says why the capture is held, empty when the answer
// carries none. `notice` is the first part (StatusLineWithoutStop()) and this is the second (StatusLineStop()).
std::string StopNoticeOf(const WpdAgentV3CameraSettings& settings) {
    return settings.stop_notice;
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

// What the operator sees in one cameraSettings answer, in the fields of Said and in the order the development side writes them. `live` is the
// state of the Live model of the host (LiveModel::Name); the answer itself does not carry it.
Said FrameOf(const WpdAgentV3CameraSettings& settings, const std::string& frame, const std::string& live = {}) {
    using Control = WpdAgentV3CameraSettingsControl;
    Said said;
    said.frame = frame;
    said.live = live;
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
    // The operator app puts one sentence of its own in front of the offer exactly when the control that closes the panel is sent as pressable (shown
    // and enabled, as the operator app reads a control): the reason that the control 「撮影の準備に戻る」 gives (the development window has no such
    // control). It is written out here by hand; the comparison with the window reads the offer without it, and it must stand exactly then and in no
    // other frame. LeaveHoldFollowsTheControl asks the boundary for the frames that no scene reaches (a control that is hidden or disabled).
    const bool leave_expected = settings.panel && !settings.busy && settings.step == WpdAgentV3CameraSettingsStep::Idle &&
        button(Control::ClosePanel).state.shown && button(Control::ClosePanel).state.enabled;
    const std::string leave = "撮影の準備に戻るには、先に「" + button(Control::ClosePanel).label + "」を押してください。 ";
    said.offer = settings.offer;
    if (leave_expected) {
        const bool led = settings.offer.rfind(leave, 0) == 0;
        Expect(led, "the offer of frame [" + frame + "] starts with the sentence of the control that returns to the preparation (the panel stands and can be closed)");
        if (led) said.offer = settings.offer.substr(leave.size());
    } else {
        Expect(!Has(settings.offer, "撮影の準備に戻る"), "the offer of frame [" + frame + "] does not speak of the return to the preparation (the panel cannot be closed there)");
    }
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

// The real v3 dispatcher and session over the boundary of the Agent, in a record store root of its own.
class OperatorHost {
public:
    using Stage3 = WpdAgentStage3Boundaries<ModelStage2>;
    using HostSession = WpdCameraAgentV3Session<ModelStage2>;
    using HostDispatcher = WpdCameraAgentV3Dispatcher<HostSession>;
    struct Reply {
        bool success{};
        // The name of the refusal's code (a press code, or the code of a request that was refused as a whole); empty when taken.
        std::string code;
    };

    explicit OperatorHost(WpdAgentSettingsWriteBoundary boundary, LiveModel::State live_at_start = LiveModel::State::Stopped) : boundary_(boundary) {
        live_.Force(live_at_start);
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
    // The Live button pressed from outside the settings screen: the StartLive or StopLive press (the operator app's own button).
    Reply LivePress(WpdAgentV3Press press) {
        WpdAgentV3Request request;
        request.request_id = "agreement-live";
        request.operation = WpdAgentV3Operation::Press;
        request.press = press;
        request.press_id = NextPressId();
        return Send(request);
    }
    // The Live of the two cameras that the session is given (the same model as the development side's host has).
    LiveModel& Live() { return live_; }
    // A request as it was built, whatever it is (the press id is not touched).
    Reply Send(const WpdAgentV3Request& request) {
        const auto parsed = ParseWpdAgentV3Response(dispatcher_->Handle(BuildWpdAgentV3Request(request)),
            WpdAgentV3ResponseExpectation::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request)));
        if (!parsed.ok) throw std::runtime_error("the press answer is not valid");
        Reply reply;
        reply.success = parsed.response.success;
        if (!reply.success) {
            if (const auto* refusal = std::get_if<WpdAgentV3RefusalPayload>(&parsed.response.payload); refusal != nullptr && refusal->code) reply.code = std::string(WpdAgentV3PressCodeName(*refusal->code));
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
    // The boundary's own wait for its worker to end and its cameras to close (what the session's close calls), asked directly. One caller at a
    // time, as the boundary is used: nothing else runs on the session meanwhile.
    bool WaitClosed(std::chrono::milliseconds budget) { return boundary_.wait_closed(budget); }

    // The session's own view of the capture, once Live runs again: the code its capture press is refused with, or "allowed".
    std::string CaptureRefusal() {
        // The hold of a new record root is released with Live stopped, and the capture is asked about with Live running; the model is put back
        // as it was (the harness's own way, no call kept).
        const auto at_the_end = live_.state();
        live_.Force(LiveModel::State::Stopped);
        AcknowledgeHolds();
        live_.Force(LiveModel::State::Live);
        const auto state = StateOf();
        live_.Force(at_the_end);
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
    LiveModel live_;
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
    case Kind::OpenPanel:
    case Kind::OpenPanelTwice: request.settings_action = Action::OpenPanel; break;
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
    case Kind::World:
    case Kind::Idle:
    case Kind::LiveStart:
    case Kind::LiveStop: break;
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

Outcome RunOperator(const Scenario& scenario) {
    World world(scenario.journal_appends_ok);
    if (scenario.setup) scenario.setup(world);
    Outcome out;
    out.origin = "operator";
    out.scenario = scenario.name;
    {
        OperatorHost host(MakeOperatorBoundary(world), scenario.live_at_start);
        out.frames.push_back(FrameOf(host.Query(), "start", host.Live().Name()));
        for (std::size_t i = 0; i < scenario.acts.size(); ++i) {
            const auto& act = scenario.acts[i];
            const auto name = std::to_string(i) + " " + act.label;
            if (act.kind == Kind::World) {
                act.world(world);
            } else if (act.kind == Kind::Idle) {
                // No press: the ticks below are all there is.
            } else if (act.kind == Kind::LiveStart) {
                // The operator app's Live button, pressed by hand while both sessions are stopped.
                (void)host.LivePress(WpdAgentV3Press::StartLive);
            } else if (act.kind == Kind::LiveStop) {
                (void)host.LivePress(WpdAgentV3Press::StopLive);
            } else if (act.kind == Kind::OpenPanelTwice) {
                // The same request twice with nothing between: the second meets the read the first one started.
                const auto request = RequestFor(act, host.Query());
                (void)host.Press(request);
                (void)host.Press(request);
            } else {
                const auto seen = host.Query();
                const auto request = RequestFor(act, seen);
                const auto reply = host.Press(request);
                if (act.kind == Kind::Pick || act.kind == Kind::PickSameAsA) out.picks.push_back(PickLine(act, seen, request, reply.success));
            }
            out.frames.push_back(FrameOf(host.Query(), name + " / pressed", host.Live().Name()));
            for (int tick = 0; tick < act.ticks; ++tick) host.Tick();
            if (act.settle) host.Settle();
            const auto settled = host.Query();
            out.frames.push_back(FrameOf(settled, name + " / settled", host.Live().Name()));
            out.block_trail.push_back(RecordStateOf(world).block);
            if (act.kind == Kind::Confirm) {
                if (settled.view) out.result_title = settled.view->title;
                out.block_after_run = out.block_trail.back();
            }
        }
        out.capture_held = host.Query().capture_held;
        out.live_calls = host.Live().Calls();
        out.capture_refusal = host.CaptureRefusal();
        out.close_failed = host.CloseFailed();
        (void)host.Shutdown();
    }
    TakeWorld(world, out);
    out.block = RecordStateOf(world).block;
    if (out.block_after_run.empty()) out.block_after_run = out.block;
    // The Agent is made again over the same record: the block is still held, and the session still refuses the capture for it.
    {
        OperatorHost rebuilt(MakeOperatorBoundary(world));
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
                 DiffLines(where + " panel", x.panel, y.panel), DiffLines(where + " drop-downs", x.cells, y.cells), DiffLines(where + " view", x.view, y.view),
                 DiffText(where + " Live", x.live, y.live)})
            if (!found.empty()) return found;
    }
    for (const auto& found : {DiffLines("picks", a.picks, b.picks), DiffLines("what was sent to Live", a.live_calls, b.live_calls),
             DiffText("result title", a.result_title, b.result_title), DiffLines("tape", a.tape, b.tape),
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

// A scene that failed a check says what its run left behind, once for each scene and side, so that a red run shows what reached the two bodies
// and in which order without another run: the opens, the closes and the write begins from the tape, each write's code with the value that body
// held afterwards, and the five table codes of each body at the end. Only the synthetic bodies' own codes and numbers are written. A scene whose
// checks all passed writes nothing. `failures_before` is the count of failed checks when the scene's checks began.
void ExplainFailedScene(const Outcome& out, int failures_before) {
    if (failures == failures_before) return;
    static std::set<std::string> explained;
    if (!explained.insert(out.origin + "/" + out.scenario).second) return;
    const auto held_of = [&](std::size_t side, unsigned code) {
        const auto held = out.final_values[side].find(static_cast<std::uint16_t>(code));
        return held == out.final_values[side].end() ? std::string("?") : std::to_string(held->second);
    };
    std::string writes;
    for (const auto& begin : BeginsOf(out)) {
        const std::size_t side = begin[0] == 'A' ? 0U : 1U;
        writes += (writes.empty() ? "" : ", ") + begin + " (held afterwards: " + held_of(side, static_cast<unsigned>(std::stoul(begin.substr(2, 4), nullptr, 16))) + ")";
    }
    std::string tape;
    for (const auto& entry : out.tape)
        if (entry.rfind("open ", 0) == 0 || entry.rfind("close ", 0) == 0 || entry.find(" 1016(") != std::string::npos) tape += (tape.empty() ? "" : ", ") + entry;
    std::string bodies;
    for (std::size_t side = 0; side < 2; ++side) {
        bodies += side == 0 ? " CAM-A{" : " CAM-B{";
        bool first = true;
        for (const unsigned code : {0x500fU, 0x500dU, 0x5007U, 0x5005U, 0x500bU}) {
            bodies += (first ? "" : " ") + Hex4(code) + "=" + held_of(side, code);
            first = false;
        }
        bodies += "}";
    }
    std::cerr << "NOTE " << out.origin << " " << out.scenario << ": the writes that reached the bodies, in order: [" << writes << "]\n"
              << "NOTE " << out.origin << " " << out.scenario << ": opens, closes and write begins in order: [" << tape << "]\n"
              << "NOTE " << out.origin << " " << out.scenario << ": the bodies at the end:" << bodies << "\n";
}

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

const std::vector<Outcome>& LiveOutcomes() {
    static const std::vector<Outcome> outcomes = [] {
        std::vector<Outcome> all;
        for (const auto& scenario : LiveScenes()) all.push_back(RunDev(scenario));
        return all;
    }();
    return outcomes;
}

// What the frames of a side say, against what the scene wrote down by hand (the fields of Wanted that name a frame, the calls sent to Live,
// the failed close). `out` is either side's Outcome: the window's own line is checked only where the side has one (the development side).
void CheckWantedFrames(const Scenario& scene, const Outcome& out) {
    const auto& want = scene.wanted;
    const auto where = scene.name + " (" + out.origin + ")";
    const auto frame_of = [&](std::size_t number) -> const Said* { return number < out.frames.size() ? &out.frames[number] : nullptr; };
    const auto name_of = [&](std::size_t number) { return number < out.frames.size() ? out.frames[number].frame : std::string("no such frame"); };
    for (const auto& [number, text] : want.notice_at) {
        const auto* frame = frame_of(number);
        Expect(frame && frame->notice == text, where + ": the sentence at frame " + std::to_string(number) + " (" + name_of(number) + ") is [" + text + "] (is [" + (frame ? frame->notice : std::string("no such frame")) + "])");
    }
    for (const auto& [number, part] : want.notice_has_at) {
        const auto* frame = frame_of(number);
        Expect(frame && Has(frame->notice, part), where + ": the sentence at frame " + std::to_string(number) + " (" + name_of(number) + ") has [" + part + "] (is [" + (frame ? frame->notice : std::string("no such frame")) + "])");
    }
    for (const auto& [number, part] : want.view_has_at) {
        const auto* frame = frame_of(number);
        const bool there = frame && Has(JoinLines(frame->view), part);
        Expect(there, where + ": the confirmation or result at frame " + std::to_string(number) + " (" + name_of(number) + ") has [" + part + "]");
    }
    for (const auto& [number, part] : want.view_lacks_at) {
        const auto* frame = frame_of(number);
        Expect(frame && !Has(JoinLines(frame->view), part), where + ": the confirmation or result at frame " + std::to_string(number) + " (" + name_of(number) + ") does not have [" + part + "]");
    }
    for (const auto& [number, state] : want.live_at) {
        const auto* frame = frame_of(number);
        Expect(frame && frame->live == state, where + ": Live at frame " + std::to_string(number) + " (" + name_of(number) + ") is " + state + " (is " + (frame ? frame->live : std::string("no such frame")) + ")");
    }
    for (const auto& [number, stands] : want.panel_at) {
        const auto* frame = frame_of(number);
        Expect(frame && frame->panel.empty() == !stands, where + ": the panel " + (stands ? "stands" : "does not stand") + " at frame " + std::to_string(number) + " (" + name_of(number) + ")");
    }
    for (const auto& [number, stands] : want.view_at) {
        const auto* frame = frame_of(number);
        Expect(frame && frame->view.empty() == !stands, where + ": a confirmation or a result " + (stands ? "stands" : "does not stand") + " at frame " + std::to_string(number) + " (" + name_of(number) + ")");
    }
    if (!out.window_lines.empty()) {
        for (const auto& [number, part] : want.window_has_at) {
            const bool there = number < out.window_lines.size();
            Expect(there && Has(out.window_lines[number], part), where + ": the window's line at frame " + std::to_string(number) + " (" + name_of(number) + ") has [" + part + "] (is [" + (there ? out.window_lines[number] : std::string("no such frame")) + "])");
        }
    }
    if (want.live_calls) {
        const auto join = [](const std::vector<std::string>& calls) {
            std::string text;
            for (const auto& call : calls) text += (text.empty() ? "" : ", ") + call;
            return "[" + text + "]";
        };
        Expect(out.live_calls == *want.live_calls, where + ": what was sent to Live, in order, is " + join(*want.live_calls) + " (is " + join(out.live_calls) + ")");
    }
    if (want.close_failed) Expect(out.close_failed == *want.close_failed, where + ": the close failure is " + std::to_string(*want.close_failed) + " (is " + std::to_string(out.close_failed) + ")");
}

// What the development side did and left, against the scene's own expectations (Wanted). The frames of the scene are checked by
// CheckWantedFrames; this is what the bodies and the record were left with.
void CheckSceneOutcome(const Scenario& scene, const Outcome& out) {
    const int failures_before = failures;
    const auto& want = scene.wanted;
    const auto name = scene.name;
    Expect(BeginsOf(out) == want.begins, name + ": the writes that reached the bodies, in order");
    if (want.block) Expect(out.block_after_run == *want.block, name + ": the capture block after the run is " + *want.block + " (is " + out.block_after_run + ")");
    for (const auto& [act, block] : want.block_at) {
        const bool there = act < out.block_trail.size();
        Expect(there && out.block_trail[act] == block, name + ": the capture block after press " + std::to_string(act) + " is " + block + " (is " + (there ? out.block_trail[act] : std::string("not taken")) + ")");
    }
    for (const auto act : want.confirmation_at) {
        // The frames: the start, then the pressed and the settled frame of each press.
        const auto frame = Settled(act);
        const bool there = frame < out.frames.size();
        Expect(there && !out.frames[frame].view.empty() && out.frames[frame].view.front() == "confirmation", name + ": a confirmation stands after press " + std::to_string(act));
    }
    Expect(out.block_after_restart == out.block, name + ": a controller made again over the same record holds the same block");
    Expect(out.capture_held == (out.block != "none") && out.capture_held_after_restart == out.capture_held, name + ": the screen holds the capture exactly while a block is held, also after a restart");
    for (const auto& [code, value] : want.a_values) Expect(out.final_values[0].count(code) && out.final_values[0].at(code) == value, name + ": CAM-A holds the expected value of " + Hex4(code));
    for (const auto& [code, value] : want.b_values) Expect(out.final_values[1].count(code) && out.final_values[1].at(code) == value, name + ": CAM-B holds the expected value of " + Hex4(code));
    Expect(out.forbidden == 0 && !out.overlap, name + ": no forbidden request reached a body and no two cameras were open at once");
    CheckWantedFrames(scene, out);
    ExplainFailedScene(out, failures_before);
}

// Design 5(b) on the development side, past the scenes of Scenarios(): the block after the presses the scenes name (released by the planned values, kept by an
// item that cannot be read), the confirmation that a fixing plan is offered while a mismatch holds, and what the bodies were left with.
// The expectations are in FollowUps(), written from the rules of the controller.
void DevFollowUps() {
    const auto scenarios = FollowUps();
    const auto& outcomes = FollowUpOutcomes();
    Expect(scenarios.size() == outcomes.size() && scenarios.size() == 5, "follow-ups: the catalog has its five scenes");
    for (std::size_t i = 0; i < scenarios.size() && i < outcomes.size(); ++i) CheckSceneOutcome(scenarios[i], outcomes[i]);
}

// The Live scenes on the development side (#416, ADR-0050 (g)): the window's host with its Live, written out in DevHost from the window's
// code; the expectations are in LiveScenes(), written from the window's code and the shared decision.
void DevLiveScenes() {
    const auto scenarios = LiveScenes();
    const auto& outcomes = LiveOutcomes();
    Expect(scenarios.size() == outcomes.size() && scenarios.size() == 5, "Live scenes: the catalog has its five scenes");
    for (std::size_t i = 0; i < scenarios.size() && i < outcomes.size(); ++i) CheckSceneOutcome(scenarios[i], outcomes[i]);
}

// Design 5(b), the scenes, and 5(a) item 7 (the copy): what the development side does and says. The expectations are in Scenarios(),
// written from the rules of the write.
void DevScenes() {
    const auto scenarios = Scenarios();
    const auto& outcomes = DevOutcomes();
    Expect(scenarios.size() == outcomes.size() && scenarios.size() == 15, "the catalog has its fifteen scenes");
    for (std::size_t i = 0; i < scenarios.size() && i < outcomes.size(); ++i) {
        const int failures_before = failures;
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
        ExplainFailedScene(out, failures_before);
    }
}

// The rules of the write, as checks of what reached the bodies and of the record, over every scene.
void DevRules() {
    const auto& outcomes = DevOutcomes();
    for (const auto& out : outcomes) {
        const int failures_before = failures;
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
        // The picks named entries by place (design: never values). A "same as A" control belongs to one item and carries no camera, entry or value
        // (wpd_settings_write_ui.hpp, the handler of kPanelSameBaseId: PanelPickSameAsA(item) and the log of the item and whether it was taken), so
        // its line is the item and whether the press was taken, and nothing else.
        for (const auto& pick : out.picks) {
            if (pick.rfind("same as A ", 0) == 0) {
                bool shaped = false;
                for (std::size_t item = 0; item < kD810ChoiceItemCount; ++item)
                    shaped = shaped || pick == "same as A " + ItemName(item) + " accepted=0" || pick == "same as A " + ItemName(item) + " accepted=1";
                Expect(shaped, name + ": a same-as-A press names its item and whether it was taken, and no entry or value (is: " + pick + ")");
            } else {
                Expect(pick.rfind("pick ", 0) == 0 && Has(pick, "entry="), name + ": a pick names an entry");
            }
        }
        ExplainFailedScene(out, failures_before);
    }
    // The failure scenes stop at the failing item, to both cameras: nothing after it, however much was planned.
    for (const auto& out : outcomes)
        if (out.scenario == "readback_differs" || out.scenario == "readback_unreadable" || out.scenario == "transfer_fails_after_send") {
            const int failures_before = failures;
            Expect(BeginsOf(out) == std::vector<std::string>{"B 500f"}, out.scenario + ": after the first item failed, nothing more was sent to either camera");
            ExplainFailedScene(out, failures_before);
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
// The source without its comments (a comment names the same words as the code does).
std::string WithoutComments(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        if (text.compare(i, 2, "//") == 0) {
            while (i < text.size() && text[i] != '\n') ++i;
        } else if (text.compare(i, 2, "/*") == 0) {
            const auto end = text.find("*/", i + 2);
            i = end == std::string::npos ? text.size() : end + 2;
        } else {
            out += text[i++];
        }
    }
    return out;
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
    // Without the comments: code that was removed and is still named in a comment must not keep a pin green.
    const auto flat = WithoutSpaces(WithoutComments(text));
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
    // The facts that DevHost follows where the Agent could differ (each is the window's, read here so that DevHost stays the window's):
    // the first line (a block left by an earlier run says why, and nothing else is said), when the record is read again (no press reads it by
    // itself; the screen's own requests do; the idle timer does at its fortieth tick), what a discard press says, and the stop of the close.
    Expect(Count(flat, "if(!status.capture_allowed)capture_status=D810CaptureBlockText(status.block,status.chosen_history,status.history_damaged);") == 1,
        "window source: the first line is the shared sentence of the block, only when the record holds capture");
    Expect(Count(handler, ".Refresh(") == 0, "window source: no press of the handler reads the record again by itself");
    Expect(Count(timer, "screen.Refresh()") == 1 && Count(timer, "elseif(!screen.Busy()&&++settings_write_refresh_ticks>=40){settings_write_refresh_ticks=0;screen.Refresh();}") == 1,
        "window source: the timer reads the record again at the fortieth idle tick, and only when no result was taken");
    Expect(Count(handler, "screen.DiscardPlan();capture_status=screen.StatusLine();") == 1, "window source: the discard press calls DiscardPlan() and says the screen's line");
    Expect(Count(handler, "capture_status=screen.ConfirmationShown()?L\"") == 1 && Count(handler, ":D810StatusOrOfferText(screen,ready);") == 1,
        "window source: a confirm press with no confirmation standing says the shared status-or-offer line");
    Expect(Count(timer, "if(closing)screen.Stop();") == 1, "window source: every tick of a closing window stops the screen");
    // The Live of the cameras, which the Live scenes of DevHost follow. What the window gives the shared decisions as its state: both sessions
    // stopped and joined is `shown`, both running is `live_stoppable`, stopped and closed is `live_stopped_and_closed` (CanReadSettings, in
    // DevLiveSessionSource, is the `ready`); no capture runs or failed, no other read runs.
    Expect(Count(flat, "D810SettingsHostConditionshost;host.ready=CanReadSettings();host.shown=preview_joined&&!closing;host.live_stoppable=SettingsPanelLiveStoppable();"
                       "host.live_stopped_and_closed=LiveStoppedAndClosed();host.capture_running=capture_pending.has_value()||capture_future.valid();"
                       "host.capture_failed=capture_restart_blocked;host.close_failed=settings_close_failed;host.closing=closing;host.other_read_busy=settings_future.valid();returnhost;") == 1,
        "window source: the conditions the shared decisions are given are the window's own state");
    Expect(Count(flat, "boolSettingsPanelLiveStoppable(){return!preview_joined&&!closing&&cameras[0]&&cameras[1]&&CanFocus(*cameras[0])&&CanFocus(*cameras[1]);}") == 1,
        "window source: both sessions run and answer is what lets the panel stop Live");
    Expect(Count(flat, "voidClearSettingsPanelLiveFlags(){settings_panel_live.Clear();}") == 1 &&
            Count(flat, "voidDiscardSettingsWriteView(){ClearSettingsPanelLiveFlags();if(settings_write)settings_write->screen->ClearView();}") == 1,
        "window source: a restart of Live clears the hold and the view of the screen");
    // The open control while Live runs: the Live button's stop path; the notice is added, and the hold told, only when that stop was taken.
    Expect(Count(handler, "if(press.action==D810SettingsPanelLiveHold::OpenAction::ReadNow){if(screen.RequestPanelOpen(ready)){review_visible=false;capture_status=screen.OfferText(ready);}"
                          "elsecapture_status=screen.OfferText(ready);}") == 1,
        "window source: the open control with Live stopped reads at once and says the screen's offer");
    Expect(Count(handler, "OpenAction::StopLive){constautostops_before=manual_preview_stops;SendMessageW(GetParent(control),WM_COMMAND,MAKEWPARAM(403,BN_CLICKED),"
                          "reinterpret_cast<LPARAM>(session_button));if(manual_preview_stops==stops_before+1){settings_panel_live.LiveStopTaken(Clock::now());"
                          "capture_status+=D810SettingsPanelLiveHold::kLiveStopNotice;Log(D810SettingsPanelLiveHold::kLiveStopLog);}}elsecapture_status=press.text;") == 1,
        "window source: the open control with Live running presses the Live button, and adds the notice only when the stop was taken");
    // The close control: the line of the close is added after the Live button's restart line, or stands alone where Live stays stopped.
    Expect(Count(handler, "if(press.action==D810SettingsPanelLiveHold::CloseAction::RestartLive){Log(press.log);SendMessageW(GetParent(control),WM_COMMAND,"
                          "MAKEWPARAM(403,BN_CLICKED),reinterpret_cast<LPARAM>(session_button));capture_status+=press.text;}"
                          "elseif(press.action==D810SettingsPanelLiveHold::CloseAction::LiveStays)capture_status=press.text;") == 1,
        "window source: the close control gives Live back by the Live button and adds its line, or says why Live stays stopped");
    // The timer: a result taken says the screen's line (and a failed close is remembered); the pending open gives up or reads.
    Expect(Count(timer, "capture_status=screen.StatusLine();if(screen.CloseFailed())settings_close_failed=true;") == 1,
        "window source: a result the timer took says the screen's line, and a close that failed is remembered");
    Expect(Count(timer, "if(pending.step==D810SettingsPanelLiveHold::PendingStep::GaveUp){capture_status=pending.text;Log(pending.log);}"
                        "elseif(pending.step==D810SettingsPanelLiveHold::PendingStep::ReadNow){if(screen.RequestPanelOpen(ready)){review_visible=false;"
                        "capture_status=screen.OfferText(ready);}elsecapture_status=screen.OfferText(ready);}") == 1,
        "window source: the pending open gives up with the shared sentence, or reads both cameras and says the screen's offer");
}

// The window's Live button and the states it reads (wpd_dual_preview_session.hpp, PressLiveSession; wpd_dual_preview_ui.hpp, the host's own
// checks): DevHost::PressLiveButton and DevHost::UpdateHost follow them. The build with the recalibration has one more condition in
// CanRestartPreview and CanReadSettings (RecalibrationHoldsLive); the scenes do not model it.
void DevLiveSessionSource(const fs::path& root) {
    const auto base = root / "src" / "phase0" / "experimental";
    const auto session_text = ReadFile(base / "wpd_dual_preview_session.hpp");
    const auto host_text = ReadFile(base / "wpd_dual_preview_ui.hpp");
    Expect(!session_text.empty() && !host_text.empty(), "Live source: the preview's session and host are found");
    if (session_text.empty() || host_text.empty()) return;
    const auto session = WithoutSpaces(WithoutComments(session_text));
    const auto host = WithoutSpaces(WithoutComments(host_text));
    const auto press = Region(session, "voidPressLiveSession(conststd::function<void()>&restart){", "voidPressMergeButton(");
    Expect(!press.empty(), "Live source: the press of the Live button is found, once");
    if (press.empty()) return;
    Expect(Count(press, "if(SettingsReadBusy()){Log(\"ui_live_restart_refused=1settings_read_in_progress=1\");return;}") == 1,
        "Live source: the Live button does nothing while a read of the settings runs");
    Expect(Count(press, "if(CanRestartPreview()){try{DiscardSettingsView();restart();++manual_preview_restarts;manual_restart_waiting=true;"
                        "capture_status=L\"ライブビューを再開しています。撮影・AFの自動実行はありません。\";") == 1,
        "Live source: the restart discards the view first and says its own line");
    Expect(Count(press, "elseif(!preview_joined&&CanFocus(*cameras[0])&&CanFocus(*cameras[1])){stopping=true;++manual_preview_stops;"
                        "capture_status=L\"両台のライブビューを停止・切断しています…\";") == 1,
        "Live source: the stop is for both sessions running, and says its own line");
    Expect(Count(host, "id==403&&HIWORD(w)==BN_CLICKED&&reinterpret_cast<HWND>(l)==session_button){PressLiveSession(") == 1,
        "Live source: the Live button is the control 403, and its press is PressLiveSession");
    Expect(Count(host, "return!SettingsReadBusy()&&!settings_close_failed&&!PanelHoldsLive()&&!LiveHandBusy()&&LiveStoppedAndClosed();}") == 1,
        "Live source: a restart by hand needs no read, no failed close, no panel standing, and Live stopped and closed");
    Expect(Count(host, "return!SettingsReadBusy()&&!settings_close_failed&&LiveStoppedAndClosed()&&settings_backend;}") == 1,
        "Live source: the screen is ready when no read runs, no close failed, and Live is stopped and closed");
    Expect(Count(host, "boolSettingsReadBusy(){returnsettings_future.valid()||SettingsWriteBusy();}boolPanelHoldsLive(){returnSettingsPanelOpen();}") == 1,
        "Live source: the panel standing is what holds Live");
    Expect(Count(host, "returnLiveCamerasStoppedAndClosed(cameras,preview_joined,closing,cleanup_only,capture_pending.has_value()||capture_future.valid()||capture_restart_blocked);") == 1,
        "Live source: Live is stopped and closed when both sessions are joined and no capture runs or failed");
    Expect(Count(host, "voidDiscardSettingsView(){settings_view.reset();DiscardSettingsWriteView();}") == 1,
        "Live source: discarding the view discards the screen's view and the hold of the panel");
}

// The Agent's own source, for the one thing no run can reach: the wait of its close for a read or a write that does not end is decided by the
// shared close wait (150 seconds, the preview's), asked once for each lap, and its line is logged. A run cannot wait 150 seconds. The shared decision
// itself (its limit, its sentences and its line) is held by CloseWaitLimitAndBoundaries in tests/d810_settings_write_tests.cpp, and the wait's
// answer (false at its budget, true once the worker ends) by the pipe check of this file.
void AgentCloseWaitSource(const fs::path& root) {
    const auto path = root / "src" / "phase0" / "wpd_agent_settings_write.cpp";
    const auto text = ReadFile(path);
    Expect(!text.empty(), "agent source: the settings write of the Agent is found");
    if (text.empty()) return;
    const auto flat = WithoutSpaces(WithoutComments(text));
    const auto wait = Region(flat, "boolWaitClosed(std::chrono::millisecondsbudget){", "boolLifetimePermits(");
    Expect(!wait.empty(), "agent source: the close wait is found, once");
    if (wait.empty()) return;
    Expect(Count(wait, "D810SettingsCloseWaitclose_wait;") == 1 && Count(wait, "close_wait.Hold(true,now)") == 1, "agent source: the close wait is the shared one, asked once for each lap");
    Expect(Count(wait, "shared_->Say(step.log)") == 1, "agent source: the line of a wait that is too long is logged");
    Expect(Count(wait, "stuck_limit") == 0, "agent source: the limit is the shared one (it is not set here)");
    Expect(Count(flat, "D810SettingsCloseWait") == 1, "agent source: the shared close wait is named once in the Agent's source");
}

// The window's rule written out for the Agent, on the development side: an idle screen reads the record again at its fortieth tick, and not before.
void DevTickRefresh() {
    World world;
    DevHost dev(world);
    Expect(dev.screen->Status().capture_allowed, "tick refresh: the record holds no block at the start");
    // The record changes behind the screen's back (a line that is not a record line holds capture as unconfirmed).
    world.memory.Append("a line that is not a record line");
    for (int tick = 1; tick <= 39; ++tick) dev.Tick();
    Expect(dev.screen->Status().capture_allowed, "tick refresh: thirty-nine idle ticks do not read the record again");
    dev.Tick();
    Expect(!dev.screen->Status().capture_allowed, "tick refresh: the fortieth idle tick reads the record again");
}

// ---------------------------------------------------------------------------------------------------------------------
// The agreement: the same script on both sides gives the same said, sent and recorded.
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
        Outcome operator_side;
        try {
            operator_side = RunOperator(scenarios[i]);
        } catch (const std::exception& error) {
            Expect(false, scenarios[i].name + ": the operator side stopped with an exception: " + error.what());
            continue;
        }
        Expect(operator_side.origin == "operator" && operator_side.scenario == scenarios[i].name, scenarios[i].name + ": the outcome is the operator side's, of this scene");
        const auto difference = FirstDifference(dev[i], operator_side);
        Expect(difference.empty(), scenarios[i].name + ": the two sides agree: " + difference);
        CheckOperatorCapture(scenarios[i], dev[i], operator_side);
        // The Agent's frames against what the scene wrote down by hand, too (the two sides could agree on something that is not right).
        CheckWantedFrames(scenarios[i], operator_side);
    }
}

void Agreement() {
    AgreeOn(Scenarios(), DevOutcomes());
    AgreeOn(FollowUps(), FollowUpOutcomes());
    AgreeOn(LiveScenes(), LiveOutcomes());
}

// ---------------------------------------------------------------------------------------------------------------------
// The checks of the pipe over the operator side (design 5(c)): what a press of the operator app may and may not do to the screen. Each press is
// the JSON of the pipe through the real dispatcher and session; the cameras are the synthetic bodies.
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
    // The record changes behind the screen's back (a line that is not a record line holds capture as unconfirmed). The Agent reads it again only
    // where the preview does: inside the screen's own requests, at the idle timer's fortieth tick, and, for a copy and a plan of picks only, just
    // before the refusal that the record's block gives (the preview has no such refusal; the Agent says it with the record it reads for it).
    cases.push_back({"a press reads the record again only before the hold refusal of a copy or a plan of picks", {}, [](OperatorHost& host, World& world) {
        const auto panel = OpenedPanel(host);
        if (!panel.panel) return;
        Expect(!host.Query().capture_held, "pipe: the record holds no block before it changes");
        world.memory.Append("a line that is not a record line");
        Expect(host.Press(PickPress(B, Item::Iso, EntryOfValue(panel, B, Item::Iso, 200), panel.panel->serial)).success, "pipe: a pick is taken");
        host.Settle();
        Expect(!host.Query().capture_held, "pipe: a pick did not read the record again (the screen still holds what it read before)");
        Expect(host.Press(PanelPress(Action::CancelPicks, panel.panel->serial)).success, "pipe: the cancel is taken");
        host.Settle();
        Expect(!host.Query().capture_held, "pipe: a cancel did not read the record again");
        Expect(host.Press(PickPress(B, Item::Iso, EntryOfValue(panel, B, Item::Iso, 200), panel.panel->serial)).success, "pipe: a pick is taken again");
        const auto refused = host.Press(PanelPress(Action::PlanPicks, panel.panel->serial));
        Expect(!refused.success && refused.code == OperatorHost::HoldCodeName(), "pipe: the plan of picks is refused with " + OperatorHost::HoldCodeName() + " by the record's block (was: " + refused.code + ")");
        Expect(host.Query().capture_held, "pipe: the record that the refusal read is what the screen holds now");
        Expect(world.a.write_begins + world.b.write_begins == 0, "pipe: nothing was sent to a camera");
    }});
    cases.push_back({"an idle screen reads the record again at its fortieth tick and not before", {}, [](OperatorHost& host, World& world) {
        Expect(!host.Query().capture_held, "pipe: the record holds no block before it changes");
        world.memory.Append("a line that is not a record line");
        for (int tick = 1; tick <= 39; ++tick) host.Tick();
        Expect(!host.Query().capture_held, "pipe: thirty-nine idle ticks did not read the record again");
        host.Tick();
        Expect(host.Query().capture_held, "pipe: the fortieth idle tick read the record again");
    }});
    // Design 2.5: a press that cannot do anything now is taken and the line says what the screen says; only a confirmation that stands and was not
    // the one the operator saw is refused. With none standing, the number the press carries is of no matter.
    cases.push_back({"a confirm press with no confirmation standing is taken, writes nothing and says what the screen says", {}, [](OperatorHost& host, World& world) {
        const auto reply = host.Press(PanelPress(Action::ConfirmWrite, 1));
        Expect(reply.success && reply.code.empty(), "pipe: a confirm with no confirmation standing is taken (refused with: " + reply.code + ")");
        host.Settle();
        const auto settings = host.Query();
        // The screen has said nothing yet, so the shared line is the screen's own offer.
        Expect(!settings.notice.empty() && settings.notice == settings.offer, "pipe: the line is what the screen offers now (notice [" + settings.notice + "], offer [" + settings.offer + "])");
        Expect(!settings.view.has_value(), "pipe: no view came of it");
        Expect(world.a.write_begins + world.b.write_begins == 0, "pipe: nothing was sent to a camera");
    }});
    // The same for a discard press: the window's handler calls DiscardPlan(), which does nothing while no confirmation stands, and says the
    // screen's line (wpd_settings_write_ui.hpp, read by DevWindowSource). Design 2.5: the press is taken; only a confirmation that is not the one
    // the operator saw is refused. The line it says is held by the scene discard_with_no_plan of FollowUps().
    cases.push_back({"a discard press with no confirmation standing is taken and writes nothing", {}, [](OperatorHost& host, World& world) {
        const auto reply = host.Press(PanelPress(Action::DiscardPlan, 1));
        Expect(reply.success && reply.code.empty(), "pipe: a discard press with no confirmation standing is taken (refused with: " + reply.code + ")");
        host.Settle();
        Expect(world.a.write_begins + world.b.write_begins == 0, "pipe: a discard press with no confirmation standing sent nothing to a camera");
    }});
    // The boundary's wait for a worker that does not end (what the session's close calls): false at its budget, no line of the long wait (that is
    // for 150 seconds, decided by the shared close wait: see AgentCloseWaitSource), true once the worker has ended and closed its camera.
    {
        struct Gate {
            std::atomic<bool> armed{false}, reached{false}, released{false};
        };
        const auto gate = std::make_shared<Gate>();
        cases.push_back({"a close that waits for a read that does not end gives up at its budget, and finishes once the read ends",
            [gate](World& world) {
                // The first request that reaches CAM-A after the gate is armed holds there until it is released.
                world.a.after = [&world, gate](const std::string& entry) {
                    world.tape.push_back("A " + entry);
                    if (gate->armed.exchange(false)) {
                        gate->reached.store(true);
                        while (!gate->released.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                };
            },
            [gate](OperatorHost& host, World& world) {
                // Whatever happens below, the worker is let go before the host is destroyed (its destructor waits for the worker).
                struct Release {
                    Gate& gate;
                    ~Release() { gate.released.store(true); }
                } release{*gate};
                gate->armed.store(true);
                Expect(host.Press(PanelPress(Action::Reread, 1)).success, "pipe: a reread is taken");
                for (int i = 0; i < 5000 && !gate->reached.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                Expect(gate->reached.load(), "pipe: the read reached CAM-A and holds there");
                Expect(host.Query().busy, "pipe: the screen is busy while its read holds");
                Expect(!host.WaitClosed(std::chrono::milliseconds(60)), "pipe: a close that waits 60 ms for a read that does not end gives up (false)");
                for (const auto& line : world.AgentLog()) Expect(!Has(line, "settings_write_window_stuck"), "pipe: a wait of 60 ms logs no line of the long wait: " + line);
                gate->released.store(true);
                Expect(host.WaitClosed(std::chrono::seconds(30)), "pipe: once the read has ended and closed its camera the close finishes (true)");
                Expect(!host.CloseFailed(), "pipe: no camera was left open");
            }});
    }
    for (const auto& one : cases) {
        World world;
        if (one.setup) one.setup(world);
        try {
            OperatorHost host(MakeOperatorBoundary(world));
            one.run(host, world);
            (void)host.Shutdown();
        } catch (const std::exception& error) {
            Expect(false, "pipe: " + one.name + ": the operator side stopped with an exception: " + error.what());
        }
    }
}

// The sentence in front of the offer follows the control that closes the panel, as the Agent sends it: the boundary is asked directly with the
// conditions the session gives it, because the scenes cannot put the session in these states by presses (a recording destination preparation is not
// started by a scene, and the state of Live is always readable there). The control is shown and enabled with the host showing the controls and
// nothing running (the sentence leads the offer); not enabled while a capture or a preparation runs (the session marks both as a running capture:
// every settings press is refused then); not shown when the host does not show the controls (the state of Live cannot be read). No sentence names a
// control that is hidden or disabled, and the offer is then the plain one.
void LeaveHoldFollowsTheControl() {
    using Control = WpdAgentV3CameraSettingsControl;
    World world;
    auto boundary = MakeOperatorBoundary(world);
    WpdAgentSettingsWriteConditions cond;
    cond.ready = cond.shown = cond.live_stopped_and_closed = true;
    WpdAgentV3Request open;
    open.operation = WpdAgentV3Operation::Press;
    open.press = WpdAgentV3Press::CameraSettings;
    open.settings_action = WpdAgentV3CameraSettingsAction::OpenPanel;
    const auto taken = boundary.press(open, cond, std::chrono::steady_clock::now());
    Expect(!taken.refusal && taken.live == WpdAgentSettingsWriteLive::None, "leave hold: the panel is opened with Live stopped and closed");
    for (int i = 0; i < 4000 && boundary.busy(); ++i) {
        boundary.advance(cond, std::chrono::steady_clock::now());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Expect(!boundary.busy() && boundary.panel_open(), "leave hold: the panel stands and nothing runs");

    const auto close_of = [](const WpdAgentV3CameraSettings& settings) -> const WpdAgentV3CameraSettingsButton& {
        return settings.controls.at(static_cast<std::size_t>(Control::ClosePanel));
    };
    const auto lead = [](const WpdAgentV3CameraSettings& settings) {
        return "撮影の準備に戻るには、先に「" + settings.controls.at(static_cast<std::size_t>(Control::ClosePanel)).label + "」を押してください。 ";
    };
    const auto plain = boundary.state(cond);
    Expect(close_of(plain).state.shown && close_of(plain).state.enabled, "leave hold: the close control is shown and enabled while the panel stands idle");
    Expect(plain.offer.rfind(lead(plain), 0) == 0, "leave hold: the offer is led by the way out while the control can be pressed");
    const auto offer_alone = plain.offer.substr(std::min(plain.offer.size(), lead(plain).size()));
    Expect(!offer_alone.empty() && !Has(offer_alone, "撮影の準備に戻る"), "leave hold: what follows the sentence is the screen's offer");

    auto running = cond;
    running.capture_running = true;
    const auto held = boundary.state(running);
    Expect(close_of(held).state.shown && !close_of(held).state.enabled, "leave hold: the close control is shown and not enabled while a capture or a preparation runs");
    Expect(held.offer == offer_alone, "leave hold: the offer is then the screen's offer alone, with no sentence that names the control");
    Expect(close_of(held).label == close_of(plain).label, "leave hold: the control keeps its name");

    auto hidden = cond;
    hidden.shown = false;
    const auto unseen = boundary.state(hidden);
    Expect(!close_of(unseen).state.shown, "leave hold: the close control is not shown when the host does not show the controls");
    Expect(unseen.offer == offer_alone, "leave hold: the offer is then the screen's offer alone");

    const auto again = boundary.state(cond);
    Expect(again.offer == plain.offer && close_of(again).state.enabled, "leave hold: the sentence comes back with the control, nothing is kept");
    (void)boundary.wait_closed(std::chrono::seconds(30));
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
            DevLiveScenes();
            DevRules();
            DevPlan();
            DevSentences();
            DevEntries();
            DevOversightControl();
            DevWindowSource(root);
            DevLiveSessionSource(root);
            AgentCloseWaitSource(root);
            DevTickRefresh();
        }
        if (agreement) Agreement();
        if (pipe) {
            PipeChecks();
            LeaveHoldFollowsTheControl();
        }
    } catch (const std::exception& error) {
        std::cerr << "FAILED with an exception: " << error.what() << "\n";
        return 1;
    }
    std::cout << "settings write dev/operator agreement (" << mode << "): " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
