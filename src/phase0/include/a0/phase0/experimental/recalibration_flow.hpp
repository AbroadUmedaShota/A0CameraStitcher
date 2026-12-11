#pragma once
// The flow of the one-button recalibration of camera B on the mat: the stages, what can be pressed in each, and why a press is refused.
// Header only, no window, no camera, no file, no clock. The names of the stages, the presses and the refusals, and the order in which
// refusals are looked for, are those of the optional part `calibration` of docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md (the answer, the
// Recalibration press, its refusals and the table of the presses during a calibration); the spelling of every name that crosses the pipe
// is given by the *Code functions below.
//
// The machine is a value (RecalibrationFlowState) and one function (RecalibrationFlowApply):
//   state + event + facts of the host  ->  accepted or refused (with the reason), the next state, and what the host must do (effects).
// The host (the window, or the camera program) owns the things that cost time or touch the world: the pair capture, the job, the writing of
// a revision, the composing of the decided pair, the restart of Live. It asks the machine, does what the effects say, and tells the machine
// when it has finished (capture_finished, job_finished, committed, composed). The machine never calls the host.
//
// Rules kept here (the document is the source of each):
//  - a refused press changes nothing, except that the shot of the drawing refused because the condition or the registration of the cameras
//    changed since the mat was shot drops the mat pair and goes back to the guide, in the same step;
//  - the flow serial goes up by one every time the stage changes (2,147,483,647 is followed by 1) and the outcome id every time a result is
//    reached; a press that carries another serial is refused with flow_changed, a decision that carries another outcome id with outcome_changed;
//  - an event that does not fit the stage it arrives in is ignored (not accepted, no reason, the state as it was);
//  - the mat pair is kept from the first shot until the job takes it; Live is started once after the first shot, after the person decides, and
//    after the job was stopped; it is not started after the second shot, nor when the shot of the drawing ended on a deadline or a stop alone.
//
// What this file does not hold: sentences (they are recalibration_text.hpp; RecalibrationRefusalSentence and RecalibrationActionLabel only
// look them up by the codes of this file), the rows of the screen, the job, the writing of a revision, the record of an unchecked calibration.
// It does hold how a shot ended (RecalibrationCaptureEndOf), on facts that each host reads from its own capture.
#include "a0/phase0/experimental/recalibration_text.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// ---- Names ----
// The stages. `capturing_drawing` is also the stage of the one-pair shot of the development window (no mat pair is held then).
enum class RecalibrationPhase {idle,guide,capturing_mat,awaiting_drawing,capturing_drawing,computing,result,committing,composing};
inline constexpr std::size_t kRecalibrationPhaseCount=9;
[[nodiscard]] inline std::string_view RecalibrationPhaseCode(RecalibrationPhase phase){
    switch(phase){
    case RecalibrationPhase::idle: return "idle";
    case RecalibrationPhase::guide: return "guide";
    case RecalibrationPhase::capturing_mat: return "capturingMat";
    case RecalibrationPhase::awaiting_drawing: return "awaitingDrawing";
    case RecalibrationPhase::capturing_drawing: return "capturingDrawing";
    case RecalibrationPhase::computing: return "computing";
    case RecalibrationPhase::result: return "result";
    case RecalibrationPhase::committing: return "committing";
    case RecalibrationPhase::composing: return "composing";
    }
    return "";
}
// True while a progress band is shown (nothing can be pressed but, at most, the stop of the computation).
[[nodiscard]] inline bool RecalibrationBusy(RecalibrationPhase phase){
    return phase==RecalibrationPhase::capturing_mat || phase==RecalibrationPhase::capturing_drawing || phase==RecalibrationPhase::computing ||
        phase==RecalibrationPhase::committing || phase==RecalibrationPhase::composing;
}

// The shots. `single` is the one-pair shot of the development window; the document has no such shot, and a host that does not offer it
// (RecalibrationHostFacts::single_shot_offered) refuses it with shot_not_offered.
enum class RecalibrationShot {mat,drawing,single};
[[nodiscard]] inline std::string_view RecalibrationShotCode(RecalibrationShot shot){
    return shot==RecalibrationShot::mat?"mat":shot==RecalibrationShot::drawing?"drawing":"single";
}

// What the person decides on a result.
enum class RecalibrationDecision {use,use_unchecked,retake,quit};
[[nodiscard]] inline std::string_view RecalibrationDecisionCode(RecalibrationDecision decision){
    switch(decision){
    case RecalibrationDecision::use: return "use";
    case RecalibrationDecision::use_unchecked: return "useUnchecked";
    case RecalibrationDecision::retake: return "retake";
    case RecalibrationDecision::quit: return "quit";
    }
    return "";
}

