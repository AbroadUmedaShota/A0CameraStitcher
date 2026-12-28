#pragma once

// The calibration's side of WpdAgentRecalibrationBoundary (wpd_agent_recalibration.hpp): the desk of the one-button recalibration
// (wpd_agent_recalibration_desk.hpp) behind the functions of the boundary. Header only. Read by the translation unit of
// A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION (src/phase0/wpd_agent_recalibration.cpp), which gives it the product's boundaries of the desk, and by
// the tests, which give their own; the standard Agent never reads it (tests/wpd_camera_agent_source_tests.cmake).
//
// What it adds to the desk, and nothing else:
//  - the facts of the flow from the session's facts (every field, in one place);
//  - a Recalibration press: the event of the flow, the shot that the flow asks for begun through the session, and the code of a refusal (the
//    desk keeps the refusal row and logs the flow's word, WpdAgentRecalibrationDesk::Refused);
//  - the rows that say why a failed shot failed, given to the desk with the end of the shot;
//  - the presses of the rest of the program judged in their kind (RecalibrationJudgeOtherPress);
//  - the mark of the condition that the live session draws with, given to a pair capture's job at its press, as the session passes that
//    condition (the desk reads nothing when the mark is already that condition's: WpdAgentRecalibrationDesk::MarkForPair).
// Every sentence comes from recalibration_text.hpp or from the rows the capture made: none is made here.
#include "a0/phase0/experimental/recalibration_flow.hpp"
#include "a0/phase0/experimental/recalibration_mark.hpp"
#include "a0/phase0/experimental/recalibration_text.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_desk.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

namespace wpd_agent_recalibration_over_detail {

// The facts of the flow, every field, from the session's facts and the lifetime. This is the only place that fills them: a field left at its
// default would say "nothing is in the way" (recalibration_flow.hpp).
[[nodiscard]] inline RecalibrationHostFacts FlowFactsOf(const WpdAgentRecalibrationSessionFacts& session, bool lifetime_permits) {
    const auto& stage3 = session.stage3;
    // The condition that the flow names: the one that draws, or the one on disk that the placement in force cannot draw (the flow's checks that a
    // pair of shots belongs to one condition then compare the revision on disk).
    const std::string& flow_sha = session.condition_sha256.empty() ? session.uncovered_condition_sha256 : session.condition_sha256;
    const bool condition = !flow_sha.empty();
    RecalibrationHostFacts facts{
        .capture_running = stage3.capture_running,
        .live_running = stage3.live_running,
        .composite_ready = stage3.composite_ready,
        .hold_record_unreadable = stage3.hold_record_unreadable,
        .camera_hold = stage3.camera_hold,
        .settings_write_hold = stage3.settings_write_hold,
        .condition_available = condition,
        .lifetime_short = !lifetime_permits,
        .single_shot_offered = false,   // the operator app has no one-pair shot
        .condition_sha256 = condition ? flow_sha : std::string{},
        .registration_sha256 = stage3.registration_sha256,
    };
    // Eleven fields: a field added to the flow's facts stops the build here until it is filled above.
    [[maybe_unused]] const auto& [capture_running, live_running, composite_ready, hold_record_unreadable, camera_hold, settings_write_hold,
        condition_available, lifetime_short, single_shot_offered, condition_sha256, registration_sha256] = facts;
    return facts;
}

[[nodiscard]] inline RecalibrationOtherPress OtherPressOf(WpdAgentRecalibrationPressKind kind) {
    switch (kind) {
    case WpdAgentRecalibrationPressKind::stop_live: return RecalibrationOtherPress::stop_live;
    case WpdAgentRecalibrationPressKind::holds_cameras: return RecalibrationOtherPress::holds_cameras;
    case WpdAgentRecalibrationPressKind::other: return RecalibrationOtherPress::other;
    }
    throw std::logic_error("unknown kind of press");
}

// The press of the calibration as an event of the flow.
[[nodiscard]] inline RecalibrationFlowEvent FlowEventOf(const WpdAgentV3Request& request) {
    using A = WpdAgentV3RecalibrationAction;
    switch (request.recalibration_action) {
    case A::Open: return RecalibrationFlowEvent::Open();
    case A::ShootMat: return RecalibrationFlowEvent::Shoot(RecalibrationShot::mat, request.seen_flow_serial);
    case A::ShootDrawing: return RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, request.seen_flow_serial);
    case A::Abort: return RecalibrationFlowEvent::Abort(request.seen_flow_serial);
    case A::Use: return RecalibrationFlowEvent::Decide(RecalibrationDecision::use, request.seen_flow_serial, request.seen_outcome_id);
    case A::UseUnchecked:
        return RecalibrationFlowEvent::Decide(RecalibrationDecision::use_unchecked, request.seen_flow_serial, request.seen_outcome_id);
    case A::Retake: return RecalibrationFlowEvent::Decide(RecalibrationDecision::retake, request.seen_flow_serial, request.seen_outcome_id);
    case A::Quit: return RecalibrationFlowEvent::Decide(RecalibrationDecision::quit, request.seen_flow_serial, request.seen_outcome_id);
    case A::Leave: return RecalibrationFlowEvent::Leave(request.seen_flow_serial);
    }
    throw std::logic_error("unknown action of the calibration");
}

