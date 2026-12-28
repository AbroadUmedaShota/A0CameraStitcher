// The development preview and the operator app's camera agent place the live C the same way from the same Live View (#351, #437; the agreement (b)
// of the ADR-0050 entry of AGENTS.md, (c)): given the same frames, the same condition and the same entrance of the estimate, the position P (the pose
// and the paper surface, to the bit), its serial and its source, what the last estimate came to, the state row of the window (the band's
// placementNote), the notice of the hand lane (the band's handNotice) and the log lines of the estimate's jobs and of the button are the same.
//
// The two assemblies:
//  - The development window's: the window is a translation unit with a message loop and cannot be linked here, so this file assembles what it does
//    from the functions it calls (and only those): StartPreview reads the condition (LoadFixedPreviewSource) and runs PrepareLiveRuntime (the hand
//    lane drained and its sentence said again, the machine of the session before carried, LiveRuntimeConfigFor with MakeLiveHandChecker and
//    MakeLiveMappingChecker through one gate, the runtime); MergeLoop makes the estimator with MakeRuntimeLiveEstimator (the entrance and
//    LiveRegistrationRangesOfSource), runs the worker (LiveRegistrationRuntime::Work, the frames by LiveEstimatePairReady and SnapshotReducedLivePair,
//    the window's stop as the halt), chooses the plan (LiveCompositeChoice, PublishBase) and draws (BakedChoiceInForce, DrawLiveComposite; the plan
//    that the picture was drawn with is the one the button and the hand steps are given); the button is LiveHandLane::PressEstimate with that plan
//    (AskLiveEstimate), the hand steps LiveHandLane::Press, the way back LiveHandLane::PressReturnToAutomatic, the timer LiveHandLane::Advance. The
//    window's own source is read at the start (WindowCallsTheSharedFunctions): it calls these functions and has no judgement of its own of the button,
//    of the setup of the runtime or of the connection of the estimate.
//  - The camera agent's: the real stage 2 dispatcher and session of agent_stage2_harness.hpp (fake cameras that publish the frames of the world,
//    a settings folder with a condition v3 made by the development tool), with the entrance given as the Agent's main gives it
//    (WpdAgentStage2Boundaries::live_estimate). StartLive, StopLive and the hand steps go through the stage 2 dispatcher as the pipe sends them; the
//    button is the session's AskEstimate with the serial of the picture on the pipe, which is what the stage 3 product's boundary calls
//    (MakeWpdAgentProductStillBoundaries: auto_adjust = AskEstimate). The stage 3 session and its dispatcher are not in this file: what they add
//    (the refusal codes of AutoAdjust and the source on the pipe, PlacementOf) is tested in agent_stage3_session_tests.cpp.
//
// The entrances:
//  - The scripted entrance of the harness (its n-th call answers the condition's base pose moved by n steps along x), one object for each side, so
//    that each side gets the same answers in the same order: the scenes of the start, the button, a second press while one runs, the button after a
//    hand step, a Live session stopped while an estimate runs and the next one, a changed condition, and a condition with no live estimate. With this
//    entrance the real estimator is not compared: what is compared is how the two assemblies connect the same entrance and what they make of its
//    answers. The positions are also compared with what the script answers (ScriptedMapping), worked out apart from both assemblies.
//  - The real estimator (ConnectedLiveEstimatorEntrance, what the Agent's main and the window give), on two sets of frames: the textured frames of the
//    harness on the harness's condition (what it comes to is not set in advance: the two sides are compared, whatever it is), and frames drawn
//    through the profile and S of a condition of the side-by-side rig of pair_review_synthetic.hpp, with the wave pattern of the estimator's tests
//    (parallax_scene.hpp, WaveSheet) on the paper and camera B's copy moved by a few millimetres; there the estimate is expected to decide a position
//    at the start and again by the button. If that expectation fails while the two sides agree, the frames of this file (not the product) may be what
//    does not let the estimate decide: the failure says so.
// The estimator measures with two threads. Whether the two assemblies come to the same bits is compared bit for bit, with no tolerance: a difference
// is a finding to look into (the frames given, the order of the threads, rounding), not a band to widen.
//
// Everything is synthetic. No camera, no pipe, no window. Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
#include "agent_stage2_harness.hpp"

#include "a0/m2/experimental/fixed_composite_maps.hpp"
#include "a0/phase0/experimental/live_registration_estimate.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "parallax_scene.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace render = a0::m2::render;
namespace synthetic = a0::phase0::experimental::pair_synthetic;

namespace {

constexpr auto kMount = m2::MountOrientation::normal;
using SteadyClock = std::chrono::steady_clock;

// ---------------------------------------------------------------------------------------------------------------------
// The frames of the world (the ones the fake cameras publish), read as the window's loop of C and its worker read the frames of their cameras.
// ---------------------------------------------------------------------------------------------------------------------
std::pair<Pixels, Pixels> WorldFrames() {
    std::lock_guard lock(world.mutex);
    return {world.a, world.b};
}
// SnapshotLivePair of the window: the newest frames of the two cameras, new now. The window gives them in the order of the sides of its
// arrangement (SnapshotReducedLivePairInSlots); with CAM-A at the left, as here, that is this call, byte for byte (live_composite_frame_tests.cpp).
bool SnapshotOfTheWorld(render::BgrImage& a, render::BgrImage& b) {
    const auto [frame_a, frame_b] = WorldFrames();
    const auto now = SteadyClock::now();
    return SnapshotReducedLivePair(frame_a, frame_b, now, now, now, kMount, a, b);
}

// ---------------------------------------------------------------------------------------------------------------------
// The development window's assembly (see the head of the file).
// ---------------------------------------------------------------------------------------------------------------------
class WindowAssembly {
public:
    WindowAssembly(fs::path folder, LiveEstimatorEntrance entrance)
        : folder_(std::move(folder)), entrance_(std::move(entrance)), lane_(MakeHost()) {}
    ~WindowAssembly() { Stop(); }
    WindowAssembly(const WindowAssembly&) = delete;
    WindowAssembly& operator=(const WindowAssembly&) = delete;

