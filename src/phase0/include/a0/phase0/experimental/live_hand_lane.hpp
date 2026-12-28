#pragma once
// The hand steps of the live C without a window: how a press of a hand button is taken, how presses that come while a check runs are added up,
// when the sum is checked, what is checked again, what is dropped and what the sentence says, the checks that the runtime is given, the
// configuration of the runtime of a session (LiveRuntimeConfigFor) and the buttons "自動に戻す" and "自動調整" (PressEstimate). The
// development preview calls these functions from its buttons and its timer and keeps the buttons, the layout and the capture's own rows to
// itself; any other host that lets a person move C by hand calls the same functions, so that a hand step is taken in one place of C++.
//
// What this header does not hold: a window, a device context, a message, a timer, a file or an environment variable. The runtime that it
// steps, the plan that is drawn, whether Live stops, the log and the time come from the host (LiveHandHost); every call is made by one thread
// at a time (the window's UI thread, or a host's lock), and the check runs on a thread of its own and returns its result by a future.
//
// How a press goes (the same as the window always did):
//  - A press never runs the check on the caller's thread: the check of a full-size position scans the full-size output and takes a moment. One
//    check runs at a time, holding no lock. A press that comes while it runs is not dropped: its counts are added to the ones that wait, and
//    when the check ends, the sum is checked once (so a burst of presses moves by as many steps as were pressed and costs one check more).
//  - The same holds while the position that a check was given (`undrawn`) is not on the screen yet (it waits to be drawn, or it is P and the
//    picture was not drawn with it): the machine refuses a check made against a picture that is not drawn with P, so such a press waits too, and
//    the sum is checked once the screen is drawn with P (RouteLiveHandPress). A picture that is not drawn with P for another reason (an
//    estimate's position, a shot's, a session that began) is not waited for: the machine refuses the press and the sentence says so, so that a
//    press made against the picture before it is never added on top of a position it did not see. A check that refuses takes what waited with
//    it, and the position stays as it was.
//  - A check that was overtaken (P or the position that waits changed meanwhile, or the table was laid again under the picture it began with) is
//    checked again with what waits, a few times (kLiveHandStaleRetries), once the screen is drawn with P.
//  - What waited is dropped, with a sentence and a log line (C ui_live_hand_presses_dropped), when Live stops, a session begins, a pair capture
//    is taken, or the position is not drawn in time (kLiveHandRunWaitLimit).
//  - A press that carries the serial of the picture the person saw (`seen_serial`) is judged first: a picture older than the last change of P
//    that no hand step made (NoteNonHandPlacementChange) is refused, and so is a serial that P has not reached. The window sees the screen
//    itself and gives none.
#include "a0/m2/experimental/confirmed_position_check.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/m2/experimental/seam_blend.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "a0/phase0/experimental/live_placement.hpp"
#include "a0/phase0/experimental/live_registration_display.hpp"
#include "a0/phase0/experimental/live_registration_runtime.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <locale>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// How long a run that waits for the position of the run before to be drawn is waited for, and how many times a check that was overtaken is run
// again.
inline constexpr std::chrono::seconds kLiveHandRunWaitLimit{5};
inline constexpr unsigned kLiveHandStaleRetries=3;
// The number of threads that the scan of a check uses; the answer does not depend on it. Four: the scan of a full-size position is long on one
// thread, and threads past the cores of a four-core machine add CPU time for little.
inline constexpr unsigned kLiveHandScanThreads=4;

// The sentence of a press whose picture was older than the last change that no hand step made (provisional wording).
[[nodiscard]] inline std::string LiveHandSeenSerialStaleText(){
    return "画面の映像が古い間に押されたので、動かしませんでした。もう一度押してください";
}

// ---- The checks that the runtime is given (the same ones that a capture makes) ----------------------------------------------------------
// The cover check of a full-size position scans the whole output, and a burst of them would starve the Live view: the checks of a hand press and of
// an estimate's position go through one gate, one at a time. The Live threads (two cameras and the loop of C) run beside it while it scans.
struct LiveCoverGate {
    std::mutex gate;
    // What passes the gate: how many are inside it now and at most, how many went in and how many wait at it. A smoke may hold a check inside the
    // gate (`hold`) to see that the other one waits.
    std::atomic<int> inside{0},peak{0},entered{0},waiting{0};
    std::function<void()> hold;
    // One check inside the gate, counted while it holds it.
    class Entry {
    public:
        explicit Entry(LiveCoverGate& owner):owner_(owner){
            ++owner_.waiting;lock_=std::unique_lock<std::mutex>(owner_.gate);--owner_.waiting;
            const int now=++owner_.inside;++owner_.entered;
            int highest=owner_.peak.load();while(highest<now && !owner_.peak.compare_exchange_weak(highest,now)){}
            if(owner_.hold)owner_.hold();
        }
        ~Entry(){--owner_.inside;}
        Entry(const Entry&)=delete;
        Entry& operator=(const Entry&)=delete;
    private:
        LiveCoverGate& owner_;
        std::unique_lock<std::mutex> lock_;
    };
};
// How many checks of a hand step run at once, at most, and in all.
struct LiveHandCheckCounters {std::atomic<int> running{0},peak{0},total{0};};

