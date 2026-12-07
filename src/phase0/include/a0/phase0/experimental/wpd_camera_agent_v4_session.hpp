#pragma once

// The stage 4 session: the stage 3 session as it is, with the desk of the one-button recalibration beside it. The seven presses of v3 go to
// the stage 3 session (refused first by the flow while a calibration is open); the five presses of the calibration go to the flow, and a shot
// is begun through the stage 3 capture path (BeginCalibrationCapture: the same gate, holds, settings check and deadline as a pair capture).
// The state is the stage 3 state with the calibration part and the purpose of the capture.
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_desk.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_session.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v4_press_judge.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

namespace wpd_agent_v4_session_detail {

// The facts of the flow, every field, from the stage 3 facts, the condition the live session read and the lifetime. This is the only place
// that fills them: a field left at its default would say "nothing is in the way" (recalibration_flow.hpp).
[[nodiscard]] inline RecalibrationHostFacts CalibrationFactsOf(const WpdAgentStage3CalibrationFacts& stage3,
    const std::optional<AgentCondition>& condition_in_force, bool lifetime_permits) {
    const bool condition = condition_in_force && condition_in_force->Read();
    RecalibrationHostFacts facts{
        .capture_running = stage3.capture_running,
        .live_running = stage3.live_running,
        .composite_ready = stage3.composite_ready,
        .hold_record_unreadable = stage3.hold_record_unreadable,
        .camera_hold = stage3.camera_hold,
        .settings_write_hold = stage3.settings_write_hold,
        .condition_available = condition,
        .lifetime_short = !lifetime_permits,
        .single_shot_offered = false,   // v4 has no one-pair shot
        .condition_sha256 = condition ? condition_in_force->sha256 : std::string{},
        .registration_sha256 = stage3.registration_sha256,
    };
    // Eleven fields: a field added to the flow's facts stops the build here until it is filled above.
    [[maybe_unused]] const auto& [capture_running, live_running, composite_ready, hold_record_unreadable, camera_hold, settings_write_hold,
        condition_available, lifetime_short, single_shot_offered, condition_sha256, registration_sha256] = facts;
    return facts;
}

// The press of the rest of the program that the flow judges while a calibration is open.
[[nodiscard]] inline RecalibrationOtherPress OtherPressOf(WpdAgentV4Press press) {
    switch (press) {
    case WpdAgentV4Press::StartLive: return RecalibrationOtherPress::start_live;
    case WpdAgentV4Press::StopLive: return RecalibrationOtherPress::stop_live;
    case WpdAgentV4Press::StepPosition: return RecalibrationOtherPress::step_position;
    case WpdAgentV4Press::CapturePair: return RecalibrationOtherPress::capture_pair;
    case WpdAgentV4Press::ReturnToAutomatic: return RecalibrationOtherPress::return_to_automatic;
    case WpdAgentV4Press::ReleaseCameraHold: return RecalibrationOtherPress::release_camera_hold;
    case WpdAgentV4Press::ApproveCaptureSettings: return RecalibrationOtherPress::approve_capture_settings;
    default: break;
    }
    throw std::logic_error("not a press of v3");
}

[[nodiscard]] inline bool IsCalibrationShotPurpose(WpdAgentV4CapturePurpose purpose) {
    return purpose == WpdAgentV4CapturePurpose::CalibrationMat || purpose == WpdAgentV4CapturePurpose::CalibrationDrawing;
}

// The code of a press of the calibration that the flow did not accept and gave no refusal for (an event that does not fit its stage).
[[nodiscard]] inline WpdAgentV4PressCode UnfitCodeOf(WpdAgentV4Press press) {
    switch (press) {
    case WpdAgentV4Press::RecalibrationOpen: return WpdAgentV4PressCode::Busy;
    case WpdAgentV4Press::RecalibrationShoot: return WpdAgentV4PressCode::ShotNotOffered;
    case WpdAgentV4Press::RecalibrationAbort: return WpdAgentV4PressCode::NotComputing;
    case WpdAgentV4Press::RecalibrationDecide: return WpdAgentV4PressCode::OutcomeChanged;
    default: return WpdAgentV4PressCode::FlowChanged;
    }
}

// The row of one of the five presses of the calibration: it follows the choices (rule 17). Allowed: an enabled choice of the press is there
// (for Decide and Leave: a choice of the press is there). Refused: the reason of the press's disabled choice, else the sentence of the code
// that a press now would have.
[[nodiscard]] inline WpdAgentV4PressStatus CalibrationPressRow(WpdAgentV4Press press, const WpdAgentV4Calibration& calibration, bool running) {
    using A = WpdAgentV4CalibrationAction;
    std::vector<A> actions;
    bool any_shown = false;
    switch (press) {
    case WpdAgentV4Press::RecalibrationOpen: actions = {A::Open}; break;
    case WpdAgentV4Press::RecalibrationShoot: actions = {A::ShootMat, A::ShootDrawing}; break;
    case WpdAgentV4Press::RecalibrationAbort: actions = {A::Abort}; break;
    case WpdAgentV4Press::RecalibrationDecide: actions = {A::Use, A::UseUnchecked, A::Retake, A::Quit}; any_shown = true; break;
    default: actions = {A::Leave}; any_shown = true; break;
    }
    WpdAgentV4PressStatus row{press, false, {}};
    const WpdAgentV4CalibrationChoice* disabled = nullptr;
    for (const auto& choice : calibration.choices) {
        if (std::ranges::find(actions, choice.action) == actions.end()) continue;
        if (choice.enabled || any_shown) row.allowed = true;
        else if (!disabled) disabled = &choice;
    }
    if (row.allowed) return row;
    if (disabled && !disabled->reason.empty()) row.reason = disabled->reason;
    else row.reason = RefusalTextOf(running ? WpdAgentV4PressCode::CaptureRunning : UnfitCodeOf(press));
    return row;
}

// The v4 state from the v3 state: presses 7 -> 12 (the v3 rows overridden by RecalibrationJudgeOtherPress while the phase is not idle; the five
// calibration rows from the choices, rule 17), capture.purpose, capture.allowed (calibrating while the phase is not idle and nothing is captured),
// the capture row and status Composing while the desk composes, inForce.sequence null when placement.source is none.
[[nodiscard]] inline WpdAgentV4StatePayload MakeWpdAgentV4State(const WpdAgentV3StatePayload& stage3, std::optional<WpdAgentCapturePurpose> purpose,
    WpdAgentV4Calibration calibration, RecalibrationPhase phase, bool desk_composing) {
    using Status = WpdAgentV3CaptureStatus;
    WpdAgentV4StatePayload state;
    state.cameras = stage3.cameras;
    state.composite = stage3.composite;
    state.placement = stage3.placement;
    state.level = stage3.level;
    state.step_cameras = stage3.step_cameras;
    state.holds = stage3.holds;
    state.holds_readable = stage3.holds_readable;
    state.settings = stage3.settings;

    state.capture.status = stage3.capture.status;
    state.capture.rows = stage3.capture.rows;
    state.capture.result = stage3.capture.result;
    state.capture.allowed.allowed = stage3.capture.allowed.allowed;
    if (stage3.capture.allowed.code) state.capture.allowed.code = static_cast<WpdAgentV4PressCode>(*stage3.capture.allowed.code);
    state.capture.allowed.reason = stage3.capture.allowed.reason;
    if (desk_composing) {
        // The desk makes the composite of the drawing's pair: the capture says so, as a pair capture does while it composes (the holds are
        // not listed while a capture runs).
        state.capture.status = Status::Composing;
        state.capture.rows.clear();
        auto row = capture_stage_text::DescribeProgress(capture_stage_text::Progress::Composing);
        state.capture.rows.push_back({std::string(row.kind), std::move(row.text)});
        state.capture.result.reset();
        state.holds.clear();
        state.holds_readable = true;
    }
    const bool running = IsWpdAgentV3CaptureRunning(state.capture.status);
    state.capture.purpose = state.capture.status == Status::None ? WpdAgentV4CapturePurpose::None :
        PipePurposeOf(purpose.value_or(WpdAgentCapturePurpose::pair));
    // A calibration shot that ended with no composite offers no choice (v4 rule 26); the stage 3 result keeps the retake of a v3 result.
    if (state.capture.result && IsCalibrationShotPurpose(state.capture.purpose) && state.capture.result->kind == WpdAgentV3ResultKind::None)
        state.capture.result->choices.clear();
    if (running) {
        state.capture.allowed = {false, WpdAgentV4PressCode::CaptureRunning, RefusalTextOf(WpdAgentV4PressCode::CaptureRunning)};
    } else if (phase != RecalibrationPhase::idle) {
        state.capture.allowed = {false, WpdAgentV4PressCode::Calibrating, RefusalTextOf(WpdAgentV4PressCode::Calibrating)};
    }

    for (std::size_t i = 0; i < stage3.presses.size() && i < kWpdAgentV3Presses.size(); ++i) {
        const auto press = static_cast<WpdAgentV4Press>(stage3.presses[i].press);
        WpdAgentV4PressStatus row{press, stage3.presses[i].allowed, stage3.presses[i].reason};
        if (press == WpdAgentV4Press::CapturePair) {
            row = {press, state.capture.allowed.allowed, state.capture.allowed.reason};
        } else if (phase != RecalibrationPhase::idle || desk_composing) {
            const auto judged = RecalibrationJudgeOtherPress(desk_composing ? RecalibrationPhase::composing : phase, OtherPressOf(press));
            if (const auto code = PressCodeOf(judged)) row = {press, false, RefusalTextOf(*code)};
        }
        state.presses.push_back(std::move(row));
    }
    for (const auto press : {WpdAgentV4Press::RecalibrationOpen, WpdAgentV4Press::RecalibrationShoot, WpdAgentV4Press::RecalibrationAbort,
             WpdAgentV4Press::RecalibrationDecide, WpdAgentV4Press::RecalibrationLeave}) {
        auto row = CalibrationPressRow(press, calibration, running);
        if (running && row.allowed) row = {press, false, RefusalTextOf(WpdAgentV4PressCode::CaptureRunning)};
        state.presses.push_back(std::move(row));
    }

    if (state.placement.source == WpdAgentV3PlacementSource::None) {
        // No condition is drawn: no revision is in force for the screen.
        calibration.in_force.sequence.reset();
        calibration.in_force.mark = WpdAgentV4Mark::NotCalibrated;
        calibration.in_force.chip.clear();
        calibration.in_force.rows.clear();
    }
    state.calibration = std::move(calibration);
    return state;
}

// The v3 request of one of the seven presses of v3.
[[nodiscard]] inline WpdAgentV3Request V3RequestOf(const WpdAgentV4Request& request) {
    WpdAgentV3Request forwarded;
    forwarded.request_id = request.request_id;
    forwarded.operation = WpdAgentV3Operation::Press;
    forwarded.press = static_cast<WpdAgentV3Press>(request.press);
    forwarded.press_id = request.press_id;
    forwarded.camera_alias = request.camera_alias;
    forwarded.direction = request.direction;
    forwarded.size = request.size;
    forwarded.seen_serial = request.seen_serial;
    forwarded.seen_hold_serial = request.seen_hold_serial;
    forwarded.seen_settings_serial = request.seen_settings_serial;
    return forwarded;
}

// The job of a pair capture with the mark of the calibration in force when it was pressed (ADR-0048, using it in the camera app, 4): a composite
// made while that mark is on the side of "unchecked" gets the row `calibrationMark` (the shared sentence) and one record in its run, on the worker,
// and the host's log says it once when the capture is finished, on the host thread. The line of the log is the development window's for its pair
// capture. Any other result, or a mark that is not on that side, leaves the job as it was.
[[nodiscard]] inline WpdAgentStillCaptureJob WithComposedOnUncheckedMark(WpdAgentStillCaptureJob job, RecalibrationMarkState mark,
    std::function<void(std::string_view)> log) {
    if (!RecalibrationComposedOnUncheckedRow(mark) || !job.run || !job.finish) return job;
    auto recorded = std::make_shared<std::atomic<bool>>(false);
    job.run = [run = std::move(job.run), mark, recorded](CameraHoldSession& holds, WpdAgentStillCaptureControl& control) {
        auto completion = run(holds, control);
        try {
            if (wpd_agent_recalibration_desk_detail::AddComposedOnUncheckedRow(completion.result, mark) && completion.run)
                recorded->store(wpd_agent_recalibration_desk_detail::WriteComposedOnUncheckedRecord(*completion.run, mark));
        } catch (...) {}
        return completion;
    };
    job.finish = [finish = std::move(job.finish), mark, recorded, log = std::move(log)](const WpdAgentStillCaptureCompletion& completion) {
        if (log && completion.result.kind == WpdAgentV3ResultKind::Composite) {
            try {
                log("pair_composed_on_unchecked=1 mark_state=" + std::string(RecalibrationMarkStateCode(mark)));
                if (!recorded->load()) log("pair_composed_on_unchecked_record=0");
            } catch (...) {}
        }
        finish(completion);
    };
    return job;
}

// The stage 3 boundaries with the pair capture's freezing wrapped: the job it makes carries the mark that the session put in `mark_at_press` just
// before it forwarded the press (WithComposedOnUncheckedMark). Empty: the job as it was (no press of the session is in progress).
template<class Stage2Session>
[[nodiscard]] WpdAgentStage3Boundaries<Stage2Session> WithPairCaptureMark(WpdAgentStage3Boundaries<Stage2Session> stage3,
    std::shared_ptr<const std::optional<RecalibrationMarkState>> mark_at_press, std::function<void(std::string_view)> log) {
    if (!stage3.freeze_capture) return stage3;
    stage3.freeze_capture = [freeze = std::move(stage3.freeze_capture), mark_at_press = std::move(mark_at_press), log = std::move(log)](
        Stage2Session& stage, const record_store::RunId& id, const std::vector<std::string>& aliases, std::string_view digest,
        WpdAgentStillClock::time_point deadline, std::uint32_t seen_serial) -> std::optional<WpdAgentStillCaptureJob> {
        auto job = freeze(stage, id, aliases, digest, deadline, seen_serial);
        if (!job || !mark_at_press || !mark_at_press->has_value()) return job;
        return WithComposedOnUncheckedMark(std::move(*job), **mark_at_press, log);
    };
    return stage3;
}

// The press of the calibration as an event of the flow.
[[nodiscard]] inline RecalibrationFlowEvent FlowEventOf(const WpdAgentV4Request& request) {
    switch (request.press) {
    case WpdAgentV4Press::RecalibrationOpen: return RecalibrationFlowEvent::Open();
    case WpdAgentV4Press::RecalibrationShoot:
        return RecalibrationFlowEvent::Shoot(request.shot == WpdAgentV4Shot::Drawing ? RecalibrationShot::drawing : RecalibrationShot::mat,
            request.seen_flow_serial);
    case WpdAgentV4Press::RecalibrationAbort: return RecalibrationFlowEvent::Abort(request.seen_flow_serial);
    case WpdAgentV4Press::RecalibrationDecide: {
        auto decision = RecalibrationDecision::quit;
        switch (request.decision) {
        case WpdAgentV4Decision::Use: decision = RecalibrationDecision::use; break;
        case WpdAgentV4Decision::UseUnchecked: decision = RecalibrationDecision::use_unchecked; break;
        case WpdAgentV4Decision::Retake: decision = RecalibrationDecision::retake; break;
        case WpdAgentV4Decision::Quit: decision = RecalibrationDecision::quit; break;
        }
        return RecalibrationFlowEvent::Decide(decision, request.seen_flow_serial, request.seen_outcome_id);
    }
    case WpdAgentV4Press::RecalibrationLeave: return RecalibrationFlowEvent::Leave(request.seen_flow_serial);
    default: break;
    }
    throw std::logic_error("not a press of the calibration");
}

} // namespace wpd_agent_v4_session_detail