    // StartPreview: the condition is read again, PrepareLiveRuntime runs, and the merge loop starts with the worker of the live registration.
    bool Start() {
        Stop();
        stopping_ = false;
        {
            std::lock_guard lock(drawn_mutex_);
            drawn_.reset();   // ClearMerge: no picture of the session before
        }
        source_ = LoadFixedPreviewSource(AgentConditionFile(folder_), kHash);
        // PrepareLiveRuntime.
        const unsigned dropped = lane_.Drain();
        lane_.SetNotice(dropped ? LiveHandQueueLostText(dropped) : std::string());
        if (runtime_) carry_ = runtime_->PlacementMachine();
        runtime_.reset();
        if (!source_.loaded_v3) return false;
        const auto& loaded = *source_.loaded_v3;
        LiveRuntimeSetup setup;
        // The window's drawing (WindowDrawingOf) for this condition, today's placement with no mount file: the mount orientation, its counts
        // and camera A at the left, as the window's PrepareLiveRuntime gives them (#464 M-12).
        setup.mount = kMount;
        setup.turns = m2::SideTurnsOfMount(kMount);
        setup.rig_placement = m2::RigPlacement{};
        setup.placement = carry_;
        setup.hand_check = MakeLiveHandChecker(loaded, gate_);
        setup.mapping_check = MakeLiveMappingChecker(loaded, gate_);
        setup.log = [this](const std::string& line) { Note(line); };
        runtime_ = std::make_shared<LiveRegistrationRuntime>(LiveRuntimeConfigFor(loaded, std::move(setup)), loaded.profile.parameters);
        carry_ = runtime_->PlacementMachine();
        // MergeLoop: the estimator is made before the worker exists; then the worker.
        choice_ = LiveCompositeChoice{};
        const LiveEstimator estimator = MakeRuntimeLiveEstimator(runtime_, entrance_, LiveRegistrationRangesOfSource(source_));
        worker_ = std::jthread([this, runtime = runtime_, estimator](std::stop_token stop) {
            LiveFrameSource frames;
            frames.ready = [this] {
                const auto now = SteadyClock::now();
                return !stopping_.load() && LiveEstimatePairReady(true, true, now, now, now);
            };
            frames.snapshot = [](render::BgrImage& a, render::BgrImage& b) { return SnapshotOfTheWorld(a, b); };
            runtime->Work(stop, [this] { return stopping_.load(); }, frames, estimator, std::chrono::milliseconds(50));
        });
        return true;
    }
    // Live stops: the merge loop and its worker end; the runtime stays until the next session takes its machine.
    void Stop() {
        stopping_ = true;
        if (worker_.joinable()) {
            worker_.request_stop();
            worker_.join();
        }
    }
    // One pass of the loop of C and one tick of the window's timer.
    void Pump() {
        Draw();
        lane_.Advance();
    }
    template <class Predicate>
    bool PumpUntil(Predicate&& predicate, int timeout_ms = 30000) {
        const auto limit = SteadyClock::now() + std::chrono::milliseconds(timeout_ms);
        while (SteadyClock::now() < limit) {
            Pump();
            if (predicate()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return false;
    }

    // The buttons.
    LiveEstimatePress PressEstimate() { return lane_.PressEstimate(DrawnPlan()); }   // AskLiveEstimate(merged.drawn_plan)
    LiveHandPressResult Step(LiveHandButton button, bool fine) { return lane_.Press(button, fine); }
    void ReturnToAutomatic() { (void)lane_.PressReturnToAutomatic(); }

    [[nodiscard]] std::shared_ptr<LiveRegistrationRuntime> Runtime() const { return runtime_; }
    [[nodiscard]] std::shared_ptr<const FixedPreviewPlan> DrawnPlan() const {
        std::lock_guard lock(drawn_mutex_);
        return drawn_;
    }
    [[nodiscard]] const std::string& Notice() const { return lane_.notice; }
    // The hand has stopped moving, in the words of the Agent's HandBusy (a check runs, presses wait, or an accepted position is not drawn yet).
    [[nodiscard]] bool HandQuiet() const { return !lane_.Busy() && lane_.queued_presses == 0 && !lane_.undrawn; }
    [[nodiscard]] std::vector<std::string> Lines() const {
        std::lock_guard lock(log_mutex_);
        return log_;
    }
    void ClearLines() {
        std::lock_guard lock(log_mutex_);
        log_.clear();
    }

private:
    LiveHandHost MakeHost() {
        LiveHandHost host;
        host.runtime = [this] { return runtime_; };
        host.drawn_plan = [this] { return DrawnPlan(); };
        host.stopping = [this] { return stopping_.load(); };
        host.closing = [] { return false; };
        host.log = [this](const std::string& line) { Note(line); };
        host.redact = [](std::string_view text) { return LiveLogSafeText(text); };
        // estimate_button stays as the window leaves it (true: the window has the button "自動調整").
        return host;
    }
    void Note(const std::string& line) {
        std::lock_guard lock(log_mutex_);
        log_.push_back(line);
    }
    // One pass of the loop of C (MergeLoop, PublishFixedC): the plan chosen for the size, the plan in force, and the picture.
    void Draw() {
        if (!runtime_ || stopping_) return;
        const auto [frame_a, frame_b] = WorldFrames();
        const auto reduced = ReduceLivePair(frame_a, frame_b, kMount);
        if (choice_.Refresh(source_, kMount, reduced.a.width, reduced.a.height)) {
            const auto& chosen = *choice_.choice;
            if (chosen.mode == PreviewCMode::fixed_composite && chosen.plan.live) runtime_->PublishBase(chosen.plan);
            else runtime_->ClearBase();
        }
        if (!choice_.choice || choice_.choice->mode != PreviewCMode::fixed_composite) return;
        const auto baked = BakedChoiceInForce(*choice_.choice, runtime_);
        const FixedPreviewChoice& shown = baked ? *baked : *choice_.choice;
        const auto frame = DrawLiveComposite(shown, reduced.a, reduced.b);
        if (frame.outcome != LiveCompositeOutcome::drawn) return;
        std::lock_guard lock(drawn_mutex_);
        drawn_ = std::make_shared<const FixedPreviewPlan>(shown.plan);
    }

    fs::path folder_;
    LiveEstimatorEntrance entrance_;
    mutable std::mutex log_mutex_;
    std::vector<std::string> log_;
    LiveCoverGate gate_;
    std::atomic<bool> stopping_{true};
    FixedPreviewSource source_;
    LivePlacementMachine carry_;
    std::shared_ptr<LiveRegistrationRuntime> runtime_;
    LiveCompositeChoice choice_;
    mutable std::mutex drawn_mutex_;
    std::shared_ptr<const FixedPreviewPlan> drawn_;
    LiveHandLane lane_;
    std::jthread worker_;   // last: stopped and joined first
};

// ---------------------------------------------------------------------------------------------------------------------
// The camera agent's assembly, and the waits of both.
// ---------------------------------------------------------------------------------------------------------------------
WpdAgentStage2Boundaries AgentBoundaries(const fs::path& folder, LiveEstimatorEntrance entrance) {
    auto boundaries = Boundaries(folder);
    boundaries.live_estimate = std::move(entrance);
    return boundaries;
}
// Both are pumped in turn (the window's loop of C and timer, the Agent's tick) until the predicate holds.
template <class Predicate>
bool PumpBoth(WindowAssembly& window, Agent& agent, Predicate&& predicate, int timeout_ms = 60000) {
    const auto limit = SteadyClock::now() + std::chrono::milliseconds(timeout_ms);
    while (SteadyClock::now() < limit) {
        window.Pump();
        agent.dispatcher.Tick();
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}
// P is (source, serial) in the window, nothing is asked for or runs, the picture on the screen was drawn with P and the hand has stopped moving.
bool WindowSettled(WindowAssembly& window, LivePlacementSource source, std::uint64_t serial) {
    const auto runtime = window.Runtime();
    if (!runtime) return false;
    const auto view = runtime->Status().placement;
    return view.activity == LivePlacementActivity::idle && view.source == source && view.serial == serial && runtime->DrawnWithPlacement(window.DrawnPlan()) &&
        window.HandQuiet();
}
// The same of the Agent: the picture on the pipe carries the serial.
bool AgentSettled(Agent& agent, LivePlacementSource source, std::uint64_t serial) {
    const auto view = agent.session.PlacementView();
    const auto picture = CompositeFrame(agent);
    return view && view->activity == LivePlacementActivity::idle && view->source == source && view->serial == serial && picture &&
        picture->placement_serial == serial && !agent.session.HandBusy();
}
bool BothSettled(WindowAssembly& window, Agent& agent, LivePlacementSource source, std::uint64_t serial) {
    return PumpBoth(window, agent, [&] { return WindowSettled(window, source, serial) && AgentSettled(agent, source, serial); });
}
// Both are settled on whatever P they came to, after the estimate that is asked for ended (the real estimator: what it comes to is not set
// in advance). Returns the window's serial of P once both are settled (whether the two agree is for ExpectSameSaid to say).
std::optional<std::uint64_t> BothSettledAfterTheEstimate(WindowAssembly& window, Agent& agent) {
    std::optional<std::uint64_t> serial;
    const bool ok = PumpBoth(window, agent, [&] {
        const auto runtime = window.Runtime();
        const auto view = agent.session.PlacementView();
        if (!runtime || !view) return false;
        const auto mine = runtime->Status().placement;
        if (mine.activity != LivePlacementActivity::idle || view->activity != LivePlacementActivity::idle) return false;
        if (!WindowSettled(window, mine.source, mine.serial) || !AgentSettled(agent, view->source, view->serial)) return false;
        serial = mine.serial;
        return true;
    }, 180000);
    return ok ? serial : std::nullopt;
}
bool StartBoth(WindowAssembly& window, Agent& agent) {
    const bool window_started = window.Start();
    const bool agent_started = Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted";
    return window_started && agent_started;
}
void StopBoth(WindowAssembly& window, Agent& agent) {
    window.Stop();
    StopAndWait(agent);
}
std::uint32_t AgentSerial(Agent& agent) {
    const auto view = agent.session.PlacementView();
    return view ? static_cast<std::uint32_t>(view->serial) : 0U;
}

// ---------------------------------------------------------------------------------------------------------------------
// What each side says, and the comparison.
// ---------------------------------------------------------------------------------------------------------------------
struct Said {
    std::optional<LivePlacementView> view;
    std::string state;    // the window's state row (LiveStatus::state_text) / the band's placementNote
    std::string notice;   // the window's notice (live_notice) / the band's handNotice
};
Said WindowSaid(WindowAssembly& window) {
    Said said;
    if (const auto runtime = window.Runtime()) {
        const auto status = runtime->Status();
        said.view = status.placement;
        said.state = status.state_text;
    }
    said.notice = window.Notice();
    return said;
}
Said AgentSaid(Agent& agent) {
    Said said;
    said.view = agent.session.PlacementView();
    const auto state = State(agent);
    if (const auto* note = Row(state, "placementNote")) said.state = note->text;
    if (const auto* notice = Row(state, "handNotice")) said.notice = notice->text;
    return said;
}
std::string Describe(const LivePlacementView& view) {
    return std::string(LivePlacementSourceCode(view.source)) + " serial " + std::to_string(view.serial) + " " + LivePlacementFields(view.mapping);
}
// The window and the Agent say the same of P, of what the last estimate came to and of the button. Returns whether they did.
bool ExpectSameSaid(WindowAssembly& window, Agent& agent, const std::string& label) {
    const auto w = WindowSaid(window);
    const auto a = AgentSaid(agent);
    Expect(w.view.has_value() && a.view.has_value(), label + ": both have a position");
    if (!w.view || !a.view) return false;
    const auto& x = *w.view;
    const auto& y = *a.view;
    const bool mapping = SameMappingBits(x.mapping, y.mapping);
    Expect(mapping, label + ": P is the same to the bit (window " + Describe(x) + "; agent " + Describe(y) + ")");
    const bool place = x.source == y.source && x.serial == y.serial;
    Expect(place, label + ": the same source and serial (window " + Describe(x) + "; agent " + Describe(y) + ")");
    const bool hand = x.hand_entered == y.hand_entered && x.hand_base.has_value() == y.hand_base.has_value() &&
        (!x.hand_base || SameMappingBits(*x.hand_base, *y.hand_base)) && x.base_source == y.base_source && x.hand_returned == y.hand_returned;
    Expect(hand, label + ": the same hand amounts, the same position before the hand steps and the same way back");
    const bool estimate = x.activity == y.activity && x.ask == y.ask && x.outcome == y.outcome && x.outcome_ask == y.outcome_ask &&
        x.last_failure == y.last_failure && x.beyond_envelope == y.beyond_envelope && x.exceeded_components == y.exceeded_components;
    Expect(estimate, label + ": what is asked for, what runs and what the last estimate came to are the same");
    const bool state = w.state == a.state;
    Expect(state, label + ": the band's placementNote is the window's state row (window [" + w.state + "]; agent [" + a.state + "])");
    const bool notice = w.notice == a.notice;
    Expect(notice, label + ": the band's handNotice is the window's notice (window [" + w.notice + "]; agent [" + a.notice + "])");
    return mapping && place && hand && estimate && state && notice;
}

// The lines that both write by the same shared functions, one for each job of the estimate (C live_registration job=: why it ran, what it came to, and
// what the estimator measured) and one for each press of the button (C ui_live_estimate_requested=1 result=). Compared kind by kind, in the order each
// side wrote them; a sha in them would be cut by the Agent's log, so the window's lines are cut the same way (AgentShortHashes). The line of P as it is
// drawn (C live_placement serial=) is not compared: a session writes it on the first pass of its worker that finds P drawn, and whether that pass comes
// before the first picture is a matter of the threads, not of the position (P itself is compared to the bit by ExpectSameSaid).
constexpr const char* kSharedLinePrefixes[] = {"C live_registration job=", "C ui_live_estimate_requested=1 result="};
std::vector<std::string> SharedLines(const std::vector<std::string>& lines, const char* prefix, bool cut_hashes) {
    std::vector<std::string> out;
    for (const auto& line : lines)
        if (line.rfind(prefix, 0) == 0) out.push_back(cut_hashes ? AgentShortHashes(line) : line);
    return out;
}
std::string Joined(const std::vector<std::string>& lines) {
    std::string text;
    for (const auto& line : lines) text += "\n    " + line;
    return text.empty() ? std::string(" (none)") : text;
}
void ExpectSameLines(WindowAssembly& window, const std::string& label) {
    const auto window_lines = window.Lines();
    const auto agent_lines = LogCopy();
    for (const char* prefix : kSharedLinePrefixes) {
        const auto w = SharedLines(window_lines, prefix, true);
        const auto a = SharedLines(agent_lines, prefix, false);
        Expect(w == a, label + ": the window and the Agent wrote the same lines \"" + prefix + "\"; window:" + Joined(w) + "\n  agent:" + Joined(a));
    }
}
void ClearBothLogs(WindowAssembly& window) {
    ClearLog();
    window.ClearLines();
}
// The entrance is called `calls` times on each side, and not again for a while.
bool BothCalledOnly(WindowAssembly& window, Agent& agent, const ScriptedEstimate& window_script, const ScriptedEstimate& agent_script, int calls) {
    return window_script.calls.load() == calls && agent_script.calls.load() == calls &&
        !PumpBoth(window, agent, [&] { return window_script.calls.load() != calls || agent_script.calls.load() != calls; }, 800);
}

// ---------------------------------------------------------------------------------------------------------------------
// The window's source: it calls the shared functions and judges nothing of its own (read as a file, comments and spaces out). The Agent's side is
// read the same way by agent_stage2_host_tests.cpp (Sources); the lines it needs here are read again, so that this file says the two together.
// ---------------------------------------------------------------------------------------------------------------------
std::string WithoutSpaces(const std::string& text) {
    std::string out;
    for (const char c : text) if (c != ' ' && c != '\t' && c != '\r' && c != '\n') out += c;
    return out;
}
void WindowCallsTheSharedFunctions(const fs::path& root) {
    const auto window = WithoutSpaces(Source(root, "src/phase0/experimental/wpd_dual_preview_ui.hpp"));
    const auto controls = WithoutSpaces(Source(root, "src/phase0/experimental/live_placement_controls_ui.hpp"));
    Expect(Count(window, "returnlive_hand.PressEstimate(drawn).Taken();") == 1 && Count(window, "PressEstimate(") == 1,
        "the window's button is the shared one (LiveHandLane::PressEstimate), once");
    Expect(Count(window, "RequestEstimate(") == 0 && Count(controls, "RequestEstimate(") == 0, "the window asks the runtime for no estimate of its own");
    Expect(Count(window, "constautoconfig=LiveRuntimeConfigFor(loaded,std::move(setup));") == 1 && Count(window, ".live_enabled=") == 0,
        "the window's runtime is set up by LiveRuntimeConfigFor and the window sets no live_enabled of its own");
    Expect(Count(window, "MakeRuntimeLiveEstimator(runtime,ConnectedLiveEstimatorEntrance(),LiveRegistrationRangesOfSource(fixed_source))") == 1 &&
            Count(window, "MakeLiveEstimator(") == 0,
        "the window connects the estimate by MakeRuntimeLiveEstimator with the condition's ranges, and in no other way");
    Expect(Count(window, "LiveEstimatePairReady(present[0],present[1],time[0],time[1],Clock::now())") == 1 &&
            Count(window, "SnapshotReducedLivePairInSlots(a,b,time_a,time_b,Clock::now(),arrangement,small_left,small_right)") == 1 &&
            Count(window, "SnapshotReducedLivePair(") == 0,
        "the window's worker reads its frames by the shared functions");
    // #464 M-12: the window takes the counts, the placement and the mount orientation it draws with from one place (WindowDrawingOf, the condition's
    // as the Agent reads them), and gives the runtime those, not the mount file's.
    Expect(Count(window, "returna0::phase0::experimental::WindowDrawingOf(fixed_source,window_rig,mount_orientation);") == 1 &&
            Count(window, "WindowDrawingOf(") == 1 && Count(window, "WindowCompositeArrangement(") == 0,
        "the window's drawing is made by WindowDrawingOf, once");
    Expect(Count(window, "constLiveCompositeArrangementarrangement=WindowDrawingNow().arrangement;") == 1 &&
            Count(window, "setup.mount=drawing.mount;setup.turns=drawing.arrangement.turns;setup.rig_placement=drawing.arrangement.placement;") == 1 &&
            Count(window, "setup.mount=mount_orientation") == 0,
        "the merge loop and the runtime take the window's drawing, not the mount file");
    Expect(Count(window, "pending_geometry={merged.source_width,merged.source_height,merged.overlap_pixels,merged.vertical_pixels,merged.revision,WindowDrawingNow().mount};") == 1,
        "the capture's geometry has the orientation that C is drawn with");
    Expect(Count(window, "runtime->PublishBase(choice->plan)") == 1 && Count(window, "BakedChoiceInForce(*choice,runtime)") == 1,
        "the window's loop of C publishes the chosen plan and draws with the plan in force");
    Expect(Count(controls, "returnMakeLiveHandChecker(loaded,cover_gate,scan_threads);") == 1 &&
            Count(controls, "returnMakeLiveMappingChecker(loaded,cover_gate,scan_threads);") == 1,
        "the window's checks are the shared ones, through its one gate");
    Expect(Count(controls, "estimate_button") == 0, "the window's hand lane keeps the button \"自動調整\" (estimate_button is not set)");

    // The Agent's side, the same functions.
    const auto session = WithoutSpaces(Source(root, "src/phase0/include/a0/phase0/experimental/wpd_camera_agent_v2_session.hpp"));
    const auto composite = WithoutSpaces(Source(root, "src/phase0/include/a0/phase0/experimental/agent_stage2_composite.hpp"));
    const auto hand = WithoutSpaces(Source(root, "src/phase0/include/a0/phase0/experimental/agent_stage2_hand.hpp"));
    Expect(Count(session, "LiveRuntimeConfigFor(loaded,std::move(setup))") == 1 && Count(session, "setup.hand_check=MakeLiveHandChecker(loaded,cover_gate_);") == 1 &&
            Count(session, "setup.mapping_check=MakeLiveMappingChecker(loaded,cover_gate_);") == 1,
        "the Agent's runtime is set up by LiveRuntimeConfigFor with the shared checks");
    Expect(Count(composite, "MakeRuntimeLiveEstimator(config_.runtime,config_.live_estimate,LiveRegistrationRangesOfSource(config_.source))") == 1,
        "the Agent connects the estimate by MakeRuntimeLiveEstimator with the condition's ranges");
    Expect(Count(composite, "SnapshotReducedLivePair(pair->a,pair->b,pair->time_a,pair->time_b,std::chrono::steady_clock::now(),config_.mount,a,b)") == 1 &&
            Count(composite, "LiveEstimatePairReady(times->present_a,times->present_b,times->time_a,times->time_b,std::chrono::steady_clock::now())") == 1,
        "the Agent's worker reads its frames by the shared functions");
    Expect(Count(hand, "returnlane.PressEstimate(drawn);") == 1, "the Agent's button is the shared one (LiveHandLane::PressEstimate)");
}

// ---------------------------------------------------------------------------------------------------------------------
// The scenes with the scripted entrance.
// ---------------------------------------------------------------------------------------------------------------------
// A settings folder as MakeSettings makes it (with registration.live), plus a second revision written by the development tool's manual adjustment: the
// base pose of a first revision is the zero pose for every region, so this is how a condition gets a base pose of its own. The entered displacement
// is small (a few pixels of the output raster), so that the new base pose stays inside the condition's range and the live C uses it.
fs::path MakeSettingsWithMovedBase(const std::string& name, std::array<long long, 4> region) {
    const auto root = MakeSettings(name, false, region, true);
    FixedConditionV3Request request;
    request.settings_folder = root;
    request.kind = m2::FixedCompositeRevisionKind::manual_adjustment;
    request.entered = m2::FixedCompositeRevisionChangeV3::Entered{8.0, -6.0, 0.0};
    request.layer_two = m2::LayerTwoStrainDesignV3{64.0, 0.5};
    const auto made = MakeToolCondition(request);
    Expect(made.made, name + ": the tool made the manual adjustment that moves the base pose: " + made.message);
    Expect(made.message.find("範囲の外") == std::string::npos, name + ": the moved base pose is inside the condition's range: " + made.message);
    return root;
}

void ScriptedAgreement() {
    const auto folder = MakeSettings("agree-scripted", false, kRegion, true);
    const auto base = BasePoseOf(folder);
    auto window_script = std::make_shared<ScriptedEstimate>(), agent_script = std::make_shared<ScriptedEstimate>();
    WindowAssembly window(folder, ScriptedEntrance(window_script));
    Agent agent(AgentBoundaries(folder, ScriptedEntrance(agent_script)));
    const auto hold = [&](bool held) {
        window_script->held = held;
        agent_script->held = held;
    };
    const auto mapping_is = [&](const Pose& of, int call, const std::string& label) {
        const auto expected = ScriptedMapping(of, call);
        const auto runtime = window.Runtime();
        const auto view = agent.session.PlacementView();
        Expect(runtime && SameMappingBits(runtime->Status().placement.mapping, expected), label + ": the window's P is the script's answer of call " + std::to_string(call));
        Expect(view && SameMappingBits(view->mapping, expected), label + ": the Agent's P is the script's answer of call " + std::to_string(call));
    };
    const auto reasons_are = [&](int call, LiveFullReason reason, const std::string& label) {
        Expect(window_script->Reason(call) == reason && agent_script->Reason(call) == reason,
            label + ": call " + std::to_string(call) + " of each side ran for the same reason (" + std::string(LiveFullReasonCode(reason)) + ")");
    };

    // 1. The start of the first session: one estimate.
    ClearBothLogs(window);
    Expect(StartBoth(window, agent), "scripted: both start");
    Expect(BothSettled(window, agent, LivePlacementSource::auto_start, 2), "scripted, start: both drew the estimate at the start (auto-start, serial 2)");
    ExpectSameSaid(window, agent, "scripted, start");
    mapping_is(base, 1, "scripted, start");
    reasons_are(1, LiveFullReason::session_start, "scripted, start");
    Expect(WindowSaid(window).state.find("位置を確定しました（自動・開始時）") != std::string::npos, "scripted, start: the state row says that the position was set at the start");
    ExpectSameLines(window, "scripted, start");

    // 2. The button.
    ClearBothLogs(window);
    Expect(window.PressEstimate().kind == LiveEstimatePressResult::answered, "scripted, button: the window's button asks for an estimate");
    Expect(agent.session.AskEstimate(AgentSerial(agent)), "scripted, button: the Agent's button is taken");
    Expect(BothSettled(window, agent, LivePlacementSource::auto_button, 3), "scripted, button: both drew the button's estimate (auto-button, serial 3)");
    ExpectSameSaid(window, agent, "scripted, button");
    mapping_is(base, 2, "scripted, button");
    reasons_are(2, LiveFullReason::button, "scripted, button");
    Expect(WindowSaid(window).state.find("位置を確定しました（自動・ボタン）") != std::string::npos, "scripted, button: the state row says that the button set the position");
    ExpectSameLines(window, "scripted, button");

    // 3. A second press while the estimate runs: taken, adds nothing, said the same.
    ClearBothLogs(window);
    hold(true);
    Expect(window.PressEstimate().kind == LiveEstimatePressResult::answered, "scripted, running: the window's button asks for an estimate");
    Expect(agent.session.AskEstimate(AgentSerial(agent)), "scripted, running: the Agent's button is taken");
    Expect(PumpBoth(window, agent, [&] { return window_script->calls.load() == 3 && agent_script->calls.load() == 3; }), "scripted, running: both estimates run");
    Expect(PumpBoth(window, agent, [&] { return WindowSaid(window).state == "自動合成中です…" && AgentSaid(agent).state == "自動合成中です…"; }, 5000),
        "scripted, running: both say that the estimate runs");
    ExpectSameSaid(window, agent, "scripted, running");
    const auto again = window.PressEstimate();
    Expect(again.kind == LiveEstimatePressResult::answered && again.answer == LiveAskResult::busy, "scripted, running: the window's second press is answered busy");
    Expect(agent.session.AskEstimate(AgentSerial(agent)), "scripted, running: the Agent's second press is taken");
    ExpectSameSaid(window, agent, "scripted, a second press while the estimate runs");
    hold(false);
    Expect(BothSettled(window, agent, LivePlacementSource::auto_button, 4), "scripted, running: both drew the estimate (auto-button, serial 4)");
    Expect(BothCalledOnly(window, agent, *window_script, *agent_script, 3), "scripted, running: the second press added no estimate on either side");
    ExpectSameSaid(window, agent, "scripted, after the estimate that ran");
    mapping_is(base, 3, "scripted, after the estimate that ran");
    ExpectSameLines(window, "scripted, a second press while the estimate runs");

    // 4. A hand step, then the button: the hand position is replaced by the estimate's.
    ClearBothLogs(window);
    (void)window.Step(LiveHandButton::right, false);
    Expect(Step(agent, WpdAgentV2Direction::Right, AgentSerial(agent), WpdAgentV2StepSize::Coarse) == "PressAccepted", "scripted, hand: the Agent's step is taken");
    Expect(BothSettled(window, agent, LivePlacementSource::manual, 5), "scripted, hand: both drew the hand position (manual, serial 5)");
    ExpectSameSaid(window, agent, "scripted, hand position");
    Expect(window.PressEstimate().kind == LiveEstimatePressResult::answered, "scripted, hand then button: the window's button asks for an estimate");
    Expect(agent.session.AskEstimate(AgentSerial(agent)), "scripted, hand then button: the Agent's button is taken");
    Expect(BothSettled(window, agent, LivePlacementSource::auto_button, 6), "scripted, hand then button: both replaced the hand position (auto-button, serial 6)");
    ExpectSameSaid(window, agent, "scripted, hand then button");
    mapping_is(base, 4, "scripted, hand then button");
    {
        const auto view = agent.session.PlacementView();
        Expect(view && !view->hand_entered.has_value() && !view->hand_base.has_value(), "scripted, hand then button: no hand mark is left");
    }
    ExpectSameLines(window, "scripted, hand then button");

    // 5. Live stops while the estimate runs: nothing is decided and the ask stays; the next session runs it once, and the one after it none.
    ClearBothLogs(window);
    hold(true);
    Expect(window.PressEstimate().kind == LiveEstimatePressResult::answered, "scripted, stopped: the window's button asks for an estimate");
    Expect(agent.session.AskEstimate(AgentSerial(agent)), "scripted, stopped: the Agent's button is taken");
    Expect(PumpBoth(window, agent, [&] { return window_script->calls.load() == 5 && agent_script->calls.load() == 5; }), "scripted, stopped: both estimates run");
    StopBoth(window, agent);
    Expect(PumpBoth(window, agent, [&] {
               const auto runtime = window.Runtime();
               const auto view = agent.session.PlacementView();
               return runtime && runtime->Status().placement.activity == LivePlacementActivity::requested && view &&
                   view->activity == LivePlacementActivity::requested && !agent.session.LanesRunning();
           }, 20000),
        "scripted, stopped: on both sides the ask stays after the stop");
    hold(false);
    ExpectSameSaid(window, agent, "scripted, stopped while the estimate ran");
    Expect(BothCalledOnly(window, agent, *window_script, *agent_script, 5), "scripted, stopped: nothing runs while Live is stopped");
    Expect(StartBoth(window, agent), "scripted, stopped: both start again");
    Expect(BothSettled(window, agent, LivePlacementSource::auto_button, 7), "scripted, stopped: both ran the ask once in the next session (auto-button, serial 7)");
    ExpectSameSaid(window, agent, "scripted, the session after the stop");
    mapping_is(base, 6, "scripted, the session after the stop");
    reasons_are(6, LiveFullReason::button, "scripted, the session after the stop");
    StopBoth(window, agent);
    Expect(StartBoth(window, agent), "scripted, stopped: both start once more");
    Expect(BothSettled(window, agent, LivePlacementSource::auto_button, 7), "scripted, stopped: the session after that draws P and asks for none");
    Expect(BothCalledOnly(window, agent, *window_script, *agent_script, 6), "scripted, stopped: the ask ran once, and no more");
    ExpectSameSaid(window, agent, "scripted, the second session after the stop");
    ExpectSameLines(window, "scripted, a stop while the estimate runs");

    // 6. Another condition: its first session asks for one estimate (condition changed), from its own base pose. The other condition is a first
    // revision of another region: one that no person set by hand (the tool writes the base pose of a first revision as the zero pose whatever the
    // region is; a condition with a base pose of its own is scene 7).
    ClearBothLogs(window);
    StopBoth(window, agent);
    const auto other = MakeSettings("agree-scripted-other", false, kOtherRegion, true);
    RemoveAll(folder);
    CopyFolder(other, folder);
    const auto other_base = BasePoseOf(folder);
    Expect(StartBoth(window, agent), "scripted, another condition: both start");
    Expect(PumpBoth(window, agent, [&] { return window_script->calls.load() == 7 && agent_script->calls.load() == 7; }), "scripted, another condition: both estimate once");
    reasons_are(7, LiveFullReason::condition_reloaded, "scripted, another condition");
    std::optional<std::uint64_t> serial;
    Expect(PumpBoth(window, agent, [&] {
               const auto runtime = window.Runtime();
               if (!runtime) return false;
               const auto mine = runtime->Status().placement;
               if (mine.source != LivePlacementSource::auto_start || mine.activity != LivePlacementActivity::idle) return false;
               if (!WindowSettled(window, mine.source, mine.serial) || !AgentSettled(agent, mine.source, mine.serial)) return false;
               serial = mine.serial;
               return true;
           }),
        "scripted, another condition: both drew the estimate of the new condition (auto-start, the same serial)");
    ExpectSameSaid(window, agent, "scripted, another condition");
    mapping_is(other_base, 7, "scripted, another condition");
    StopBoth(window, agent);
    Expect(StartBoth(window, agent), "scripted, another condition: both start once more");
    Expect(serial && BothSettled(window, agent, LivePlacementSource::auto_start, *serial), "scripted, another condition: the next session draws P");
    Expect(BothCalledOnly(window, agent, *window_script, *agent_script, 7), "scripted, another condition: the next session asks for none");
    ExpectSameLines(window, "scripted, another condition");

    // 7. A condition whose position a person kept (#471): its revision in force is a manual adjustment, with a base pose of its own. Its first
    // session asks for no estimate on either side: both draw the condition's own position and say so with the same sentence. The button works as
    // before, and its estimate starts from the base pose that was kept.
    ClearBothLogs(window);
    StopBoth(window, agent);
    const auto kept = MakeSettingsWithMovedBase("agree-scripted-kept", kOtherRegion);
    RemoveAll(folder);
    CopyFolder(kept, folder);
    const auto kept_base = BasePoseOf(folder);
    Expect(!SamePoseBits(kept_base, other_base), "scripted, kept by hand: its base pose is another one");
    Expect(StartBoth(window, agent), "scripted, kept by hand: both start");
    std::optional<std::uint64_t> kept_serial;
    Expect(PumpBoth(window, agent, [&] {
               const auto runtime = window.Runtime();
               if (!runtime) return false;
               const auto mine = runtime->Status().placement;
               if (mine.source != LivePlacementSource::fixed_condition || mine.activity != LivePlacementActivity::idle) return false;
               if (!WindowSettled(window, mine.source, mine.serial) || !AgentSettled(agent, mine.source, mine.serial)) return false;
               kept_serial = mine.serial;
               return true;
           }),
        "scripted, kept by hand: both draw the condition's own position (fixed-condition, the same serial)");
    Expect(BothCalledOnly(window, agent, *window_script, *agent_script, 7), "scripted, kept by hand: the first session asks for no estimate on either side");
    ExpectSameSaid(window, agent, "scripted, kept by hand");
    {
        const auto w = WindowSaid(window);
        const auto a = AgentSaid(agent);
        Expect(w.view && w.view->condition_kept_by_hand && a.view && a.view->condition_kept_by_hand, "scripted, kept by hand: both know that a person kept the position");
        const std::string sentence = "Cは手で合わせて校正に入れた位置で描いています。自動では動かしません。映像から合わせ直す時は［自動調整］を押してください";
        Expect(w.state.find(sentence) != std::string::npos && a.state.find(sentence) != std::string::npos,
            "scripted, kept by hand: both say that the position is the one kept by hand and is not moved (window [" + w.state + "]; agent [" + a.state + "])");
    }
    ExpectSameLines(window, "scripted, kept by hand");
    Expect(window.PressEstimate().kind == LiveEstimatePressResult::answered, "scripted, kept by hand, button: the window's button asks for an estimate");
    Expect(agent.session.AskEstimate(AgentSerial(agent)), "scripted, kept by hand, button: the Agent's button is taken");
    Expect(kept_serial && BothSettled(window, agent, LivePlacementSource::auto_button, *kept_serial + 1),
        "scripted, kept by hand, button: both drew the button's estimate (auto-button, the next serial)");
    Expect(BothCalledOnly(window, agent, *window_script, *agent_script, 8), "scripted, kept by hand, button: one estimate on each side");
    ExpectSameSaid(window, agent, "scripted, kept by hand, button");
    mapping_is(kept_base, 8, "scripted, kept by hand, button");
    reasons_are(8, LiveFullReason::button, "scripted, kept by hand, button");
    ExpectSameLines(window, "scripted, kept by hand, button");
    Expect(!window_script->hold_expired && !agent_script->hold_expired, "scripted: no hold of an entrance ran out");
    StopBoth(window, agent);
    RemoveAll(other);
    RemoveAll(kept);
    RemoveAll(folder);
}

// A condition without registration.live, with the entrance given on both sides: nothing is estimated at the start, the button does nothing on either
// side (the window's is "disabled", the Agent's is not taken: EstimateAvailable is false, which the stage 3 session answers with autoAdjustUnavailable),
// and the band says what the window's state row and notice say. The window says no sentence of its own for a press it cannot take; the refusal of the
// pipe is a code of the stage 3 agreement with a fixed sentence (RefusalText), which the window has no counterpart of, so it is not compared here.
void NoLiveEstimateInTheCondition() {
    const auto folder = MakeSettings("agree-no-live", false, kRegion, false);
    auto window_script = std::make_shared<ScriptedEstimate>(), agent_script = std::make_shared<ScriptedEstimate>();
    WindowAssembly window(folder, ScriptedEntrance(window_script));
    Agent agent(AgentBoundaries(folder, ScriptedEntrance(agent_script)));
    ClearBothLogs(window);
    Expect(StartBoth(window, agent), "no live estimate: both start");
    Expect(BothSettled(window, agent, LivePlacementSource::fixed_condition, 1), "no live estimate: both draw the condition's position (serial 1)");
    Expect(window.Runtime() && !window.Runtime()->Enabled() && agent.session.EstimateConnected() && !agent.session.EstimateAvailable(),
        "no live estimate: neither runtime estimates, although the Agent has the entrance");
    const auto press = window.PressEstimate();
    Expect(press.kind == LiveEstimatePressResult::disabled && !press.Taken(), "no live estimate: the window's button does nothing");
    Expect(!agent.session.AskEstimate(1), "no live estimate: the Agent's button is not taken");
    Expect(BothCalledOnly(window, agent, *window_script, *agent_script, 0), "no live estimate: no estimate runs on either side");
    ExpectSameSaid(window, agent, "no live estimate");
    ExpectSameLines(window, "no live estimate");
    StopBoth(window, agent);
    RemoveAll(folder);
}

// ---------------------------------------------------------------------------------------------------------------------
// The scenes with the real estimator.
// ---------------------------------------------------------------------------------------------------------------------
// The textured frames of the harness and the harness's condition (an 18 x 8 mm region): what the estimate comes to is not set in advance. Both sides
// are compared, whatever it is, and the file says what it was.
void RealEstimatorOnTexturedFrames() {
    const auto folder = MakeSettings("agree-real-textured", false, kRegion, true);
    WindowAssembly window(folder, ConnectedLiveEstimatorEntrance());
    Agent agent(AgentBoundaries(folder, ConnectedLiveEstimatorEntrance()));
    ClearBothLogs(window);
    Expect(StartBoth(window, agent), "real, textured: both start");
    Expect(PumpBoth(window, agent, [&] {
               const auto window_jobs = SharedLines(window.Lines(), "C live_registration job=", false);
               return !window_jobs.empty() && LogHas("C live_registration job=full reason=session-start");
           }, 180000),
        "real, textured: both ran the estimate at the start");
    const auto serial = BothSettledAfterTheEstimate(window, agent);
    Expect(serial.has_value(), "real, textured: both settled after the estimate");
    ExpectSameSaid(window, agent, "real, textured, start");
    ExpectSameLines(window, "real, textured, start");
    if (const auto runtime = window.Runtime()) {
        const auto view = runtime->Status().placement;
        std::cerr << "  real, textured: the estimate at the start came to " << (view.source == LivePlacementSource::auto_start ? "a position" : "no position")
                  << Joined(SharedLines(window.Lines(), "C live_registration job=", false)) << std::endl;
    }
    StopBoth(window, agent);
    RemoveAll(folder);
}

// A condition of the side-by-side rig (pair_review_synthetic.hpp: two cameras side by side, 10 pixels per mm, the lens of that profile) over a region
// across the overlap, made by the development tool with a policy of this file (the limits of the live view are the estimator tests' LiveLimits; the
// band reaches far enough past the guard on C's grid). Numbers of this file, not product values.
constexpr std::array<long long, 4> kDrawnRegion{575000, 60000, 725000, 420000};
constexpr std::uint32_t kDrawnDpi = 254;
std::string DrawnPolicy() {
    const std::string limits = "{\"brownLoweAlpha\":8,\"brownLoweBeta\":0.3,\"minimumUniqueBlocks\":2,\"maximumPredictionSigmaPx\":1,\"maximumResidualRmsPx\":0.5,"
                               "\"maximumResidualP95Px\":1,\"maximumBinBiasPx\":0.5,\"convergencePx\":0.02,\"startAgreementPx\":0.3}";
    const std::string live = "{\"brownLoweAlpha\":8,\"brownLoweBeta\":0.3,\"minimumUniqueBlocks\":3,\"maximumPredictionSigmaPx\":0.25,\"maximumResidualRmsPx\":0.3,"
                             "\"maximumResidualP95Px\":0.6,\"maximumBinBiasPx\":0.25,\"convergencePx\":0.05,\"startAgreementPx\":0.25}";
    return "{\"schema\":\"a0.wpd-registration-policy.v1\",\"registration\":{\"envelope\":{\"positionMm\":10,\"rotationDeg\":2,\"tiltDeg\":1,\"heightPercent\":5},"
           "\"limits\":" + limits + ",\"geometry\":{\"omegaMarginPx\":8,\"guardPx\":72,\"bandHalfWidthPx\":640},\"surfaceEnvelope\":{\"heightMm\":40,\"tiltDeg\":8},"
           "\"applyBeyondEnvelope\":true,\"surfaceScaleWarnPercent\":null,\"parallax\":{\"maxLiftMm\":1},\"live\":{\"limits\":" + live + "}},"
           "\"seamGate\":{\"limitPx\":1,\"guardBandPx\":0.25},\"revisionRules\":{\"manualAdjustmentMaxSeamPx\":null}}";
}
fs::path MakeDrawnSettings(const std::string& name) {
    const auto root = NewFolder(name);
    WriteAll(root / "wpd-registration-policy.json", DrawnPolicy());
    const auto source = NewFolder(name + "-profile");
    const auto profile_file = source / "rig-profile.json";
    WriteAll(profile_file, synthetic::ProfileText(ReadAll(profile_path), false));
    FixedConditionV3Request request;
    request.settings_folder = root;
    request.kind = m2::FixedCompositeRevisionKind::created;
    request.profile = profile_file;
    request.region_um = kDrawnRegion;
    request.dpi = kDrawnDpi;
    request.layer_two = m2::LayerTwoStrainDesignV3{64.0, 0.5};
    const auto made = MakeToolCondition(request);
    Expect(made.made, name + ": the tool made the condition v3 of the side-by-side rig: " + made.message);
    RemoveAll(source);
    return root;
}
// A Live View frame of one camera: live pixel (u, v) is raw pixel ((u - offset) / scale) of S (live = scale * raw + offset, sample indices), the paper
// point that the profile's camera sees there, and the wave pattern of the estimator's tests at that point, moved by (shift_x_mm, shift_y_mm) first (the
// paper that camera B sees is not where the condition has it). BGRA, as the cameras publish.
constexpr double kShiftXMm = 2.4, kShiftYMm = -1.2;
Pixels DrawnFrame(const render::CameraProjection& camera, const m2::StillToLiveMapping& s, const parallax_scene::Sheet& sheet, double shift_x_mm,
    double shift_y_mm) {
    Pixels frame;
    frame.width = kFrameWidth;
    frame.height = kFrameHeight;
    frame.bytes.assign(static_cast<std::size_t>(kFrameWidth) * kFrameHeight * 4, 0);
    for (UINT v = 0; v < kFrameHeight; ++v)
        for (UINT u = 0; u < kFrameWidth; ++u) {
            const render::Point raw{(static_cast<double>(u) - s.offset_x) / s.scale_x, (static_cast<double>(v) - s.offset_y) / s.scale_y};
            render::Point document{};
            double value = 232;
            if (m2::TryDocumentPointOfRawPixel(camera, raw, document)) value = sheet(document.x - shift_x_mm, document.y - shift_y_mm);
            const auto level = static_cast<BYTE>(std::clamp(std::lround(value), 0L, 255L));
            auto* px = &frame.bytes[(static_cast<std::size_t>(v) * kFrameWidth + u) * 4];
            px[0] = px[1] = px[2] = level;
        }
    return frame;
}
void RealEstimatorOnDrawnFrames() {
    const auto folder = MakeDrawnSettings("agree-real-drawn");
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    Expect(source.loaded_v3.has_value() && source.loaded_v3->condition.registration.live.has_value(), "real, drawn: the condition has registration.live");
    if (!source.loaded_v3) {
        RemoveAll(folder);
        return;
    }
    // S of the plan that both sides choose for the frame size (ChooseLiveComposite with the build's S, as the window and the Agent call it).
    const auto choice = ChooseLiveComposite(source, kMount, kFrameWidth, kFrameHeight);
    Expect(choice.mode == PreviewCMode::fixed_composite && choice.plan.live != nullptr, "real, drawn: the condition draws a registered C at the frame size");
    if (choice.mode != PreviewCMode::fixed_composite) {
        RemoveAll(folder);
        return;
    }
    const auto& parameters = source.loaded_v3->profile.parameters;
    const auto sheet = parallax_scene::WaveSheet(7, 40);
    const auto before = WorldFrames();
    {
        auto a = DrawnFrame(parameters.camera_a, choice.plan.view_maps.camera_a, sheet, 0.0, 0.0);
        auto b = DrawnFrame(parameters.camera_b, choice.plan.view_maps.camera_b, sheet, kShiftXMm, kShiftYMm);
        std::lock_guard lock(world.mutex);
        world.a = std::move(a);
        world.b = std::move(b);
    }
    const auto base = source.loaded_v3->condition.base_pose;
    {
        WindowAssembly window(folder, ConnectedLiveEstimatorEntrance());
        Agent agent(AgentBoundaries(folder, ConnectedLiveEstimatorEntrance()));
        ClearBothLogs(window);
        Expect(StartBoth(window, agent), "real, drawn: both start");
        const auto start = BothSettledAfterTheEstimate(window, agent);
        Expect(start.has_value(), "real, drawn: both settled after the estimate at the start");
        const bool same_start = ExpectSameSaid(window, agent, "real, drawn, start");
        ExpectSameLines(window, "real, drawn, start");
        std::optional<m2::RegisteredMapping> decided;
        if (const auto runtime = window.Runtime()) {
            const auto view = runtime->Status().placement;
            const bool placed = view.source == LivePlacementSource::auto_start && view.serial == 2 && view.outcome == LivePlacementOutcomeKind::placed;
            Expect(placed, std::string("real, drawn: the estimate at the start decided a position (") +
                (same_start ? "both sides agree on what it came to, so the frames of this file may be what does not let it decide" : "the sides disagree as well") +
                "): " + Joined(SharedLines(window.Lines(), "C live_registration job=", false)));
            if (placed) {
                decided = view.mapping;
                Expect(!SamePoseBits(view.mapping.pose, base), "real, drawn: the decided position is not the condition's base pose");
            }
        }
        if (decided) {
            // The button: a full estimate from the condition's base pose on the same frames. The same frames give the same estimate.
            ClearBothLogs(window);
            Expect(window.PressEstimate().kind == LiveEstimatePressResult::answered, "real, drawn, button: the window's button asks for an estimate");
            Expect(agent.session.AskEstimate(AgentSerial(agent)), "real, drawn, button: the Agent's button is taken");
            Expect(BothSettled(window, agent, LivePlacementSource::auto_button, 3), "real, drawn, button: both drew the button's estimate (auto-button, serial 3)");
            ExpectSameSaid(window, agent, "real, drawn, button");
            ExpectSameLines(window, "real, drawn, button");
            const auto view = agent.session.PlacementView();
            Expect(view && SameMappingBits(view->mapping, *decided), "real, drawn, button: the same frames gave the position of the start again, to the bit");
        }
        StopBoth(window, agent);
    }
    {
        std::lock_guard lock(world.mutex);
        world.a = before.first;
        world.b = before.second;
    }
    RemoveAll(folder);
}

}  // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc != 3) throw std::invalid_argument("expected the repository root and the shared rig profile v2 fixture folder");
        const fs::path root = argv[1], fixtures = argv[2];
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        const auto step = [](const char* name) { std::cerr << "[" << name << "]" << std::endl; };
        step("the window calls the shared functions");
        WindowCallsTheSharedFunctions(root);
        step("the scripted entrance");
        ScriptedAgreement();
        step("a condition without a live estimate");
        NoLiveEstimateInTheCondition();
        step("the real estimator on textured frames");
        RealEstimatorOnTexturedFrames();
        step("the real estimator on drawn frames");
        RealEstimatorOnDrawnFrames();
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << std::endl;
    }
    std::cout << checks << " checks, " << failures << " failures" << std::endl;
    return failures ? 1 : 0;
}