// What a screen can offer (the `action` of a choice). `shoot_single` is the one-pair shot of the development window.
enum class RecalibrationAction {open,shoot_single,shoot_mat,shoot_drawing,abort,use,use_unchecked,retake,quit,leave};
[[nodiscard]] inline std::string_view RecalibrationActionCode(RecalibrationAction action){
    switch(action){
    case RecalibrationAction::open: return "open";
    case RecalibrationAction::shoot_single: return "shootSingle";
    case RecalibrationAction::shoot_mat: return "shootMat";
    case RecalibrationAction::shoot_drawing: return "shootDrawing";
    case RecalibrationAction::abort: return "abort";
    case RecalibrationAction::use: return "use";
    case RecalibrationAction::use_unchecked: return "useUnchecked";
    case RecalibrationAction::retake: return "retake";
    case RecalibrationAction::quit: return "quit";
    case RecalibrationAction::leave: return "leave";
    }
    return "";
}

// Why a press is refused: the `code` of PressNotAllowed that belongs to the flow. `none` is not a refusal.
enum class RecalibrationRefusal {none,capture_running,calibrating,busy,flow_changed,shot_not_offered,outcome_changed,decision_not_offered,not_computing,
    no_condition,condition_changed,registration_changed,lifetime_short,live_not_running,composite_not_ready,camera_hold,hold_record_unreadable,settings_write_hold};
[[nodiscard]] inline std::string_view RecalibrationRefusalCode(RecalibrationRefusal refusal){
    switch(refusal){
    case RecalibrationRefusal::none: return "";
    case RecalibrationRefusal::capture_running: return "captureRunning";
    case RecalibrationRefusal::calibrating: return "calibrating";
    case RecalibrationRefusal::busy: return "busy";
    case RecalibrationRefusal::flow_changed: return "flowChanged";
    case RecalibrationRefusal::shot_not_offered: return "shotNotOffered";
    case RecalibrationRefusal::outcome_changed: return "outcomeChanged";
    case RecalibrationRefusal::decision_not_offered: return "decisionNotOffered";
    case RecalibrationRefusal::not_computing: return "notComputing";
    case RecalibrationRefusal::no_condition: return "noCondition";
    case RecalibrationRefusal::condition_changed: return "conditionChanged";
    case RecalibrationRefusal::registration_changed: return "registrationChanged";
    case RecalibrationRefusal::lifetime_short: return "lifetimeShort";
    case RecalibrationRefusal::live_not_running: return "liveNotRunning";
    case RecalibrationRefusal::composite_not_ready: return "compositeNotReady";
    case RecalibrationRefusal::camera_hold: return "cameraHold";
    case RecalibrationRefusal::hold_record_unreadable: return "holdRecordUnreadable";
    case RecalibrationRefusal::settings_write_hold: return "settingsWriteHold";
    }
    return "";
}

// The sentence of a refusal, where recalibration_text.hpp has one. The shot of the drawing that a stop of the capture refuses has its own
// (a stop is released on another screen, and the sentence says so); the eleven refusals that the flow adds to the earlier ones have theirs in
// kRecalibrationPressRefusals. The other refusals (capture_running, live_not_running, composite_not_ready, camera_hold and hold_record_unreadable
// for the other shots, settings_write_hold) and `none` have no sentence here (nullopt): the sentence of those is the table of the earlier
// presses (capture_stage_text.hpp), and the caller must not make one up.
[[nodiscard]] inline std::optional<RecalibrationSentence> RecalibrationRefusalSentence(RecalibrationRefusal refusal,RecalibrationShot shot){
    if(shot==RecalibrationShot::drawing && (refusal==RecalibrationRefusal::camera_hold || refusal==RecalibrationRefusal::hold_record_unreadable))
        return RecalibrationDrawingShotHeldSentence();
    return RecalibrationPressRefusalSentence(RecalibrationRefusalCode(refusal));
}

// The words on the button of a choice (the same words as the development window's buttons). nullopt for an action that has none.
[[nodiscard]] inline std::optional<std::string_view> RecalibrationActionLabel(RecalibrationAction action){
    return RecalibrationChoiceLabel(RecalibrationActionCode(action));
}

// ---- Serials ----
inline constexpr std::uint32_t kRecalibrationSerialMax=2147483647u;
// A serial from any number (a random one, a counter): 1 to 2,147,483,647.
[[nodiscard]] inline std::uint32_t RecalibrationSerialFrom(std::uint64_t seed){
    return static_cast<std::uint32_t>(seed%kRecalibrationSerialMax)+1u;
}
[[nodiscard]] inline std::uint32_t RecalibrationNextSerial(std::uint32_t serial){
    return serial>=kRecalibrationSerialMax?1u:serial+1u;
}