template<class Stage2Session>
class WpdCameraAgentV4Session final {
public:
    template<class... Stage2Args>
    WpdCameraAgentV4Session(WpdAgentStage3Boundaries<Stage2Session> stage3, WpdAgentRecalibrationBoundaries recalibration,
        Stage2Args&&... stage2_args)
        : connected_(WpdAgentRecalibrationConnected(recalibration)), lifetime_permits_(recalibration.lifetime_permits),
          pair_mark_(std::make_shared<std::optional<RecalibrationMarkState>>()),
          stage3_(wpd_agent_v4_session_detail::WithPairCaptureMark(std::move(stage3),
              std::shared_ptr<const std::optional<RecalibrationMarkState>>(pair_mark_), recalibration.log),
              std::forward<Stage2Args>(stage2_args)...),
          desk_(std::move(recalibration)) {}

    std::vector<std::string> RegisteredAliases() { return stage3_.RegisteredAliases(); }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return stage3_.StepSizes(); }
    auto Frame(const std::string& alias) { return stage3_.Frame(alias); }
    auto CompositeFrame() { return stage3_.CompositeFrame(); }

    // stage3_.Tick(); TakeCalibrationShot -> desk.ShotEnded; desk.Advance; ResumeLiveOnce / ShowCalibrationResult / the verified review to
    // the live view. The facts are read only when the desk needs them (a shot ended, or the flow waits for the drawing or for its worker).
    void Tick() {
        stage3_.Tick();
        std::optional<WpdAgentRecalibrationFacts> facts;
        const auto facts_now = [&]() -> const WpdAgentRecalibrationFacts& {
            if (!facts) facts = Facts();
            return *facts;
        };
        if (auto shot = stage3_.TakeCalibrationShot()) {
            if (desk_.ShotEnded(std::move(*shot), facts_now())) (void)stage3_.ResumeLiveOnce();
            facts.reset();
        }
        const auto phase = desk_.Phase();
        if (phase != RecalibrationPhase::awaiting_drawing && phase != RecalibrationPhase::computing &&
            phase != RecalibrationPhase::committing && phase != RecalibrationPhase::composing) return;
        auto tick = desk_.Advance(facts_now());
        if (tick.composed) stage3_.ShowCalibrationResult(std::move(tick.composed->first), tick.composed->second);
        if (tick.verified_review) ApplyVerifiedReview(*tick.verified_review);
        if (tick.resume_live) (void)stage3_.ResumeLiveOnce();
    }

    void RequestStop() {
        desk_.RequestStop();
        stage3_.RequestStop();
    }

    // The cameras are closed first and the desk's worker is waited for after: the worker reads saved files and writes through its sinks, and
    // never uses a camera or a session, so a long job must not delay the close of the cameras (the same order as the tilt's measuring).
    void StopAndClose() {
        desk_.RequestStop();
        stage3_.StopAndClose();
        desk_.Wait();
    }

    std::variant<WpdAgentV4StatePayload, WpdAgentV4Rejection> State() {
        auto base = stage3_.State();
        const auto* stage3 = std::get_if<WpdAgentV3StatePayload>(&base);
        if (!stage3) return std::get<WpdAgentV3Rejection>(base);
        auto facts = Facts();
        // The rows of the way in say that a hand position is dropped only while there is one: placement.source of this very state.
        facts.position_set_by_hand = stage3->placement.source == WpdAgentV3PlacementSource::Manual;
        const bool composing = desk_.Composing();
        const auto purpose = composing ? std::optional{desk_.ComposingPurpose()} : stage3_.CapturePurpose();
        auto state = wpd_agent_v4_session_detail::MakeWpdAgentV4State(*stage3, purpose, desk_.StateOf(facts), desk_.Phase(), composing);
        const auto aliases = RegisteredAliases();
        if (CheckWpdAgentV4State(state, &aliases)) return WpdAgentV4Rejection::AgentFailure;
        if (!WpdAgentV4HoldsInOrder(state)) return WpdAgentV4Rejection::AgentFailure;
        return state;
    }

    std::optional<WpdAgentV4PressCode> Press(const WpdAgentV4Request& request) {
        namespace detail = wpd_agent_v4_session_detail;
        if (static_cast<std::size_t>(request.press) < kWpdAgentV3Presses.size()) {
            const auto phase = desk_.Phase();
            if (phase != RecalibrationPhase::idle) {
                if (const auto code = detail::PressCodeOf(RecalibrationJudgeOtherPress(phase, detail::OtherPressOf(request.press))))
                    return code;
            }
            // A pair capture is begun with the mark of the calibration in force now (the mark that the state shows), fixed for its composite.
            if (request.press == WpdAgentV4Press::CapturePair) *pair_mark_ = desk_.MarkInForce();
            std::optional<WpdAgentV3PressCode> refused;
            try {
                refused = stage3_.Press(detail::V3RequestOf(request));
            } catch (...) {
                pair_mark_->reset();
                throw;
            }
            pair_mark_->reset();
            if (!refused) return std::nullopt;
            return static_cast<WpdAgentV4PressCode>(*refused);
        }
        const auto facts = Facts();
        const auto step = desk_.Judge(detail::FlowEventOf(request), facts);
        if (!step.accepted) {
            // The one refusal that changes the flow: the drawing's shot under another condition or registration goes back to the guide.
            if (step.refusal == RecalibrationRefusal::condition_changed || step.refusal == RecalibrationRefusal::registration_changed) {
                if (desk_.Adopt(step, facts)) (void)stage3_.ResumeLiveOnce();
            }
            return detail::PressCodeOf(step.refusal).value_or(detail::UnfitCodeOf(request.press));
        }
        if (step.effects.request_capture) {
            const auto purpose = step.effects.capture_shot == RecalibrationShot::drawing ? WpdAgentCapturePurpose::calibration_drawing :
                WpdAgentCapturePurpose::calibration_mat;
            if (const auto refused = stage3_.BeginCalibrationCapture(purpose)) {
                // A refusal of the capture path is said with its own code; a code the shoot press does not have (a stale serial cannot be
                // one: the serial is P's own) is said as the composite not being ready.
                const auto code = static_cast<WpdAgentV4PressCode>(*refused);
                return IsWpdAgentV4PressCodeOf(WpdAgentV4Press::RecalibrationShoot, code) ? code : WpdAgentV4PressCode::CompositeNotReady;
            }
        }
        if (desk_.Adopt(step, facts)) (void)stage3_.ResumeLiveOnce();
        return std::nullopt;
    }