// The check of a hand step that the runtime is given: the checks of a capture on the condition's profile, through `gate`. `gate` outlives the check.
[[nodiscard]] inline LiveHandChecker MakeLiveHandChecker(const a0::m2::experimental::LoadedFixedCompositeConditionV3& loaded,LiveCoverGate& gate,
    unsigned scan_threads=kLiveHandScanThreads){
    namespace m2x=a0::m2::experimental;
    const auto parameters=std::make_shared<const a0::m2::render::DocumentRenderParameters>(loaded.profile.parameters);
    const auto seam_column=loaded.condition.seam.column;
    const auto base_pose=loaded.condition.base_pose;
    const auto envelope=loaded.condition.registration.envelope;
    return [parameters,seam_column,base_pose,envelope,scan_threads,&gate](const m2x::RegisteredMapping& hand_base,const m2x::HandCounts& total){
        m2x::HandStepInput input;
        input.parameters=parameters.get();input.seam_column=seam_column;input.base_pose=base_pose;input.envelope=envelope;
        input.hand_base=hand_base;input.total=total;input.threads=scan_threads;
        const LiveCoverGate::Entry entry(gate);
        const auto verdict=m2x::CheckHandStep(input);
        LiveHandCheck check;
        check.mapping=verdict.mapping;
        check.seam_covered=!verdict.cover_checked || verdict.seam_covered;check.output_covered=!verdict.cover_checked || verdict.output_covered;
        switch(verdict.status){
        case m2x::HandStepStatus::accepted:check.status=LiveHandCheck::Status::accepted;break;
        case m2x::HandStepStatus::refused_envelope:
            check.status=LiveHandCheck::Status::refused_envelope;
            for(const auto& c:verdict.components)if(c.exceeded)check.exceeded.emplace_back(m2x::content_registration::EnvelopeComponentCode(c.component));
            break;
        case m2x::HandStepStatus::refused_cover:check.status=LiveHandCheck::Status::refused_cover;break;
        case m2x::HandStepStatus::refused_unsolvable:check.status=LiveHandCheck::Status::refused_unsolvable;break;
        }
        return check;
    };
}
// The check that an estimate's position passes before it is drawn: the cover check of a capture (profile, seam column, the design's blend width).
[[nodiscard]] inline LiveMappingChecker MakeLiveMappingChecker(const a0::m2::experimental::LoadedFixedCompositeConditionV3& loaded,LiveCoverGate& gate,
    unsigned scan_threads=kLiveHandScanThreads){
    namespace m2x=a0::m2::experimental;
    const auto parameters=std::make_shared<const a0::m2::render::DocumentRenderParameters>(loaded.profile.parameters);
    const auto seam_column=loaded.condition.seam.column;
    return [parameters,seam_column,scan_threads,&gate](const m2x::RegisteredMapping& mapping){
        const LiveCoverGate::Entry entry(gate);
        const auto cover=m2x::CheckRegisteredMappingCover(*parameters,mapping,seam_column,m2x::kSeamBlendDesign,scan_threads);
        std::vector<std::string> failed;
        if(!cover.seam_covered)failed.emplace_back(kLivePositionSeamOutsideOverlapReason);
        if(!cover.output_covered)failed.emplace_back(kLivePositionOutputUncoveredReason);
        return failed;
    };
}
// Counts how many checks run at once around whichever check the runtime was given. `counters` outlives the check.
[[nodiscard]] inline LiveHandChecker CountedLiveHandChecker(LiveHandChecker inner,LiveHandCheckCounters& counters){
    if(!inner)return inner;
    return [inner=std::move(inner),&counters](const a0::m2::experimental::RegisteredMapping& base,const a0::m2::experimental::HandCounts& total){
        const int now=++counters.running;++counters.total;
        int peak=counters.peak.load();while(peak<now && !counters.peak.compare_exchange_weak(peak,now)){}
        struct Done{LiveHandCheckCounters& counters;~Done(){--counters.running;}} done{counters};
        return inner(base,total);
    };
}

// ---- The runtime of a session (the same for every host) -----------------------------------------------------------------------------
// What a host gives the runtime of a session besides the condition. The checks are made by the host (MakeLiveHandChecker, MakeLiveMappingChecker,
// through its own gate), so that it can count them or give a test's own.
struct LiveRuntimeSetup {
    a0::m2::experimental::MountOrientation mount{a0::m2::experimental::MountOrientation::normal};
    std::optional<LivePlacementMachine> placement;   // the machine of the sessions before: P is carried across them (empty: none)
    LiveHandChecker hand_check;                      // the check of a hand step
    LiveMappingChecker mapping_check;                // the check of an estimate's position before it is drawn
    std::function<void(const std::string&)> log;     // one line per event; may be empty
    std::optional<LiveTrackerDesign> design;         // empty: the runtime's own (kLiveTrackerDesignDraft)
    // The host has an entrance of the estimate to give the worker. False: the machine is told that the condition has no live estimate, so that no
    // estimate is ever asked for (at the start of a session or by a button), whatever the condition says.
    bool estimate_connected{true};
    // The quarter turns of the two placed cameras by side (empty: both `mount`), copied into the runtime's configuration.
    std::optional<a0::m2::experimental::SideTurns> turns;
    // Which camera stands on each side (empty: the order of today, camera A on the left), copied into the runtime's configuration. Only the names
    // of the cameras in the lines of the log are read from it; the machine of the position above (`placement`) is a different thing.
    std::optional<a0::m2::experimental::RigPlacement> rig_placement;
    // The condition given is one made in memory for a placement that is not the condition's own (#463). False: the condition as it was read.
    bool provisional{false};
};
// The configuration of the runtime of a session for a condition v3, as the development preview has always made it: the condition's base pose and file,
// a live estimate when the condition has registration.live (and the host has the entrance), and the position of the sessions before. A condition that has
// a live estimate is never given an estimate that goes unchecked: a missing check is a mistake of the setup, not a pass (std::logic_error).
[[nodiscard]] inline LiveRegistrationRuntime::Config LiveRuntimeConfigFor(const a0::m2::experimental::LoadedFixedCompositeConditionV3& loaded,LiveRuntimeSetup setup){
    LiveRegistrationRuntime::Config config;
    if(setup.design)config.design=*setup.design;
    config.base_pose=loaded.condition.base_pose;
    config.live_enabled=loaded.condition.registration.live.has_value() && setup.estimate_connected;
    // #471: a revision that keeps a position set by hand. A host that draws a placement that is not the condition's own gives a condition made
    // in memory for it, and says so (`provisional`): that one is nobody's kept position.
    config.position_kept_by_hand=!setup.provisional &&
        loaded.condition.revision.change.kind==a0::m2::experimental::FixedCompositeRevisionKind::manual_adjustment;
    config.photo_correction_offered=loaded.condition.registration.photo_correction.has_value();
    config.mount=setup.mount;
    config.turns=setup.turns;
    config.rig_placement=setup.rig_placement;
    config.condition_sha256=loaded.file_sha256;
    config.placement=std::move(setup.placement);
    config.hand_check=std::move(setup.hand_check);
    config.mapping_check=std::move(setup.mapping_check);
    if(config.live_enabled && (!config.mapping_check || !config.hand_check))throw std::logic_error("the live registration needs its position checks");
    config.log=std::move(setup.log);
    return config;
}