// ---- The state ----
struct RecalibrationFlowState {
    RecalibrationPhase phase{RecalibrationPhase::idle};
    std::uint32_t flow_serial{1};                 // goes up by one when the stage changes
    std::uint32_t outcome_id{1};                  // goes up by one when a result is reached
    // The pair on the mat alone, kept from the first shot until the job takes it, with the condition and the registration it was taken under.
    bool mat_held{};
    std::string mat_condition_sha256,mat_registration_sha256;
    bool abort_requested{};                       // the stop of the computation was asked for
    // The result on the screen (committing: still there; composing: gone).
    bool has_outcome{};
    RecalibrationVerdict verdict{RecalibrationVerdict::unusable};
    RecalibrationUnverifiedKind unverified_kind{RecalibrationUnverifiedKind::none};
    bool resume_live_after_compose{};             // Live is started when the decided pair has been composed
    bool commit_attempted{},commit_written{};     // what the last decision's writing came to (for the line that says so afterwards)
    bool operator==(const RecalibrationFlowState&) const=default;
};
// The state of a new run of the program: idle, with serials that start anywhere (the caller passes random numbers).
[[nodiscard]] inline RecalibrationFlowState RecalibrationFlowStart(std::uint64_t flow_seed=0,std::uint64_t outcome_seed=0){
    RecalibrationFlowState state;
    state.flow_serial=RecalibrationSerialFrom(flow_seed);
    state.outcome_id=RecalibrationSerialFrom(outcome_seed);
    return state;
}

// ---- What the host tells the machine ----
// The facts of the moment, all given by the host (the machine reads no camera and no file). A host sets every fact that it can know. The
// default of a field that says that something is in the way (a capture, a hold, a short lifetime) is "nothing is in the way"; the default of a
// field that says that something can be done (Live is running, the composite is ready, the condition is there, the one-pair shot is offered) is
// "it cannot". The refusals that these facts give are the screen's early answer: the shot's own gates (the capture hold, the settings check)
// stay where they are and are not replaced by this.
struct RecalibrationHostFacts {
    bool capture_running{};            // a capture that is not the flow's is in progress
    bool live_running{};               // every registered camera is live (and its picture is new)
    bool composite_ready{};            // the live composite can be taken (or is not drawn under the condition: then it is not asked for)
    bool hold_record_unreadable{};     // the record of the capture holds cannot be read
    bool camera_hold{};                // a capture hold stands on a camera
    bool settings_write_hold{};        // a settings write holds the cameras
    bool condition_available{};        // the condition that the calibration starts from is there and can be read
    bool lifetime_short{};             // the host cannot finish two shots, the sample and the composing of the decided pair
    bool single_shot_offered{};        // the development window only: the one-pair shot is offered
    std::string condition_sha256;      // the condition in force now
    std::string registration_sha256;   // the registration of the cameras now
};

enum class RecalibrationEventKind {press_open,press_shoot,press_abort,press_decide,press_leave,capture_finished,job_finished,committed,composed,mat_pair_outdated};
// How a shot ended. `stopped_after_originals`: both originals were verified and only a deadline or a stop stands (the pair can be composed,
// not calibrated).
enum class RecalibrationCaptureEnd {complete,stopped_after_originals,failed};
struct RecalibrationFlowEvent {
    RecalibrationEventKind kind{RecalibrationEventKind::press_open};
    RecalibrationShot shot{RecalibrationShot::mat};
    RecalibrationDecision decision{RecalibrationDecision::quit};
    std::uint32_t seen_flow_serial{};        // the serial that the press was made under (every press but the opening)
    std::uint32_t seen_outcome_id{};         // the outcome id that the decision was made under
    RecalibrationCaptureEnd capture_end{RecalibrationCaptureEnd::failed};
    RecalibrationVerdict verdict{RecalibrationVerdict::unusable};
    RecalibrationUnverifiedKind unverified_kind{RecalibrationUnverifiedKind::none};
    bool commit_written{};