private:
    std::optional<AgentCondition> ConditionInForce() {
        if constexpr (requires(Stage2Session& stage) { stage.ConditionInForce(); }) {
            return stage3_.Stage2().ConditionInForce();
        } else {
            return std::nullopt;
        }
    }

    // The facts of a step. The mark is read again when the condition that the live session read changed since the last facts.
    WpdAgentRecalibrationFacts Facts() {
        const auto stage3 = stage3_.CalibrationFacts();
        const auto condition = ConditionInForce();
        bool lifetime = false;
        if (connected_) {
            try { lifetime = lifetime_permits_(); }
            catch (...) { lifetime = false; }
        }
        WpdAgentRecalibrationFacts facts;
        facts.flow = wpd_agent_v4_session_detail::CalibrationFactsOf(stage3, condition, lifetime);
        facts.sessions_closed = stage3.sessions_closed;
        if (condition && condition->Read()) {
            const auto sequence = condition->source.loaded_v3->condition.revision.sequence;
            if (sequence >= 1 && sequence <= kWpdAgentV4MaxSequence) facts.sequence_in_force = sequence;
        }
        if (facts.flow.condition_sha256 != condition_seen_) {
            condition_seen_ = facts.flow.condition_sha256;
            desk_.RefreshMark();
        }
        return facts;
    }

    // The record of the decided composite goes to the live view of the session, as a pair capture's does (the runtime takes it only for the
    // condition it draws). A stage 2 session without a position runtime (a test's) takes nothing.
    void ApplyVerifiedReview(const a0::m2::experimental::SavedFixedCompositeRegistration& record) {
        if constexpr (requires(Stage2Session& stage) { stage.PositionRuntime(); }) {
            try {
                if (const auto runtime = stage3_.Stage2().PositionRuntime()) (void)ApplyCaptureRecordToLive(runtime.get(), record);
            } catch (...) {}
        } else {
            (void)record;
        }
    }

    bool connected_;
    std::function<bool()> lifetime_permits_;
    // The mark of the calibration in force while a CapturePair press is forwarded (empty otherwise); read by the freezing of the capture's job
    // (WithPairCaptureMark). Declared before stage3_, which is made with it.
    std::shared_ptr<std::optional<RecalibrationMarkState>> pair_mark_;
    WpdCameraAgentV3Session<Stage2Session> stage3_;
    WpdAgentRecalibrationDesk desk_;
    std::string condition_seen_;
};

} // namespace a0::phase0::experimental