// ---- What the lane reads of its host ----------------------------------------------------------------------------------------------------
// `log` and `redact` are copied when a check starts and are called from the check's thread until ~LiveHandLane returns: whatever they point at
// must live longer than the lane. The others are called by the thread that calls the lane.
struct LiveHandHost {
    // The runtime that a press steps (empty: no session).
    std::function<std::shared_ptr<LiveRegistrationRuntime>()> runtime;
    // The plan that the screen was drawn with, now.
    std::function<std::shared_ptr<const FixedPreviewPlan>()> drawn_plan;
    // Live is stopping, and the host is closing. Both are read when they matter, not once per call.
    std::function<bool()> stopping,closing;
    // One line of the log.
    std::function<void(const std::string&)> log;
    // The text of an exception that a check threw, made fit for the log (no path in it). Empty: the text as it is, with the log's own cleaning only.
    std::function<std::string(std::string_view)> redact;
    // Presses that Live's stop dropped: the host says them in its own rows.
    std::function<void(unsigned)> live_stop_lost;
    // The time. Empty: the steady clock.
    std::function<std::chrono::steady_clock::time_point()> now;
    // The host has the button "自動調整" (the development preview, and the operator app's camera agent when the entrance of the estimate was given to
    // it). A host without it gets refusals that do not name it.
    bool estimate_button{true};
};

enum class LiveHandPressResult {
    no_session,             // no runtime: nothing was done
    refused_seen_stale,     // the picture the person saw was older than the last change that no hand step made
    refused_seen_ahead,     // the serial is one that P has not reached
    refused_capturing,      // a capture holds P while a check still runs
    queued,                 // added to the ones that wait
    refused_range,          // the sum that waits would leave the range
    started                 // a check began
};

// What the button "back to automatic" came to (LiveHandLane::PressReturnToAutomatic). `result` is the runtime's answer when `kind` is `answered`.
enum class LiveReturnPressResult {
    no_session,   // no runtime: nothing was done
    hand_busy,    // a check of a hand press runs or presses wait: not pressed through
    answered      // the runtime answered (accepted or refused, with its own outcome)
};
struct LiveReturnPress {
    LiveReturnPressResult kind{LiveReturnPressResult::no_session};
    LiveHandResult result;
};

// What the button "自動調整" came to (LiveHandLane::PressEstimate). `answer` is the runtime's answer when `kind` is `answered`.
enum class LiveEstimatePressResult {
    no_session,                 // no runtime: nothing was done and nothing is said
    disabled,                   // the runtime has no live estimate (the condition has no registration.live): nothing was done and nothing is said
    photo_correction_drawing,   // a position corrected from the photos waits to be drawn: not pressed through, and the sentence says why
    hand_busy,                  // a check of a hand press runs, presses wait, or a hand position is not on the screen yet: not pressed through
    answered                    // the runtime was asked for one estimate (accepted, busy: one is asked for or runs, capturing: a capture holds P)
};
struct LiveEstimatePress {
    LiveEstimatePressResult kind{LiveEstimatePressResult::no_session};
    LiveAskResult answer{LiveAskResult::busy};
    // Whether the press was taken as a press of the button at all (every kind but no_session and disabled): the window's answer to its button.
    [[nodiscard]] bool Taken() const {return kind!=LiveEstimatePressResult::no_session && kind!=LiveEstimatePressResult::disabled;}
};

class LiveHandLane {
public:
    using Clock=std::chrono::steady_clock;

    explicit LiveHandLane(LiveHandHost host):host_(std::move(host)){}
    LiveHandLane(const LiveHandLane&)=delete;
    LiveHandLane& operator=(const LiveHandLane&)=delete;
    // A check that is still running is waited for before the lane (and the host it reads) goes: the check's thread reads nothing of the lane's
    // members, but a host that is closing must not leave it running.
    ~LiveHandLane(){if(future.valid())future.wait();}