    [[nodiscard]] static RecalibrationFlowEvent Open(){return {};}
    [[nodiscard]] static RecalibrationFlowEvent Shoot(RecalibrationShot which,std::uint32_t serial){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::press_shoot;event.shot=which;event.seen_flow_serial=serial;return event;
    }
    [[nodiscard]] static RecalibrationFlowEvent Abort(std::uint32_t serial){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::press_abort;event.seen_flow_serial=serial;return event;
    }
    [[nodiscard]] static RecalibrationFlowEvent Decide(RecalibrationDecision chosen,std::uint32_t serial,std::uint32_t outcome){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::press_decide;event.decision=chosen;
        event.seen_flow_serial=serial;event.seen_outcome_id=outcome;return event;
    }
    [[nodiscard]] static RecalibrationFlowEvent Leave(std::uint32_t serial){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::press_leave;event.seen_flow_serial=serial;return event;
    }
    [[nodiscard]] static RecalibrationFlowEvent CaptureFinished(RecalibrationCaptureEnd end){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::capture_finished;event.capture_end=end;return event;
    }
    [[nodiscard]] static RecalibrationFlowEvent JobFinished(RecalibrationVerdict judged,RecalibrationUnverifiedKind kind_of){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::job_finished;event.verdict=judged;event.unverified_kind=kind_of;return event;
    }
    [[nodiscard]] static RecalibrationFlowEvent Committed(bool written){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::committed;event.commit_written=written;return event;
    }
    [[nodiscard]] static RecalibrationFlowEvent Composed(){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::composed;return event;
    }
    // The host noticed that the condition or the registration changed while the mat pair was kept.
    [[nodiscard]] static RecalibrationFlowEvent MatPairOutdated(){
        RecalibrationFlowEvent event;event.kind=RecalibrationEventKind::mat_pair_outdated;return event;
    }
};

// ---- How a shot of the calibration ended (one judgement for the two hosts: the development window and the camera program) ----
// What the capture of a shot came to, in plain facts that each host reads from its own capture (ADR-0050 (d)):
//   drawing             the shot of the drawing (the second shot on the mat, or the development window's one-pair shot)
//   originals_verified  the pair was published and both originals are verified (saved, with their SHA-256 and a size above zero)
//   stopped             a stop of the capture, or the end of the program, was asked for
//   hold_up             a capture hold stands after the shot (or the holds cannot be read)
//   past_deadline       a shutter was sent and the capture's deadline had passed when the capture ended
//   camera_complete     the camera side completed: no deadline, no shutter that may have gone without an answer, the pair complete
struct RecalibrationShotEndFacts {
    bool drawing{};
    bool originals_verified{};
    bool stopped{};
    bool hold_up{};
    bool past_deadline{};
    bool camera_complete{};
};
// complete: a pair to calibrate from. stopped_after_originals: the drawing's pair with both originals verified, where only the deadline or a hold
// stands; it is composed with the condition in force and shown with the warning, and nothing is calibrated. Anything else: failed (a pair on the
// mat alone that a deadline or a hold stopped is not composed: a pair without the drawing is nothing to give out).
[[nodiscard]] inline RecalibrationCaptureEnd RecalibrationCaptureEndOf(const RecalibrationShotEndFacts& facts){
    if(facts.originals_verified && !facts.stopped && !facts.hold_up && facts.camera_complete)return RecalibrationCaptureEnd::complete;
    if(facts.originals_verified && !facts.stopped && facts.drawing && (facts.past_deadline || (facts.hold_up && facts.camera_complete)))
        return RecalibrationCaptureEnd::stopped_after_originals;
    return RecalibrationCaptureEnd::failed;
}

// What the host must do after a step. Several may be set; the order is: keep or drop the mat pair, then the rest.
struct RecalibrationFlowEffects {
    bool request_capture{};                       // take the pair of `capture_shot`
    RecalibrationShot capture_shot{RecalibrationShot::mat};
    bool request_stop{};                          // ask the job to stop at the end of its stage
    bool start_job{};                             // start the job on the pair that was just taken
    bool job_uses_mat_pair{};                     // ... with the pair on the mat alone as the request's mat pair
    bool keep_mat_pair{};                         // keep the pair that was just taken as the mat pair
    bool drop_mat_pair{};                         // forget the mat pair, if there is one
    bool commit{};                                // write the new revision (the host tells the result with `committed`)
    bool acknowledge_unverified{};                // ... with the person's acknowledgement of an unchecked calibration
    bool compose_pair{};                          // compose the pair of the drawing with the condition in force (the host tells with `composed`)
    bool resume_live{};                           // start Live once
    bool discard_outcome{};                       // drop the result that the job gave
    bool operator==(const RecalibrationFlowEffects&) const=default;
};

struct RecalibrationFlowStep {
    bool accepted{};                              // a press was accepted, or an event of the host was applied
    RecalibrationRefusal refusal{RecalibrationRefusal::none};
    RecalibrationFlowState next;                  // the state after the step (the state as it was, for a refusal, but see the rules above)
    RecalibrationFlowEffects effects;
};