// The shot a refusal's sentence is said for: the drawing's for its own press, the mat's for every other.
[[nodiscard]] inline RecalibrationShot ShotOf(const WpdAgentV3Request& request) {
    return request.recalibration_action == WpdAgentV3RecalibrationAction::ShootDrawing ? RecalibrationShot::drawing : RecalibrationShot::mat;
}

// The refusal of the flow that a code of the capture path stands for (a shot the capture path did not begin), for the sentence of its row.
[[nodiscard]] inline RecalibrationRefusal RefusalOfCaptureCode(WpdAgentV3PressCode code) {
    using C = WpdAgentV3PressCode;
    using R = RecalibrationRefusal;
    switch (code) {
    case C::CaptureRunning: return R::capture_running;
    case C::LiveNotRunning: return R::live_not_running;
    case C::CameraHold: return R::camera_hold;
    case C::HoldRecordUnreadable: return R::hold_record_unreadable;
    case C::SettingsWriteHold: return R::settings_write_hold;
    case C::SeenSerialChanged: return R::flow_changed;
    default: return R::composite_not_ready;
    }
}

// The job of a pair capture with the mark of the calibration of the condition that the composite is made with (ADR-0048, using it in the camera
// app, 4): a composite made while that mark is on the side of "unchecked" gets the row `calibrationMark` (the shared sentence) and one record
// in its run when the run is given to the completion, on the worker; the host's log says it once when the capture is finished, on the host
// thread. The line of the log is the development window's for its pair capture. Any other result, or a mark that is not on that side, leaves
// the job as it was.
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

} // namespace wpd_agent_recalibration_over_detail

// The desk and what the boundary adds to it. One per Agent; called under the host lock only.
class WpdAgentRecalibrationOver final {
public:
    explicit WpdAgentRecalibrationOver(WpdAgentRecalibrationBoundaries boundaries)
        : connected_(WpdAgentRecalibrationConnected(boundaries)), lifetime_permits_(boundaries.lifetime_permits), log_(boundaries.log),
          desk_(std::move(boundaries)) {}
    WpdAgentRecalibrationOver(const WpdAgentRecalibrationOver&) = delete;
    WpdAgentRecalibrationOver& operator=(const WpdAgentRecalibrationOver&) = delete;

    // The answer to `calibration`: the desk's (the refusal row and the rows of a failed shot are at the head of its `rows`).
    [[nodiscard]] WpdAgentV3Calibration State(const WpdAgentRecalibrationSessionFacts& session) { return desk_.StateOf(Facts(session)); }

    // A Recalibration press that passed the session's prefix.
    [[nodiscard]] WpdAgentRecalibrationPressEnd Press(const WpdAgentV3Request& request, const WpdAgentRecalibrationSessionFacts& session,
        const WpdAgentRecalibrationBeginShot& begin_shot) {
        namespace detail = wpd_agent_recalibration_over_detail;
        using R = RecalibrationRefusal;
        const auto facts = Facts(session);
        const auto shot = detail::ShotOf(request);
        // `open` while a flow is open: the screen does not know that flow (seenSerialChanged, the sentence of a flow that changed).
        if (request.recalibration_action == WpdAgentV3RecalibrationAction::Open && desk_.Phase() != RecalibrationPhase::idle)
            return Refuse(R::flow_changed, shot, false, std::nullopt);
        const auto step = desk_.Judge(detail::FlowEventOf(request), facts);
        if (!step.accepted) {
            // The one refusal that changes the flow: the drawing's shot under another condition or registration goes back to the guide.
            bool resume = false;
            if (step.refusal == R::condition_changed || step.refusal == R::registration_changed) resume = desk_.Adopt(step, facts);
            // An action that does not fit the stage, with no refusal of its own, is an action of a screen that is not the flow's now.
            return Refuse(step.refusal == R::none ? R::flow_changed : step.refusal, shot, resume, std::nullopt);
        }
        if (step.effects.request_capture) {
            const auto purpose = step.effects.capture_shot == RecalibrationShot::drawing ? WpdAgentCapturePurpose::calibration_drawing :
                WpdAgentCapturePurpose::calibration_mat;
            const auto begun = begin_shot ? begin_shot(purpose) : WpdAgentRecalibrationShotBegin(WpdAgentV3PressCode::CompositeNotReady);
            if (begun.refusal) {
                // A refusal of the capture path is said with its own code; a code the press does not have is said as the composite not ready.
                const auto code = IsWpdAgentV3PressCodeOf(WpdAgentV3Press::Recalibration, *begun.refusal) ? *begun.refusal :
                    WpdAgentV3PressCode::CompositeNotReady;
                // The sentence that the capture path gave (the PC has no room, #469) is shown as it is in place of the sentence of the code.
                return Refuse(detail::RefusalOfCaptureCode(code), shot, false, code, begun.sentence);
            }
        }
        // The step taken clears the rows at the head of the desk's rows (the next press was taken).
        return {std::nullopt, desk_.Adopt(step, facts)};
    }