    // ---- State. The window's smokes and the capture's rows read and set these by their own names; nothing here is private. ----
    LiveHandStepSize step=LiveHandStepSize::coarse;   // the step switch of the window
    // What the last press or capture said that the state row keeps saying until something replaces it (UTF-8). A notice that the screen is not drawn
    // with the position yet goes once it is (notice_until_drawn); every notice goes when a session begins.
    std::string notice;
    bool notice_until_drawn=false;
    // While the refusal of the estimate button (LiveEstimateRefusedByHandText) is shown, what an accepted check of a hand press would have said instead:
    // it is said once the hand has stopped moving (LiveEstimateRefusalEndsWhenStill).
    std::string notice_after_hand;
    // A check in flight and what waits behind it. The thread of the check returns its result by the future.
    std::future<LiveHandResult> future;
    std::shared_ptr<LiveRegistrationRuntime> check_runtime;   // the runtime that the check runs on (kept alive until its result is taken)
    a0::m2::experimental::HandCounts queued;                  // the sum of the presses that came while a check ran
    unsigned queued_presses{};
    // What was checked last (the sum of the presses of that run) and the run that waits: a run starts only once the position of the run before is
    // drawn (the machine refuses a check that the drawing of the position before it overtook), and a check that was overtaken is run again, a few times.
    a0::m2::experimental::HandCounts last_delta;
    unsigned last_presses{};   // how many presses the check in flight (or the one that was overtaken) holds: 1 for a press, more for a run of presses that waited
    bool run_waits=false;
    Clock::time_point run_waits_since{};
    // A check was accepted and the screen is not drawn with its position yet: set when a check is accepted, taken down once the screen is drawn with P and
    // nothing waits to be drawn, and when a capture, the button of the estimate or a session begins. Only while it is set does a press wait for the screen
    // (RouteLiveHandPress); every other picture that is not drawn with P is refused by the machine.
    bool undrawn=false;
    // How the check in flight began (for LiveHandCheckIsEnteredAgain): the screen was drawn with P, and P's serial.
    bool began_drawn=false;
    std::uint64_t began_serial=0;
    unsigned stale_retries{};
    bool capture_dropped=false;   // a capture was requested while a check ran: its result is not reported
    // Presses that a capture did not take in (a pair: a check ran, they waited, or their position was not drawn; one camera: they waited): said in the
    // rows of the capture until its result row is written. Presses that Live's stop dropped: said in the row of the stop, or in the result row of a capture.
    unsigned capture_unentered_presses=0;
    bool capture_unentered_one_camera=false;   // the capture is one camera's: it does not hold P, so only the first sentence of the result row is true
    unsigned stop_lost_presses=0;
    // The serial of P when something other than a hand step last changed it. A press whose picture is older than this is refused (see Press).
    std::uint64_t last_non_hand_serial=0;
    // Smokes only: the lines of the hand buttons (C ui_live_hand*, C ui_live_estimate_requested) are copied here as well.
    std::vector<std::string>* log_tap=nullptr;

    void Log(const std::string& line){if(log_tap)log_tap->push_back(line);if(host_.log)host_.log(line);}
    // Something other than a hand step changed P (a new condition, a shot's position that was taken): its serial is now `serial`.
    void NoteNonHandPlacementChange(std::uint64_t serial){last_non_hand_serial=serial;}

    void SetNotice(const std::string& text,bool until_drawn=false){notice=text;notice_until_drawn=until_drawn && !text.empty();notice_after_hand.clear();}
    bool Busy() const {return future.valid() || run_waits;}