// ---- What a decision does (one table, read by the machine and by a host that carries out a decision it was handed) ----
struct RecalibrationDecisionPlan {
    RecalibrationPhase first_phase{RecalibrationPhase::composing};   // committing: a revision is written first; composing: the decided pair is composed; guide: nothing is done
    RecalibrationPhase ends_in{RecalibrationPhase::idle};            // where the flow rests when everything is done
    bool commit{};
    bool acknowledge_unverified{};
    bool compose_pair{};
    bool resume_live{true};
    bool drop_mat_pair{};
};
[[nodiscard]] inline RecalibrationDecisionPlan RecalibrationPlanOfDecision(RecalibrationDecision decision){
    RecalibrationDecisionPlan plan;
    switch(decision){
    case RecalibrationDecision::use:
    case RecalibrationDecision::use_unchecked:
        plan.first_phase=RecalibrationPhase::committing;plan.commit=true;plan.compose_pair=true;
        plan.acknowledge_unverified=decision==RecalibrationDecision::use_unchecked;
        break;
    case RecalibrationDecision::quit:
        plan.first_phase=RecalibrationPhase::composing;plan.compose_pair=true;
        break;
    case RecalibrationDecision::retake:
        plan.first_phase=RecalibrationPhase::guide;plan.ends_in=RecalibrationPhase::guide;plan.drop_mat_pair=true;
        break;
    }
    return plan;
}
// True when the decision is offered for a result with this verdict: a calibration that was checked is used with `use`, one that was not with
// `use_unchecked`, one that cannot be used with neither; to take the pictures again and to leave are always offered.
[[nodiscard]] inline bool RecalibrationDecisionOffered(RecalibrationVerdict verdict,RecalibrationDecision decision){
    switch(decision){
    case RecalibrationDecision::use: return verdict==RecalibrationVerdict::usable;
    case RecalibrationDecision::use_unchecked: return verdict==RecalibrationVerdict::usable_unverified;
    case RecalibrationDecision::retake:
    case RecalibrationDecision::quit: return true;
    }
    return false;
}

namespace recalibration_flow_detail {
inline bool CaptureRunning(const RecalibrationFlowState& state,const RecalibrationHostFacts& facts){
    return facts.capture_running || state.phase==RecalibrationPhase::capturing_mat || state.phase==RecalibrationPhase::capturing_drawing ||
        state.phase==RecalibrationPhase::composing;
}
inline RecalibrationFlowState Moved(RecalibrationFlowState state,RecalibrationPhase to){
    state.phase=to;state.flow_serial=RecalibrationNextSerial(state.flow_serial);return state;
}
inline void ForgetMatPair(RecalibrationFlowState& state){
    state.mat_held=false;state.mat_condition_sha256.clear();state.mat_registration_sha256.clear();
}
// The state of a stage that starts a run of its own: nothing kept from the run before.
inline void ForgetRun(RecalibrationFlowState& state){
    ForgetMatPair(state);
    state.abort_requested=false;state.has_outcome=false;
    state.verdict=RecalibrationVerdict::unusable;state.unverified_kind=RecalibrationUnverifiedKind::none;
    state.resume_live_after_compose=false;
}
// The order of the document, first match wins. The captureRunning of a shot taken by the flow itself is the stage's.
inline RecalibrationRefusal OpenRefusal(const RecalibrationFlowState& state,const RecalibrationHostFacts& facts){
    using R=RecalibrationRefusal;
    if(CaptureRunning(state,facts))return R::capture_running;
    if(state.phase!=RecalibrationPhase::idle)return R::busy;
    if(!facts.live_running)return R::live_not_running;
    if(!facts.composite_ready)return R::composite_not_ready;
    if(facts.lifetime_short)return R::lifetime_short;
    return R::none;
}
inline RecalibrationRefusal ShotRefusal(const RecalibrationFlowState& state,RecalibrationShot shot,std::uint32_t seen_flow_serial,const RecalibrationHostFacts& facts){
    using R=RecalibrationRefusal;
    if(CaptureRunning(state,facts))return R::capture_running;
    if(seen_flow_serial!=state.flow_serial)return R::flow_changed;
    const bool offered=(shot==RecalibrationShot::mat && state.phase==RecalibrationPhase::guide) ||
        (shot==RecalibrationShot::drawing && state.phase==RecalibrationPhase::awaiting_drawing) ||
        (shot==RecalibrationShot::single && state.phase==RecalibrationPhase::guide && facts.single_shot_offered);
    if(!offered)return R::shot_not_offered;
    if(facts.hold_record_unreadable)return R::hold_record_unreadable;
    if(facts.camera_hold)return R::camera_hold;
    if(!facts.live_running)return R::live_not_running;
    if(!facts.condition_available)return R::no_condition;
    if(!facts.composite_ready)return R::composite_not_ready;
    if(facts.settings_write_hold)return R::settings_write_hold;
    if(facts.lifetime_short)return R::lifetime_short;
    if(shot==RecalibrationShot::drawing){
        if(facts.condition_sha256!=state.mat_condition_sha256)return R::condition_changed;
        if(facts.registration_sha256!=state.mat_registration_sha256)return R::registration_changed;
    }
    return R::none;
}
inline RecalibrationRefusal AbortRefusal(const RecalibrationFlowState& state,std::uint32_t seen_flow_serial,const RecalibrationHostFacts& facts){
    using R=RecalibrationRefusal;
    if(CaptureRunning(state,facts))return R::capture_running;
    if(seen_flow_serial!=state.flow_serial)return R::flow_changed;
    if(state.phase!=RecalibrationPhase::computing || state.abort_requested)return R::not_computing;
    return R::none;
}
inline RecalibrationRefusal DecideRefusal(const RecalibrationFlowState& state,RecalibrationDecision decision,std::uint32_t seen_flow_serial,
    std::uint32_t seen_outcome_id,const RecalibrationHostFacts& facts){
    using R=RecalibrationRefusal;
    if(CaptureRunning(state,facts))return R::capture_running;
    if(seen_flow_serial!=state.flow_serial)return R::flow_changed;
    if(state.phase!=RecalibrationPhase::result || !state.has_outcome || seen_outcome_id!=state.outcome_id)return R::outcome_changed;
    if(!RecalibrationDecisionOffered(state.verdict,decision))return R::decision_not_offered;
    return R::none;
}
// A press that does not apply in the stage it arrives in is a press under an old serial: the screen that sent it was showing another stage.
inline RecalibrationRefusal LeaveRefusal(const RecalibrationFlowState& state,std::uint32_t seen_flow_serial,const RecalibrationHostFacts& facts){
    using R=RecalibrationRefusal;
    if(CaptureRunning(state,facts))return R::capture_running;
    if(seen_flow_serial!=state.flow_serial)return R::flow_changed;
    if(state.phase!=RecalibrationPhase::guide && state.phase!=RecalibrationPhase::awaiting_drawing)return R::flow_changed;
    return R::none;
}
}