    // The end of a calibration shot, with the rows that say why a failed shot failed and the warnings of how a shot was taken (the desk
    // puts them at the head of its rows).
    [[nodiscard]] bool ShotEnded(WpdAgentCalibrationShot shot, std::vector<WpdAgentV3Row> shot_rows,
        const WpdAgentRecalibrationSessionFacts& session) {
        return desk_.ShotEnded(std::move(shot), Facts(session), std::move(shot_rows));
    }

    // The flow waits for the drawing or for its worker.
    [[nodiscard]] bool Advancing() const noexcept {
        const auto phase = desk_.Phase();
        return phase == RecalibrationPhase::awaiting_drawing || phase == RecalibrationPhase::computing ||
            phase == RecalibrationPhase::committing || phase == RecalibrationPhase::composing;
    }

    [[nodiscard]] WpdAgentRecalibrationAdvance Advance(const WpdAgentRecalibrationSessionFacts& session) {
        auto tick = desk_.Advance(Facts(session));
        WpdAgentRecalibrationAdvance advance;
        advance.resume_live = tick.resume_live;
        advance.condition_written = tick.condition_written || tick.condition_may_be_written;
        if (tick.composed) {
            advance.composed = std::move(tick.composed->first);
            advance.composed_purpose = tick.composed->second;
            advance.seam_view = std::move(tick.seam_view);
            advance.remake = std::move(tick.remake);
            advance.condition_in_force_sha256 = std::move(tick.condition_in_force_sha256);
        }
        return advance;
    }

    // A press of another kind while the flow is open (RecalibrationJudgeOtherPress), with the flow's sentence.
    [[nodiscard]] std::optional<WpdAgentRecalibrationRefusal> OtherPress(WpdAgentRecalibrationPressKind kind) const {
        namespace names = wpd_agent_recalibration_pipe_detail;
        const auto refusal = RecalibrationJudgeOtherPress(desk_.Phase(), wpd_agent_recalibration_over_detail::OtherPressOf(kind));
        const auto code = names::PressCodeOf(refusal);
        if (!code) return std::nullopt;
        return WpdAgentRecalibrationRefusal{*code,
            wpd_agent_still_capture_detail::FitPipeTextOrEmpty(names::RefusalSentenceOf(refusal, RecalibrationShot::mat))};
    }

    [[nodiscard]] bool HoldsLive() const noexcept {
        const auto phase = desk_.Phase();
        return phase == RecalibrationPhase::composing || phase == RecalibrationPhase::computing || phase == RecalibrationPhase::result ||
            phase == RecalibrationPhase::committing;
    }
    [[nodiscard]] bool Composing() const noexcept { return desk_.Composing(); }

    // The mark that the job carries is the one of the condition that the live session draws the capture with (`session_condition_sha256`, given
    // by the session at the press: the frozen view of the capture is a copy of it), judged by the desk's MarkForPair. It is not the one read at
    // the last `calibration` (`condition_seen_`), which is not the capture's condition when the session was restarted since with nothing asked
    // of the calibration in between. With no condition v3 drawn there is no mark and the job is returned as it was, as the window gives no mark.
    [[nodiscard]] WpdAgentStillCaptureJob MarkPairJob(WpdAgentStillCaptureJob job, std::string_view session_condition_sha256) {
        const auto mark = desk_.MarkForPair(session_condition_sha256);
        if (!mark) return job;
        return wpd_agent_recalibration_over_detail::WithComposedOnUncheckedMark(std::move(job), *mark, log_);
    }