    // Presses that are lost without a press of theirs being refused by a check, or that go with a refused check: how many, and why (a code). The screen
    // says it in its own words.
    void LogPressesDropped(const char* reason,unsigned presses){
        if(!presses)return;
        Log(std::string("C ui_live_hand_presses_dropped reason=")+reason+" presses="+std::to_string(presses)+" quality_accepted=0");
    }
    // A position waits to be drawn: a hand step's, or one corrected from the photos (#437; while it waits the machine refuses a press, and P is about
    // to change, so a press waits for it as for a hand step's position).
    static bool WaitsToBeDrawn(const LiveStatus& status){return status.placement.hand_wanted.has_value() || status.placement.photo_corrected_wanted.has_value();}
    // The mark of a position that a check was given comes down once the screen is drawn with P and nothing waits to be drawn.
    void UpdateUndrawnMark(){
        if(!undrawn)return;
        const auto runtime=Runtime();
        if(!runtime){undrawn=false;return;}
        if(!WaitsToBeDrawn(runtime->Status()) && runtime->DrawnWithPlacement(DrawnPlan()))undrawn=false;
    }
    // The hand has stopped moving: no check runs, nothing waits, no accepted position waits to be drawn, and the screen is drawn with P (or the bake of P
    // failed, and the screen will not be).
    bool Still(){
        if(Busy() || queued_presses)return false;
        const auto runtime=Runtime();
        if(!runtime)return true;
        const auto status=runtime->Status();
        if(status.bake_failed)return true;
        return !WaitsToBeDrawn(status) && runtime->DrawnWithPlacement(DrawnPlan());
    }
    // The refusal of the estimate button is said until the hand has stopped moving; then what the checks meanwhile would have said is said (often nothing).
    void EstimateRefusalEndsWhenStill(){
        if(notice!=LiveEstimateRefusedByHandText() || !Still())return;
        const auto after=notice_after_hand;
        SetNotice(after);
    }
    // The notice of a press that found an estimate running goes once no estimate is asked for or running (#467).
    void EstimateBusyEndsWhenIdle(){
        if(notice!=LiveEstimateRefusedText(LiveAskResult::busy))return;
        const auto runtime=Runtime();
        if(!runtime || runtime->Status().placement.activity==LivePlacementActivity::idle)SetNotice({});
    }
    // What an accepted check (or a run that adds up to nothing) says: in place of the notice, or, while the refusal of the estimate button is shown, after it.
    void SayAfterHandStep(const std::string& text){
        if(notice==LiveEstimateRefusedByHandText())notice_after_hand=text;
        else SetNotice(text);
    }
    // Begins a check of `delta` (the sum of `presses` presses) on `runtime`, the one that the caller took this press or run on. The check's thread
    // reads the log and the redaction by value, never the lane.
    void Start(const std::shared_ptr<LiveRegistrationRuntime>& runtime,const a0::m2::experimental::HandCounts& delta,unsigned presses=1){
        check_runtime=runtime;last_delta=delta;last_presses=presses;
        const auto drawn=DrawnPlan();
        began_drawn=check_runtime->DrawnWithPlacement(drawn);began_serial=check_runtime->Status().placement.serial;
        // "Running" here is only that Live is not being stopped and the host is not closing. A camera that fell away, so that the pictures
        // stopped, is not looked at: a step that is accepted then is a position that waits, and the next session of Live bakes and draws it.
        const bool running=!Stopping() && !Closing();
        future=std::async(std::launch::async,[runtime,delta,drawn,running,log=host_.log,redact=host_.redact]{
            try{return runtime->HandStep(delta,drawn,running);}
            catch(const std::exception& error){
                LiveHandResult failed;failed.outcome=LiveHandOutcome::refused_error;failed.detail=error.what();
                const std::string text=redact?redact(error.what()):std::string(error.what());
                if(log)log(std::string("C live_hand_step result=error detail=")+LiveLogSafeText(text)+" quality_accepted=0");
                return failed;
            }
        });
    }
    // One press of a hand button. The check is never run here. RouteLiveHandPress says whether it starts a check now or waits with the others: it waits
    // while a check runs or a run waits, and while the position that a check was given is not on the screen yet (a press that came then used to be
    // refused as "not drawn" and was lost). `size`: the size of this press (empty: the step switch). `seen_serial`: the serial of the picture that
    // the person saw (empty: the host sees the screen itself and judges nothing).
    LiveHandPressResult Press(LiveHandButton button,std::optional<LiveHandStepSize> size=std::nullopt,std::optional<std::uint64_t> seen_serial=std::nullopt){
        namespace m2x=a0::m2::experimental;
        const auto runtime=Runtime();
        if(!runtime){if(host_.log)host_.log("C ui_live_hand refused=no-session");return LiveHandPressResult::no_session;}
        const LiveHandStepSize size_now=size?*size:step;
        static constexpr const char* names[]{"left","right","up","down","turn-counter-clockwise","turn-clockwise"};
        const auto delta=LiveHandCountsOf(button,size_now);
        if(seen_serial){
            const auto serial_now=runtime->Status().placement.serial;
            const bool stale=*seen_serial<last_non_hand_serial,ahead=*seen_serial>serial_now;
            if(stale || ahead){
                // Nothing is added and P's serial is not changed. A picture that is older than the last change of P that no hand step made says so; a
                // serial that P has not reached is a mistake of the one who sent it, and says the same, with another code in the log.
                std::ostringstream line;line.imbue(std::locale::classic());
                line<<"C ui_live_hand button="<<names[static_cast<int>(button)]<<" step="<<LiveHandStepSizeCode(size_now)<<" refused="<<(stale?"seen-serial-stale":"seen-serial-ahead")
                    <<" seen_serial="<<*seen_serial<<" last_non_hand_serial="<<last_non_hand_serial<<" serial="<<serial_now<<" quality_accepted=0";
                Log(line.str());
                SetNotice(LiveHandSeenSerialStaleText());
                return stale?LiveHandPressResult::refused_seen_stale:LiveHandPressResult::refused_seen_ahead;
            }
        }
        UpdateUndrawnMark();
        const auto status=runtime->Status();
        LiveHandPressContext context;
        context.busy=Busy();
        context.hand_wanted=WaitsToBeDrawn(status);
        context.drawn=runtime->DrawnWithPlacement(DrawnPlan());
        context.hand_undrawn=undrawn;
        context.bake_failed=status.bake_failed;
        context.capturing=status.placement.capturing;
        context.live_running=!Stopping() && !Closing();
        const auto route=RouteLiveHandPress(context);
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"C ui_live_hand button="<<names[static_cast<int>(button)]<<" step="<<LiveHandStepSizeCode(size_now)<<" delta_seam_dx_counts="<<delta.seam_dx<<" delta_seam_dy_counts="<<delta.seam_dy
            <<" delta_rotation_counts="<<delta.rotation<<" check_running="<<(context.busy?1:0)<<" awaiting_draw="<<((context.hand_wanted || (!context.drawn && context.hand_undrawn))?1:0)
            <<" route="<<LiveHandPressRouteCode(route);
        if(route==LiveHandPressRoute::refuse_capturing){
            // A capture holds P while a check still runs: the press cannot start and would only be dropped later, so it is refused now, with its sentence.
            LiveHandResult refused;refused.outcome=LiveHandOutcome::refused_capturing;
            SetNotice(LiveHandRefusalText(refused));
            line<<" queued=refused-capturing quality_accepted=0";Log(line.str());
            return LiveHandPressResult::refused_capturing;
        }
        if(route==LiveHandPressRoute::queue){
            // The press waits with the others (their sum is checked once: when this check ends, or when the screen is drawn with P).
            LiveHandPressResult result=LiveHandPressResult::queued;
            try{
                queued=m2x::AddHandCounts(queued,delta);++queued_presses;line<<" queued="<<queued_presses;
                if(!future.valid() && !run_waits){run_waits=true;run_waits_since=Now();}   // started by Advance, once drawn
            }catch(const std::out_of_range&){
                line<<" queued=refused-range";
                LiveHandResult refused;refused.outcome=LiveHandOutcome::refused_range;
                SetNotice(LiveHandRefusalText(refused));
                result=LiveHandPressResult::refused_range;
            }
            line<<" quality_accepted=0";Log(line.str());
            return result;
        }
        line<<" queued=0 quality_accepted=0";Log(line.str());
        SetNotice({});
        Start(runtime,delta);
        return LiveHandPressResult::started;
    }
    // The same for a caller that chooses between the fine step and the coarse one only.
    LiveHandPressResult Press(LiveHandButton button,bool fine,std::optional<std::uint64_t> seen_serial=std::nullopt){
        return Press(button,std::optional<LiveHandStepSize>(fine?LiveHandStepSize::fine:LiveHandStepSize::coarse),seen_serial);
    }
    // The sum of the presses that waited is checked as one run (or, when it is 0, not checked): one line for both, in the same shape.
    void LogQueueRun(unsigned presses,const a0::m2::experimental::HandCounts& sum){
        std::ostringstream run;run.imbue(std::locale::classic());
        run<<"C ui_live_hand_queue_run presses="<<presses<<" delta_seam_dx_counts="<<sum.seam_dx<<" delta_seam_dy_counts="<<sum.seam_dy<<" delta_rotation_counts="<<sum.rotation
            <<" sum_is_zero="<<(sum.IsZero()?1:0)<<" quality_accepted=0";
        Log(run.str());
    }
    // The result of the check that ran (from the host's timer, and before a capture's own steps). An accepted press with a sum that waited starts the next
    // check; a refused one takes the waiting sum with it.
    void Advance(){
        // A notice that the screen was not drawn with the position goes once it is.
        // Not while a position corrected from the photos waits: the screen is drawn with P, and P is about to change.
        if(notice_until_drawn){const auto runtime=Runtime();if(runtime && !runtime->Status().placement.photo_corrected_wanted && runtime->DrawnWithPlacement(DrawnPlan()))SetNotice({});}
        UpdateUndrawnMark();
        EstimateRefusalEndsWhenStill();
        EstimateBusyEndsWhenIdle();
        // A run that waits starts when the position that the run before it accepted has been drawn (nothing waits to be drawn any more).
        if(!future.valid() && run_waits){
            const auto runtime=Runtime();
            if(!runtime || Closing() || Stopping() || runtime->Status().placement.capturing){
                // the position of the run before will not be drawn now (Live stopped, a capture holds it): what waited is not checked
                if(queued_presses){
                    const bool live_stopped=!runtime || Closing() || Stopping();
                    SetNotice(LiveHandQueueLostText(queued_presses,live_stopped));
                    LogPressesDropped(live_stopped?"live-stopped":"capture",queued_presses);
                    if(live_stopped && host_.live_stop_lost)host_.live_stop_lost(queued_presses);
                }
                run_waits=false;queued={};queued_presses=0;capture_dropped=false;stale_retries=0;return;
            }
            // Drawn: the machine has taken the position (nothing waits) and the picture on the screen was drawn with its table (the check of the next run is
            // made against that picture).
            const auto status=runtime->Status();
            if(!WaitsToBeDrawn(status) && runtime->DrawnWithPlacement(DrawnPlan())){
                const auto next=queued;const unsigned presses=queued_presses;
                queued={};queued_presses=0;run_waits=false;
                if(presses)LogQueueRun(presses,next);
                if(!next.IsZero())Start(runtime,next,presses);
                else if(presses)SayAfterHandStep({});   // the presses add up to nothing (left and right): no check runs, and what said that they waited goes
            }else if(Now()-run_waits_since>kLiveHandRunWaitLimit){
                // the position is not drawn in time (a bake that fails): what waited is not checked, and the sentence says what to do
                LiveHandResult not_drawn;not_drawn.outcome=LiveHandOutcome::refused_not_drawn;
                auto text=LiveHandRefusalText(not_drawn,false,status.bake_failed,host_.estimate_button);
                if(queued_presses)text+="。"+LiveHandQueueLostText(queued_presses);
                SetNotice(text,!status.bake_failed);
                LogPressesDropped("not-drawn-in-time",queued_presses);
                run_waits=false;queued={};queued_presses=0;stale_retries=0;
            }
            return;
        }
        if(!future.valid() || future.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        LiveHandResult result;
        try{result=future.get();}
        catch(const std::exception& error){result.outcome=LiveHandOutcome::refused_error;result.detail=error.what();}
        const auto runtime=std::move(check_runtime);check_runtime.reset();
        bool beyond=false,bake_failed=false;
        if(runtime){const auto status=runtime->Status();beyond=status.placement.beyond_envelope;bake_failed=status.bake_failed;}
        const unsigned waiting=queued_presses;
        const bool dropped_by_capture=capture_dropped;capture_dropped=false;
        if(result.outcome==LiveHandOutcome::accepted){
            if(!dropped_by_capture)SayAfterHandStep(result.withdrew_estimate?LiveHandWithdrewEstimateText():result.became_condition_position?LiveHandBecameConditionText():std::string());
            stale_retries=0;
            if(!dropped_by_capture)undrawn=true;   // the position of this check is on its way to the screen: a press that comes before it is drawn waits
            if(waiting && !queued.IsZero() && runtime==Runtime() && !Closing() && !dropped_by_capture){run_waits=true;run_waits_since=Now();}   // started by the next call, once drawn
            else{
                if(waiting && queued.IsZero() && !dropped_by_capture)LogQueueRun(waiting,queued);   // what waited adds up to nothing: no check for it
                queued={};queued_presses=0;
            }
            return;
        }
        // Overtaken while it was checked (P or the hand position that waits changed meanwhile, or the table was laid again under the picture that the check
        // began with): its amount is not lost, it is checked again with what waits, once the screen is drawn with P. A check that began against a picture that
        // was not drawn with P, or with another P than now, is refused with its sentence instead (LiveHandCheckIsEnteredAgain).
        LiveHandRetryContext retry;
        retry.outcome=result.outcome;retry.bake_failed=bake_failed;retry.began_drawn=began_drawn;retry.serial_at_begin=began_serial;
        retry.serial_now=runtime?runtime->Status().placement.serial:0;
        const bool overtaken=LiveHandCheckIsEnteredAgain(retry);
        if(overtaken && !dropped_by_capture && runtime==Runtime() && !Closing() && stale_retries<kLiveHandStaleRetries){
            try{
                queued=a0::m2::experimental::AddHandCounts(queued,last_delta);queued_presses+=last_presses;
                ++stale_retries;run_waits=true;run_waits_since=Now();
                Log(std::string("C ui_live_hand_overtaken result=")+std::string(LiveHandOutcomeCode(result.outcome))+" presses="+std::to_string(queued_presses)+" retry="+std::to_string(stale_retries)+" quality_accepted=0");
                return;
            }
            catch(const std::out_of_range&){}
        }
        stale_retries=0;
        // The presses that this check held beyond the first, and the ones that waited behind it, go with it.
        const unsigned run_extra=last_presses>1?last_presses-1:0;
        if(!dropped_by_capture){
            const auto text=LiveHandRefusalWithQueueText(LiveHandRefusalText(result,beyond,bake_failed,host_.estimate_button),waiting+run_extra);
            SetNotice(text,result.outcome==LiveHandOutcome::refused_not_drawn && !bake_failed);
            if(run_extra || waiting)LogPressesDropped(std::string(LiveHandOutcomeCode(result.outcome)).c_str(),last_presses+waiting);
        }
        queued={};queued_presses=0;
    }
    // A session begins or the host closes: the check that is running is waited for (it holds no lock, and the runtime that it ran on is the one whose
    // machine the next session carries over), and then what waited is dropped. The result of the check is taken first: a check that comes back stale or not
    // drawn puts its amount back among the ones that wait, and that must be dropped with the others, not carried into the next session. Returns how many
    // presses were dropped without a check refusing them.
    unsigned Drain(){
        if(future.valid()){future.wait();Advance();}
        const unsigned dropped=queued_presses;
        LogPressesDropped("session-begin",dropped);
        queued={};queued_presses=0;run_waits=false;
        capture_dropped=false;stale_retries=0;   // nothing of a press is carried into the next session
        undrawn=false;stop_lost_presses=0;
        return dropped;
    }
    // A pair capture was admitted by the machine (BeginCapture): the position that is drawn is taken, and what waited to be drawn is dropped.
    // `dropped_pending`: the machine dropped a position that waited to be drawn. `hand_waited`: that position was a hand step's, read before BeginCapture.
    void OnPairCaptureTaken(bool dropped_pending,bool hand_waited){
        undrawn=false;stop_lost_presses=0;capture_unentered_presses=0;capture_unentered_one_camera=false;
        if(Busy() || queued_presses || (dropped_pending && hand_waited)){
            // Only a check that still runs has a result to come; a run that waited to be drawn, or a press that waited, is simply dropped. The capture is taken
            // with the position that is drawn, and these presses are not in it: how many, is said in the rows of the capture (they outlive the state row, which
            // is not drawn while Live is stopped).
            capture_dropped=future.valid();
            // the check that runs holds last_presses presses; so does a position that was accepted and waits to be drawn (at least the one press)
            const unsigned held=(future.valid() || hand_waited)?std::max(last_presses,1u):0;
            capture_unentered_presses=queued_presses+held;
            LogPressesDropped("capture",capture_unentered_presses);
            queued={};queued_presses=0;run_waits=false;stale_retries=0;
            SetNotice(LiveHandDroppedByCaptureText());
        }else SetNotice({});
    }
    // One camera's capture is asked for: it does not hold P, so the check that runs goes on and its press is entered, but the presses that wait (and a run
    // that waits to be drawn) are not checked while Live is stopped: they are dropped now and counted for the rows of the capture, as for a pair.
    void DropWaitingForOneCamera(){
        capture_unentered_presses=queued_presses;capture_unentered_one_camera=true;stop_lost_presses=0;
        if(!queued_presses)return;
        LogPressesDropped("capture",queued_presses);
        queued={};queued_presses=0;run_waits=false;stale_retries=0;
    }
    // The button "back to automatic" (#437), for every host: P goes back to the position before the first hand press, bit for bit, once drawn (the
    // runtime's ReturnToAutomatic; nothing is checked). It does not go through the hand queue: while a check of a hand press runs or presses wait, it is
    // not pressed through and LiveEstimateRefusedByHandText says why (what was pressed goes in first). One log line says what it came to, and the notice
    // says the answer. `estimate_button`: the host has the button "自動調整" (the window, and a camera agent with an estimate connected); a host
    // without it gets sentences that do not name it.
    LiveReturnPress PressReturnToAutomatic(bool estimate_button=true){
        LiveReturnPress press;
        const auto runtime=Runtime();
        if(!runtime){
            if(host_.log)host_.log("C ui_live_return_to_automatic result=no-session quality_accepted=0");
            press.kind=LiveReturnPressResult::no_session;
            return press;
        }
        if(Busy() || queued_presses){
            Log("C ui_live_return_to_automatic result=hand-busy presses_waiting="+std::to_string(queued_presses)+" quality_accepted=0");
            if(notice!=LiveEstimateRefusedByHandText())SetNotice(LiveEstimateRefusedByHandText());
            press.kind=LiveReturnPressResult::hand_busy;
            return press;
        }
        const auto before=runtime->Status();
        press.result=runtime->ReturnToAutomatic(DrawnPlan(),!Stopping() && !Closing());
        press.kind=LiveReturnPressResult::answered;
        Log(std::string("C ui_live_return_to_automatic result=")+std::string(LiveHandOutcomeCode(press.result.outcome))+" quality_accepted=0");
        const bool returning=before.placement.hand_wanted && before.placement.hand_wanted->IsZero();
        const bool photo_waiting=before.placement.photo_corrected_wanted.has_value();
        SetNotice(LiveReturnToAutomaticText(press.result,photo_waiting,returning,before.bake_failed,estimate_button),
            press.result.outcome==LiveHandOutcome::accepted || (press.result.outcome==LiveHandOutcome::refused_not_drawn && !before.bake_failed));
        return press;
    }
    // The button "自動調整" (#437), for every host: one estimate is asked for, and the state row says so. Nothing is done and nothing is said when there is
    // no live estimate to ask for (no runtime, or the condition has no registration.live). A press while an estimate is asked for or running is taken as
    // given: the state row already says "合成中". These are the statements of the development preview's button as they were (AskLiveEstimate).
    //  - While a check of a hand press runs, presses wait for it, or the position that a check of this lane was given is not on the screen yet (it waits to
    //    be drawn, or it is P and the picture was not drawn with it), the button is not accepted: the presses go in first (all of them), and the button is
    //    pressed again once the position has stopped moving. Nothing is dropped, and no estimate is asked for. The sentence stays until the hand has
    //    stopped moving (EstimateRefusalEndsWhenStill); the button pressed again meanwhile is only logged, so that what is said after it is kept. A
    //    position that cannot be drawn (its bake failed) does not hold the button: the sentence of that failure asks for it. (A capture that holds P says
    //    its own sentence.)
    //  - A position corrected from the photos waits to be drawn: the machine would refuse the button as busy and say nothing. The sentence says why and
    //    goes once the screen is drawn with the position in force; what waits is not changed.
    // `drawn`: the plan that the picture on the screen was drawn with, given by the caller. The development preview calls this under the lock of its
    // picture, so nothing here reads the host's plan that is drawn (DrawnPlan, UpdateUndrawnMark): the mark is read as it is, with the plan that is given.
    LiveEstimatePress PressEstimate(const std::shared_ptr<const FixedPreviewPlan>& drawn){
        LiveEstimatePress press;
        const auto runtime=Runtime();
        if(!runtime){press.kind=LiveEstimatePressResult::no_session;return press;}
        if(!runtime->Enabled()){press.kind=LiveEstimatePressResult::disabled;return press;}
        {
            const auto status=runtime->Status();
            if(status.placement.photo_corrected_wanted){
                Log("C ui_live_estimate_requested=1 result=photo-correction-drawing quality_accepted=0");
                SetNotice(LiveEstimateRefusedByPhotoCorrectionText(),true);
                press.kind=LiveEstimatePressResult::photo_correction_drawing;
                return press;
            }
            const bool awaiting_draw=(status.placement.hand_wanted.has_value() || (undrawn && !runtime->DrawnWithPlacement(drawn))) && !status.bake_failed;
            if((Busy() || queued_presses || awaiting_draw) && !status.placement.capturing){
                Log("C ui_live_estimate_requested=1 result=hand-busy presses_waiting="+std::to_string(queued_presses)+" awaiting_draw="+(awaiting_draw?"1":"0")+" quality_accepted=0");
                if(notice!=LiveEstimateRefusedByHandText())SetNotice(LiveEstimateRefusedByHandText());
                press.kind=LiveEstimatePressResult::hand_busy;
                return press;
            }
        }
        const auto result=runtime->RequestEstimate(LiveEstimateAsk::button);
        Log(std::string("C ui_live_estimate_requested=1 result=")+(result==LiveAskResult::accepted?"accepted":result==LiveAskResult::capturing?"capturing":"busy")+" quality_accepted=0");
        // Empty when the estimate is asked for. A press while one is asked for or running says that it runs and what to do (#467: a press that said
        // nothing left the person pressing again, and shooting before the estimate ended); the notice goes once the estimate is over
        // (EstimateBusyEndsWhenIdle), so that it does not stay after it.
        SetNotice(LiveEstimateRefusedText(result));
        // The estimate is the position from now on: a press that comes after it is not waited for on the picture of a position that it replaces. (The mark is
        // up here only when the picture is drawn with P already, or when the bake of P failed.)
        if(result==LiveAskResult::accepted)undrawn=false;
        press.kind=LiveEstimatePressResult::answered;
        press.answer=result;
        return press;
    }

private:
    std::shared_ptr<LiveRegistrationRuntime> Runtime() const {return host_.runtime?host_.runtime():nullptr;}
    std::shared_ptr<const FixedPreviewPlan> DrawnPlan() const {return host_.drawn_plan?host_.drawn_plan():nullptr;}
    bool Stopping() const {return host_.stopping && host_.stopping();}
    bool Closing() const {return host_.closing && host_.closing();}
    Clock::time_point Now() const {return host_.now?host_.now():Clock::now();}
    LiveHandHost host_;
};

}