// ---- What can be pressed ----
struct RecalibrationFlowChoice {
    RecalibrationAction action{RecalibrationAction::open};
    bool enabled{};
    RecalibrationRefusal refusal{RecalibrationRefusal::none};   // why it is not enabled; none when it is
    bool safe{};                                                // the choice that is safe to take by reflex: only `quit`
    bool operator==(const RecalibrationFlowChoice&) const=default;
};
// The choices of a stage in the order they stand (the document's table). A choice that can be refused is shown with its reason; one that is
// shown and cannot be refused (leave, use, use_unchecked, retake, quit) is always enabled. The press itself is judged again by
// RecalibrationFlowApply: the choices are what a screen shows, not a permission.
[[nodiscard]] inline std::vector<RecalibrationFlowChoice> RecalibrationChoicesOf(const RecalibrationFlowState& state,const RecalibrationHostFacts& facts){
    using namespace recalibration_flow_detail;
    using A=RecalibrationAction;
    using R=RecalibrationRefusal;
    std::vector<RecalibrationFlowChoice> choices;
    const auto add=[&](A action,R refusal){choices.push_back(RecalibrationFlowChoice{action,refusal==R::none,refusal,action==A::quit});};
    switch(state.phase){
    case RecalibrationPhase::idle:
        add(A::open,OpenRefusal(state,facts));
        break;
    case RecalibrationPhase::guide:
        if(facts.single_shot_offered)add(A::shoot_single,ShotRefusal(state,RecalibrationShot::single,state.flow_serial,facts));
        add(A::shoot_mat,ShotRefusal(state,RecalibrationShot::mat,state.flow_serial,facts));
        add(A::leave,R::none);
        break;
    case RecalibrationPhase::awaiting_drawing:
        add(A::shoot_drawing,ShotRefusal(state,RecalibrationShot::drawing,state.flow_serial,facts));
        add(A::leave,R::none);
        break;
    case RecalibrationPhase::computing:
        add(A::abort,state.abort_requested?R::not_computing:R::none);
        break;
    case RecalibrationPhase::result:
        if(!state.has_outcome)break;
        if(state.verdict==RecalibrationVerdict::usable)add(A::use,R::none);
        else if(state.verdict==RecalibrationVerdict::usable_unverified)add(A::use_unchecked,R::none);
        add(A::retake,R::none);
        add(A::quit,R::none);
        break;
    case RecalibrationPhase::capturing_mat:
    case RecalibrationPhase::capturing_drawing:
    case RecalibrationPhase::committing:
    case RecalibrationPhase::composing:
        break;
    }
    return choices;
}