    void Stop() noexcept { desk_.RequestStop(); }
    void Wait() { desk_.Wait(); }

private:
    // The facts of a step. The mark is read again, for the condition that the session now reads, when that condition changed since the last
    // facts, and only if the revision in force is the session's (RefreshMarkOfSession: another tool may have written a revision since the
    // session read its condition, and the mark that the reader gives is the revision in force's). The desk keeps the condition with the mark,
    // so what it is used for does not depend on this being called in time.
    WpdAgentRecalibrationFacts Facts(const WpdAgentRecalibrationSessionFacts& session) {
        bool lifetime = false;
        if (connected_) {
            try { lifetime = lifetime_permits_(); }
            catch (...) { lifetime = false; }
        }
        WpdAgentRecalibrationFacts facts;
        facts.flow = wpd_agent_recalibration_over_detail::FlowFactsOf(session, lifetime);
        facts.sessions_closed = session.stage3.sessions_closed;
        facts.sequence_in_force = session.sequence_in_force;
        facts.position_set_by_hand = session.position_set_by_hand;
        facts.placement = session.placement;
        facts.placement_uncovered = !session.uncovered_condition_sha256.empty();
        // The mark belongs to the condition that draws: a condition the placement cannot draw has none to read, so the key is the session's own.
        if (session.condition_sha256 != condition_seen_) {
            condition_seen_ = session.condition_sha256;
            desk_.RefreshMarkOfSession(condition_seen_);
        }
        return facts;
    }

    // A refused press: the desk's refusal row and the flow's word in its log, and the code (`code` when the capture path gave it, otherwise
    // the flow's refusal's).
    WpdAgentRecalibrationPressEnd Refuse(RecalibrationRefusal refusal, RecalibrationShot shot, bool resume_live,
        std::optional<WpdAgentV3PressCode> code, std::string sentence = {}) {
        desk_.Refused(refusal, shot, std::move(sentence));
        if (!code) code = wpd_agent_recalibration_pipe_detail::PressCodeOf(refusal);
        return {code.value_or(WpdAgentV3PressCode::SeenSerialChanged), resume_live};
    }

    bool connected_;
    std::function<bool()> lifetime_permits_;
    std::function<void(std::string_view)> log_;
    WpdAgentRecalibrationDesk desk_;
    std::string condition_seen_;
};

// The boundary over a desk with the boundaries given. The translation unit of the option gives the product's; a test gives its own. The
// boundary keeps the desk alive (shared by its functions) until the last copy of it is gone.
[[nodiscard]] inline WpdAgentRecalibrationBoundary MakeWpdAgentRecalibrationOver(WpdAgentRecalibrationBoundaries boundaries) {
    // The placement of the two cameras (#463) is not the desk's: it is handed on to the boundary as it was made.
    auto rig_layout = std::move(boundaries.rig_layout);
    boundaries.rig_layout = {};
    // The keeping of a hand-set position (#471) is not the desk's either: handed on as it was made.
    auto keep_hand = std::move(boundaries.keep_hand);
    boundaries.keep_hand = {};
    const auto over = std::make_shared<WpdAgentRecalibrationOver>(std::move(boundaries));
    WpdAgentRecalibrationBoundary boundary;
    boundary.rig_layout = std::move(rig_layout);
    boundary.keep_hand = std::move(keep_hand);
    boundary.state = [over](const WpdAgentRecalibrationSessionFacts& session) { return over->State(session); };
    boundary.press = [over](const WpdAgentV3Request& request, const WpdAgentRecalibrationSessionFacts& session,
                         const WpdAgentRecalibrationBeginShot& begin_shot) { return over->Press(request, session, begin_shot); };
    boundary.shot_ended = [over](WpdAgentCalibrationShot shot, std::vector<WpdAgentV3Row> shot_rows,
                              const WpdAgentRecalibrationSessionFacts& session) {
        return over->ShotEnded(std::move(shot), std::move(shot_rows), session);
    };
    boundary.advancing = [over] { return over->Advancing(); };
    boundary.advance = [over](const WpdAgentRecalibrationSessionFacts& session) { return over->Advance(session); };
    boundary.other_press = [over](WpdAgentRecalibrationPressKind kind) { return over->OtherPress(kind); };
    boundary.holds_live = [over] { return over->HoldsLive(); };
    boundary.composing = [over] { return over->Composing(); };
    boundary.mark_pair_job = [over](WpdAgentStillCaptureJob job, std::string_view session_condition_sha256) {
        return over->MarkPairJob(std::move(job), session_condition_sha256);
    };
    boundary.stop = [over] { over->Stop(); };
    boundary.wait = [over] { over->Wait(); };
    return boundary;
}

} // namespace a0::phase0::experimental