// ---- The presses of the rest of the program, during a calibration ----
// The presses that are not the flow's, in three kinds. The flow says only what it must say; none means that the rules of the press itself decide.
//   stop_live      stopping Live
//   holds_cameras  a press that takes both cameras out of Live for a while of its own (the camera settings write, the recording destination
//                  preparation)
//   other          every other press (starting Live, a step, a capture, the return to automatic, a hold's release, the approval of the
//                  capture settings, the focus presses, the estimate)
enum class RecalibrationOtherPress {stop_live,holds_cameras,other};
// Stopping Live is never the flow's to refuse, and an idle flow refuses nothing. While a shot is taken or the drawing's pair is composed,
// everything else is refused with capture_running. While the flow waits for the guide's shot or for the drawing, Live runs and the person
// arranges the board, as in the development window: only a press that holds the cameras is refused (calibrating); the others follow their
// own rules. While the flow computes, waits for a decision or writes, everything else is refused with calibrating.
[[nodiscard]] inline RecalibrationRefusal RecalibrationJudgeOtherPress(RecalibrationPhase phase,RecalibrationOtherPress press){
    using R=RecalibrationRefusal;
    if(press==RecalibrationOtherPress::stop_live || phase==RecalibrationPhase::idle)return R::none;
    switch(phase){
    case RecalibrationPhase::capturing_mat:
    case RecalibrationPhase::capturing_drawing:
    case RecalibrationPhase::composing:
        return R::capture_running;
    case RecalibrationPhase::guide:
    case RecalibrationPhase::awaiting_drawing:
        return press==RecalibrationOtherPress::holds_cameras?R::calibrating:R::none;
    case RecalibrationPhase::computing:
    case RecalibrationPhase::result:
    case RecalibrationPhase::committing:
        return R::calibrating;
    case RecalibrationPhase::idle:
        break;
    }
    return R::none;
}

// ---- The machine ----
[[nodiscard]] inline RecalibrationFlowStep RecalibrationFlowApply(const RecalibrationFlowState& state,const RecalibrationFlowEvent& event,const RecalibrationHostFacts& facts){
    using namespace recalibration_flow_detail;
    using P=RecalibrationPhase;
    using R=RecalibrationRefusal;
    using K=RecalibrationEventKind;
    RecalibrationFlowStep step;
    step.next=state;
    const auto refuse=[&](R refusal){step.refusal=refusal;return step;};
    const auto apply=[&](RecalibrationFlowState next){step.accepted=true;step.next=std::move(next);return step;};
    switch(event.kind){
    case K::press_open:{
        if(const auto refusal=OpenRefusal(state,facts);refusal!=R::none)return refuse(refusal);
        auto next=Moved(state,P::guide);
        ForgetRun(next);
        next.commit_attempted=false;next.commit_written=false;
        return apply(std::move(next));
    }
    case K::press_shoot:{
        const auto refusal=ShotRefusal(state,event.shot,event.seen_flow_serial,facts);
        if(refusal==R::condition_changed || refusal==R::registration_changed){
            // The mat pair was taken under another condition or registration: it is dropped and the flow goes back to the guide, in this step.
            step.refusal=refusal;
            step.next=Moved(state,P::guide);
            ForgetMatPair(step.next);
            step.effects.drop_mat_pair=true;
            return step;
        }
        if(refusal!=R::none)return refuse(refusal);
        step.effects.request_capture=true;step.effects.capture_shot=event.shot;
        return apply(Moved(state,event.shot==RecalibrationShot::mat?P::capturing_mat:P::capturing_drawing));
    }
    case K::press_abort:{
        if(const auto refusal=AbortRefusal(state,event.seen_flow_serial,facts);refusal!=R::none)return refuse(refusal);
        auto next=state;
        next.abort_requested=true;
        step.effects.request_stop=true;
        return apply(std::move(next));
    }
    case K::press_decide:{
        if(const auto refusal=DecideRefusal(state,event.decision,event.seen_flow_serial,event.seen_outcome_id,facts);refusal!=R::none)return refuse(refusal);
        const auto plan=RecalibrationPlanOfDecision(event.decision);
        auto next=Moved(state,plan.first_phase);
        step.effects.commit=plan.commit;
        step.effects.acknowledge_unverified=plan.acknowledge_unverified;
        if(plan.first_phase==P::composing){
            next.has_outcome=false;next.resume_live_after_compose=true;
            step.effects.compose_pair=true;
        }
        if(plan.first_phase==P::guide){
            ForgetRun(next);
            step.effects.drop_mat_pair=true;step.effects.resume_live=true;
        }
        return apply(std::move(next));
    }
    case K::press_leave:{
        if(const auto refusal=LeaveRefusal(state,event.seen_flow_serial,facts);refusal!=R::none)return refuse(refusal);
        auto next=Moved(state,P::idle);
        ForgetRun(next);
        step.effects.drop_mat_pair=true;
        return apply(std::move(next));
    }
    case K::capture_finished:{
        const bool complete=event.capture_end==RecalibrationCaptureEnd::complete;
        const bool stopped=event.capture_end==RecalibrationCaptureEnd::stopped_after_originals;
        if(state.phase==P::capturing_mat){
            if(complete){
                auto next=Moved(state,P::awaiting_drawing);
                next.mat_held=true;next.mat_condition_sha256=facts.condition_sha256;next.mat_registration_sha256=facts.registration_sha256;
                step.effects.keep_mat_pair=true;step.effects.resume_live=true;
                return apply(std::move(next));
            }
            // A first shot that did not end whole is not a pair to calibrate from, and a pair without the drawing is not one to compose.
            auto next=Moved(state,P::idle);
            ForgetRun(next);
            step.effects.drop_mat_pair=true;
            return apply(std::move(next));
        }
        if(state.phase==P::capturing_drawing){
            if(complete){
                auto next=Moved(state,P::computing);
                step.effects.start_job=true;step.effects.job_uses_mat_pair=state.mat_held;
                ForgetRun(next);
                return apply(std::move(next));
            }
            if(stopped){
                auto next=Moved(state,P::composing);
                ForgetRun(next);
                step.effects.compose_pair=true;step.effects.drop_mat_pair=true;
                return apply(std::move(next));
            }
            auto next=Moved(state,P::idle);
            ForgetRun(next);
            step.effects.drop_mat_pair=true;
            return apply(std::move(next));
        }
        return step;
    }
    case K::job_finished:{
        if(state.phase!=P::computing)return step;
        if(state.abort_requested){
            // Whatever the job came to is not shown and nothing is kept: Live is started once.
            auto next=Moved(state,P::idle);
            ForgetRun(next);
            step.effects.discard_outcome=true;step.effects.resume_live=true;
            return apply(std::move(next));
        }
        auto next=Moved(state,P::result);
        next.outcome_id=RecalibrationNextSerial(state.outcome_id);
        next.has_outcome=true;next.verdict=event.verdict;next.unverified_kind=event.unverified_kind;
        return apply(std::move(next));
    }
    case K::committed:{
        if(state.phase!=P::committing)return step;
        auto next=Moved(state,P::composing);
        next.has_outcome=false;next.resume_live_after_compose=true;
        next.commit_attempted=true;next.commit_written=event.commit_written;
        step.effects.compose_pair=true;
        return apply(std::move(next));
    }
    case K::composed:{
        if(state.phase!=P::composing)return step;
        auto next=Moved(state,P::idle);
        step.effects.resume_live=state.resume_live_after_compose;
        next.resume_live_after_compose=false;next.has_outcome=false;
        return apply(std::move(next));
    }
    case K::mat_pair_outdated:{
        if(state.phase!=P::awaiting_drawing)return step;
        auto next=Moved(state,P::guide);
        ForgetMatPair(next);
        step.effects.drop_mat_pair=true;
        return apply(std::move(next));
    }
    }
    return step;
}

// The machine with its state. A host that wants no state of its own keeps one of these.
class RecalibrationFlow {
public:
    explicit RecalibrationFlow(RecalibrationFlowState start=RecalibrationFlowState{}):state_(std::move(start)){}
    [[nodiscard]] const RecalibrationFlowState& State() const {return state_;}
    [[nodiscard]] std::vector<RecalibrationFlowChoice> Choices(const RecalibrationHostFacts& facts) const {return RecalibrationChoicesOf(state_,facts);}
    // Applies the event and keeps the state it leads to (for a refusal that is the state as it was, bar the one change named in the rules above).
    RecalibrationFlowStep Apply(const RecalibrationFlowEvent& event,const RecalibrationHostFacts& facts){
        auto step=RecalibrationFlowApply(state_,event,facts);
        state_=step.next;
        return step;
    }
private:
    RecalibrationFlowState state_;
};

}
