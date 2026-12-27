#pragma once
// The job of the recalibration of camera B from one pair (#434; docs/design/recalibration-from-pair.md 2.2 to 2.7). Header only, no window
// and no camera: the preview, the development command line and the camera program run the same code.
//
//  RunRecalibrationJobCore  reads the condition in force (read only), decodes the two originals, asks the computation of
//                           fixed_composite_recalibration.hpp for a proposal, composes a sample with the candidate (the same composite
//                           a capture makes, with the candidate as an in-memory selection), classifies what was found, and hands a
//                           record to a RecalibrationRecordSink. It never writes into the settings folder.
//
// The core makes, writes, copies and removes no file itself. Everything it keeps goes through the sink: the folder of the record, every
// record file (by a plain name and its bytes, never by a path), the log, the folder that the sample composite is written into and, when the
// originals are not named the way the review writer takes them, the sink's answer to SampleOriginals, which may be a refusal. The sample
// composite is written by the review writer's own guarded code, into the folder that the sink names. The job is written once for every
// caller; a caller differs only by its sink. The confirmation that writes into the settings folder is not part of the job
// (recalibration_confirm_core.hpp decides it; recalibration_job.hpp gives it the window's folder).
//
// The live view must be stopped while the job runs (it takes the cores and about 217 MB for the two originals): the job asks the caller
// to say so (`live_view_stopped`) and refuses otherwise. The caller (the preview) owns that; nothing here touches a camera or a session.
//
// What is checked and what is not (the owner's decision on Q3): findings are of three classes (recalibration_text.hpp).
//   no_candidate / rejected  the calibration is not offered, whatever the policy (a code of OfferedWhenFoundWrong is turned to
//                            `unverified` when a candidate exists and the policy is FoundWrongPolicy::offer_with_warning, #470).
//   unverified               the check could not be made because there was too little to measure (too few marks), and nothing was
//                            found wrong. With the policy `confirm_with_warning` the verdict is `usable_unverified` and the person may
//                            confirm after seeing the warning; with `refuse_to_confirm` it is `unusable`. The policy is the constant
//                            kRecalibrationUnverifiedPolicy, one place. An estimate that is undetermined counts as this only when ALL of
//                            its reasons are of the "too few marks" family (content_registration::AssessEvidenceShortage, the one place
//                            that decides it); one other reason, or one that is not known, makes it `rejected`. The gate is told apart by
//                            the codes of its findings (ClassifySample), not by its state. A gate that did not run, or whose own setting
//                            is inconsistent (gate-undetermined), is a check that did not work: it is `rejected`.
//   line unconfirmed        the gate could not measure the seam (cause unmeasurable) because a point near or over the line was not confirmed by a
//                           second measurement (`unconfirmed-content`), and both estimates were `verified`. It is offered like "line not met", with
//                           the line and the largest measured value in the sentence, when kRecalibrationLineNotMetPolicy allows it. Any other
//                           condition (an estimate that is not `verified`, a gate that is undetermined, an excess that was measured, content in
//                           one camera only) leaves the finding `rejected`.
//   line not met            the seam gate measured an excess over its line (cause lift, pose or displacement) in the sample, and the estimate
//                           of the check on the new profile and the estimate of the sample were both `verified`. It is told apart from `rejected`
//                           and counts like `unverified`: the sentence says how far the seam is from the line (about a tenth of a millimetre in
//                           the condition's own value), and the person decides after seeing the number and the sample. The line and the gate's
//                           decision are not changed. kRecalibrationLineNotMetPolicy is the one place that says whether this is offered. When
//                           either estimate is not `verified` (a doubt, a shortage of marks, an estimate that was not made), the excess stays
//                           `rejected`. The lines that stop a calibration (tilt, height, the range check, the rows B does not see, the
//                           right edge) are findings of the computation and are not touched.
// Nothing about "unchecked" is stored in the condition (its format is not changed): the mark is in the record of the staging folder
// (recalibration-report.json, and confirmation.json after a confirmation) and in the log.
//
// The SHA-256 provider is a parameter (StillReview does not link the camera core, which holds the other one); nothing here uses
// a0_phase0_core. No path and no machine identifier is written to the screen lines, the log lines or the report.
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_profile_common.hpp"
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/parallax_correction.hpp"
#include "a0/m2/experimental/still_review.hpp"
#include "a0/m2/optical_planner.hpp"
#include "a0/phase0/experimental/pair_review_registration.hpp"
#include "a0/phase0/experimental/recalibration_text.hpp"
#include "a0/phase0/experimental/seam_crops_encode.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <new>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

// ---- The owner's decisions, in one place ----
// Q1 where the seam goes, Q2 how big the composite is, Q3 what to do with a calibration that could not be checked. Each is a default
// of the request; a caller (or a test) may pass the other value.
enum class UnverifiedPolicy {confirm_with_warning,refuse_to_confirm};
// What the gate's `unconfirmed-content` (a point over the line that a second measurement could not confirm) and `one-sided-content`
// (content in one camera only) mean. Both are "measured, and it looked wrong", not "too little to measure": the default refuses them
// (`reject`). `allow_with_warning` makes them `unverified`, a calibration the person may confirm after the warning.
// kRecalibrationSuspectContentPolicy is the only place that says which; the tests run both values. One case is offered whatever this says:
// `unconfirmed-content` in a sample whose seam could not be measured, when both estimates are `verified` and kRecalibrationLineNotMetPolicy
// allows it (the "line unconfirmed" case below). `one-sided-content` is never offered by that route.
enum class SuspectContentPolicy {reject,allow_with_warning};
// What a seam over the gate's line means when both estimates are verified (see "line not met" above). `reject` gives the earlier behaviour
// (a seam over the line is `gate-fail`, never confirmed); `allow_with_warning` offers it with the number, for the person to decide.
enum class LineNotMetPolicy {reject,allow_with_warning};
// What a finding that says "checked and it looked wrong" or "the check did not work" means when a candidate was made (the owner, 2026-12-25:
// a calibration is not stopped outright; it is offered with what was found, for the person to decide on the sample). `reject` gives the
// earlier behaviour (never confirmed). The findings that it covers are those of OfferedWhenFoundWrong: the check of the new profile and the
// sample's estimate and seam gate. A job that could not make a candidate or a sample and a record that cannot be read are not among them.
// The three lines of the mat stage (the tilt, the bottom cut, the right edge) follow the same policy by another road (the owner, 2026-12-27):
// under offer_with_warning the job asks the computation to offer a calibration past them (rc::MatLinePolicy::offer) and says each with its own
// finding (kTiltOverLineCode, kBottomCutOverLineCode, kRightEdgeOverLineCode); under `reject` the computation stops at them as before.
enum class FoundWrongPolicy {reject,offer_with_warning};
[[nodiscard]] inline bool OfferedWhenFoundWrong(std::string_view code){
    for(const char* offered:{"reestimate-not-verified","reestimate-out-of-range","reestimate-doubtful","sample-estimate-doubtful","sample-estimate-out-of-envelope","gate-not-run",
            "gate-fail","gate-undetermined","gate-unconfirmed-content","gate-one-sided-content","gate-transition-outside-band","gate-unknown"})
        if(code==offered)return true;
    return false;
}
inline constexpr a0::m2::experimental::recalibration::SeamPlacement kRecalibrationSeamPlacement=a0::m2::experimental::recalibration::SeamPlacement::band_center;
inline constexpr a0::m2::experimental::recalibration::RasterPlacement kRecalibrationRasterPlacement=a0::m2::experimental::recalibration::RasterPlacement::follow_camera_b;
inline constexpr UnverifiedPolicy kRecalibrationUnverifiedPolicy=UnverifiedPolicy::confirm_with_warning;
inline constexpr SuspectContentPolicy kRecalibrationSuspectContentPolicy=SuspectContentPolicy::reject;
inline constexpr LineNotMetPolicy kRecalibrationLineNotMetPolicy=LineNotMetPolicy::allow_with_warning;
inline constexpr FoundWrongPolicy kRecalibrationFoundWrongPolicy=FoundWrongPolicy::offer_with_warning;
// The time the sample composite may take (the stages it holds are all run). Not a line of acceptance; the 180-second window of a pair
// capture is for the shutter and is not used here (the design, 2.4).
inline constexpr std::chrono::seconds kRecalibrationSampleWindow{900};
// Finding code (class no_candidate) of a placement that the calibration cannot start from: the condition cannot be carried to it
// (MakeProvisionalCondition refused). The code of a placement that is not the one the calibration may write for is
// a0::m2::experimental::kPlacementChangedCode. Both are stopped before anything is made in the staging folder.
inline constexpr std::string_view kPlacementUnusableCode="placement-unusable";
// Finding code (class unverified) of a candidate of the mat path whose right edge the grid of the mat could not measure (the grid does not reach the
// edge, or the measurement's error is over its line). `reason` is the mat stage's code (mat-right-edge-too-few-nodes, mat-right-edge-unmeasurable).
// The candidate is offered with the warning (#468). A right edge that was measured and is over its line is not this: it is kRightEdgeOverLineCode when the
// lines are offered, and stops the candidate (mat-refused) when they are not.
inline constexpr std::string_view kRightEdgeNotConfirmedCode="right-edge-not-confirmed";
// Finding codes (class unverified) of a candidate of the mat path that is past one of the three lines and is offered all the same (rc::MatLinePolicy::offer;
// rc::MatReport::over_line). None begins with "mat-": those are the codes of a refusal of the stage.
//  tilt-over-line        a camera's tilt against the mat. The reason is `exceeded` or `boundary` (one finding for each state that a camera is in).
//  bottom-cut-over-line  what is given up at the bottom since the first calibration. The reason is the cut in cm, one decimal.
//  right-edge-over-line  the right edge's mismatch against the grid of the mat. The reason is the mismatch in mm, one decimal.
inline constexpr std::string_view kTiltOverLineCode="tilt-over-line";
inline constexpr std::string_view kBottomCutOverLineCode="bottom-cut-over-line";
inline constexpr std::string_view kRightEdgeOverLineCode="right-edge-over-line";
inline constexpr std::string_view kTiltOverLineExceededReason="exceeded";
inline constexpr std::string_view kTiltOverLineBoundaryReason="boundary";
// The same two when no candidate could be made for another reason: the tilt is still said, so that the cameras are set right before the next try.
inline constexpr std::string_view kTiltOverLineExceededStoppedReason="exceeded-stopped";
inline constexpr std::string_view kTiltOverLineBoundaryStoppedReason="boundary-stopped";
// The mat path held the registration's ranges to a share of themselves for the range and the creation check to hold (the covers of the two
// cameras overlap by little). The reason is the share in whole percent.
inline constexpr std::string_view kAlignmentRangeNarrowedCode="alignment-range-narrowed";
// Neither the paper's shift nor the check of the new profile could be made for want of marks on the paper: nothing on the paper confirms the numbering.
inline constexpr std::string_view kNumberingNotConfirmedCode="numbering-not-confirmed";
// The grid of the mat was read with the three ways of getting the tilt further apart than usual. The reason is the spread in degrees.
inline constexpr std::string_view kMatGridMethodsDifferCode="mat-grid-methods-differ";
// The grid of the mat was read with its points further from the fitted lattice than usual. The reason is the rms distance in pixels.
inline constexpr std::string_view kMatGridFitLooseCode="mat-grid-fit-loose";
// The paper's shift of the right camera was past its line or doubtful, and was left out of the calibration (MatReport::paper_shift_left_out). The
// reason is the mat stage's own code of it.
inline constexpr std::string_view kPaperShiftLeftOutCode="paper-shift-left-out";
// The numbering of the grid was moved by whole cells on the word of the paper's content (MatReport::numbering_moved_cells). The reason is the larger
// of the two moves, in cells.
inline constexpr std::string_view kNumberingMovedCode="numbering-moved";
// Reason of a numbering-not-confirmed finding when it is not a want of marks: the paper's shift confirms nothing (not measured, or left out) and the
// check of the new profile did not come out verified.
inline constexpr std::string_view kNumberingNotAgreedReason="not-agreed";

// ---- Pure decisions (no files, no images) ----
// How each refusal of the computation counts (docs/design/recalibration-from-pair.md, section 5):
//   no_candidate  no-overlap, band-uncovered, range-collapsed, estimate-failed, estimate-not-verified, stopped: no position was found that
//                 holds, or the raster that follows it cannot be made; nothing to confirm. Only reestimate-not-verified can become
//                 `unverified`, so none of these can be confirmed, with a warning or without
//   rejected      tilt-exceeded, height-exceeded, creation-check-failed, raster-too-large, raster-outside-sheet, profile-invalid,
//                 reestimate-displacement; mat-refused (the path of the mat stopped; `reason` is the code of the mat stage's refusal, "mat-...");
//                 reestimate-not-verified when the estimator on the new profile found the pose out of range (reestimate-out-of-range
//                 when the proposal kept its candidate, the path of the mat: the job then offers it with that warning, and the sentence
//                 must not be the one of a check that could not be made);
//                 reestimate-doubtful (it replaces the code reestimate-not-verified) when that estimator was undetermined for a reason
//                 that is not "too few marks"
//   unverified    reestimate-not-verified when that estimator was undetermined and every one of its reasons is "too few marks"
//   estimate-doubtful  (it replaces the code estimate-not-verified, class no_candidate) when the estimate of the pair was undetermined for a
//                 reason that is not "too few marks" (#456, Q27). An estimate-not-verified finding is then a lack of marks, a pose out of
//                 range, or an estimate that says no reason
// `reason` of an estimate-not-verified finding is the estimator's first reason code; of an estimate-doubtful or a reestimate-doubtful finding,
// the first reason that is not "too few marks"; of a no-overlap finding, the reason of the wide search; of a band-uncovered or range-collapsed finding,
// the lower-level reason that came with the refusal (Proposal::refusal_reason). `limits` are the condition's (alpha and beta of the estimator's first check, and the minimum number of unique blocks).
[[nodiscard]] inline std::vector<RecalibrationFinding> ClassifyProposal(const a0::m2::experimental::recalibration::Proposal& proposal,
    const a0::m2::experimental::content_registration::RegistrationLimits& limits){
    namespace rc=a0::m2::experimental::recalibration;
    namespace cr=a0::m2::experimental::content_registration;
    std::vector<RecalibrationFinding> findings;
    for(const auto refusal:proposal.refusals){
        RecalibrationFinding finding;
        finding.code=std::string(rc::RefusalCode(refusal));
        switch(refusal){
        case rc::Refusal::no_overlap: case rc::Refusal::band_uncovered: case rc::Refusal::range_collapsed:
            finding.klass=FindingClass::no_candidate;
            finding.reason=rc::RefusalReasonOf(proposal,refusal);
            break;
        case rc::Refusal::estimate_failed: case rc::Refusal::stopped:
            finding.klass=FindingClass::no_candidate;break;
        case rc::Refusal::mat_refused:
            // Every code of the mat stage (the eighteen of recalibration_mat.hpp) is rejected, and its own code is the reason. Most are measured
            // refusals. None of them can be confirmed, with a warning or without. (mat-paper-shift-not-measured, a shortage of marks for both the
            // paper's shift and the check of the new profile, no longer comes here with a candidate: the path keeps the candidate and the job offers
            // it with `numbering-not-confirmed`, #470.)
            finding.klass=FindingClass::rejected;
            finding.reason=rc::RefusalReasonOf(proposal,refusal);
            break;
        case rc::Refusal::reestimate_displacement:{
            // The estimate on the new profile held, and the seam still moves by more than the line. A proposal that kept its candidate (the path of the mat)
            // is offered with the number (class unverified; `reason` is the displacement in pixels, one decimal); one that let it go is rejected (#468).
            finding.klass=proposal.candidate?FindingClass::unverified:FindingClass::rejected;
            if(proposal.candidate && std::isfinite(proposal.verification.seam_displacement_px)){
                char text[32];
                std::snprintf(text,sizeof text,"%.1f",proposal.verification.seam_displacement_px);
                finding.reason=text;
            }
            break;
        }
        case rc::Refusal::estimate_not_verified:
            finding.klass=FindingClass::no_candidate;
            if(!proposal.estimate.reasons.empty())finding.reason=proposal.estimate.reasons.front();
            // An undetermined estimate that shows a sign that the placement does not fit (patterns that disagree, an estimate that cannot be
            // trusted, a computation that did not finish) is told apart from one that had too little to measure: the code is
            // estimate-doubtful and the reason is the first one that is not a lack of marks (the same decision as reestimate-doubtful).
            if(proposal.estimate.state==cr::RegistrationState::undetermined && !proposal.estimate.reasons.empty()){
                const auto assessed=cr::AssessEvidenceShortage(proposal.estimate,limits);
                if(!assessed.shortage_only){finding.code="estimate-doubtful";finding.reason=assessed.doubt;}
            }
            break;
        case rc::Refusal::reestimate_not_verified:{
            const auto& check=proposal.verification;
            finding.klass=FindingClass::rejected;
            if(check.state==cr::RegistrationState::undetermined){
                const auto assessed=cr::AssessEvidenceShortage(check.reasons,check.evidence,limits);
                if(assessed.shortage_only){finding.klass=FindingClass::unverified;finding.reason=check.reasons.front();}
                else{finding.code="reestimate-doubtful";finding.reason=assessed.doubt;}
            }else{
                if(proposal.candidate)finding.code="reestimate-out-of-range";
                if(!check.reasons.empty())finding.reason=check.reasons.front();
            }
            break;
        }
        default:
            finding.klass=FindingClass::rejected;break;
        }
        findings.push_back(std::move(finding));
    }
    return findings;
}

// A refusal list that is only "the check could not be made for want of marks": the candidate may be rebuilt from the pose and offered as
// unchecked. The class is the one ClassifyProposal gives (one decision, not a second copy of it).
[[nodiscard]] inline bool OnlyUnverifiedCheck(const a0::m2::experimental::recalibration::Proposal& proposal,
    const a0::m2::experimental::content_registration::RegistrationLimits& limits){
    namespace rc=a0::m2::experimental::recalibration;
    return !proposal.ready && proposal.refusals.size()==1 && proposal.refusals.front()==rc::Refusal::reestimate_not_verified &&
        proposal.verification.performed && proposal.has_pose && !proposal.estimate_record_text.empty() &&
        ClassifyProposal(proposal,limits).front().klass==FindingClass::unverified;
}

// The check of the computation on the new profile came out `verified` and within its own line (VerifyCandidate), so the proposal is
// ready. Anything else (a doubt, a shortage of marks, a pose out of range, an estimate that was not made) is not.
[[nodiscard]] inline bool CandidateCheckVerified(const a0::m2::experimental::recalibration::Proposal& proposal){
    return proposal.ready && proposal.verification.performed && proposal.verification.passed &&
        proposal.verification.state==a0::m2::experimental::content_registration::RegistrationState::verified;
}
// Whether the estimate of that check held, for the sample's seam: CandidateCheckVerified, or the candidate that the computation kept when the
// check's estimate was verified and only its displacement was over the line (the path of the mat; the displacement is its own finding, #468).
// The position of the cameras is confirmed in both; what is not is how far the seam is from its line, which the findings say with their numbers.
[[nodiscard]] inline bool CandidateCheckEstimateHeld(const a0::m2::experimental::recalibration::Proposal& proposal){
    namespace rc=a0::m2::experimental::recalibration;
    if(CandidateCheckVerified(proposal))return true;
    return !proposal.ready && proposal.candidate && proposal.verification.performed &&
        proposal.verification.state==a0::m2::experimental::content_registration::RegistrationState::verified &&
        proposal.refusals.size()==1 && proposal.refusals.front()==rc::Refusal::reestimate_displacement;
}

// What the sample composite said, reduced to what the decision needs.
struct RecalibrationSampleFacts {
    bool composed{};                                              // a v8 record exists
    bool threw{};                                                 // the writer threw (time, memory, ...)
    bool out_of_memory{};
    std::optional<a0::m2::experimental::FixedCompositeSkip> skip; // the writer refused before creating anything
    a0::m2::experimental::content_registration::RegistrationState estimate{a0::m2::experimental::content_registration::RegistrationState::undetermined};
    // The sample's estimate: its reasons, and the counts of its fit (what AssessEvidenceShortage needs, copied from the diagnostics in memory).
    std::vector<std::string> estimate_reasons;
    a0::m2::experimental::content_registration::EvidenceCounts estimate_evidence;
    a0::m2::experimental::registration_gate::GateState gate{a0::m2::experimental::registration_gate::GateState::not_run};
    a0::m2::experimental::registration_gate::GateCause gate_cause{a0::m2::experimental::registration_gate::GateCause::none};
    // The codes of the gate's own findings (the `reason` of each entry of RegistrationGateResult::gate_findings).
    std::vector<std::string> gate_findings;
    // Why the gate did not run (the reason of its entry in the time budget's skipped stages: time-budget or stage-failed); empty when it
    // ran or when no entry is found. Only carried to the finding, which tells the person what to do next.
    std::string gate_skipped_reason;
    // CandidateCheckEstimateHeld of the proposal that the sample was made from. False (the safe side) unless the caller says so.
    bool candidate_check_verified{};
    // The reasons of the seam gate's own findings (RegistrationGateResult::findings, the `reason` of each), and whether the maximum that the
    // sentence names is a measured one (the seam gate had a result and its maximum is not a prediction). The safe side: none, and false.
    std::vector<std::string> gate_reasons;
    bool gate_maximum_measured{};
};

// One finding of the gate (the codes of registration_gate.hpp's GateFinding): how it counts, and the code that carries its sentence.
//   too little to measure (unverified)   nothing-measured, content-unmeasured, dx-unmeasured, placement-unverified
//   measured and it looked wrong         unconfirmed-content, one-sided-content: by `policy` (kRecalibrationSuspectContentPolicy);
//                                        unconfirmed-content is also `unverified` (gate-line-unconfirmed) when `line_unconfirmed_offered`
//   a problem of the composite itself    transition-outside-band, and a code that is not known here (never confirmed)
//   the check itself is broken           gate-undetermined (the setting of the seam measurement is inconsistent): never confirmed
[[nodiscard]] inline RecalibrationFinding ClassifyGateFinding(std::string_view symbol,SuspectContentPolicy policy,bool line_unconfirmed_offered=false){
    const auto suspect=policy==SuspectContentPolicy::allow_with_warning?FindingClass::unverified:FindingClass::rejected;
    if(symbol=="nothing-measured")return {FindingClass::unverified,"gate-nothing-measured",{}};
    if(symbol=="content-unmeasured")return {FindingClass::unverified,"gate-content-unmeasured",{}};
    if(symbol=="dx-unmeasured")return {FindingClass::unverified,"gate-dx-unmeasured",{}};
    if(symbol=="placement-unverified")return {FindingClass::unverified,"gate-placement-unverified",{}};
    if(symbol=="gate-undetermined")return {FindingClass::rejected,"gate-undetermined",{}};
    if(symbol=="unconfirmed-content"){
        if(policy==SuspectContentPolicy::reject && line_unconfirmed_offered)return {FindingClass::unverified,kGateLineUnconfirmedCode,{}};
        return {suspect,"gate-unconfirmed-content",{}};
    }
    if(symbol=="one-sided-content")return {suspect,"gate-one-sided-content",{}};
    if(symbol=="transition-outside-band")return {FindingClass::rejected,"gate-transition-outside-band",{}};
    return {FindingClass::rejected,"gate-unknown",std::string(symbol)};
}

// The seam gate's reason codes that registration_gate.cpp knows (those it decides again or reports as its own). Any other code is a reason that
// this part does not understand.
[[nodiscard]] inline bool KnownSeamGateReason(std::string_view reason){
    for(const char* known:{"seam-misalignment","predicted-misalignment","global-placement-mismatch","unmeasurable-content","no-measurable-block",
            "unpredicted-empty-block","global-placement-unverified","transition-outside-band"})
        if(reason==known)return true;
    return false;
}
// An excess that was measured: the seam gate's reasons name a measured misalignment, and none of them is a prediction, a placement that
// the surroundings contradict, a transition outside the band or a reason that is not known. A cause alone (displacement also covers
// those) does not say it. The gate's own findings are not read here (MeasuredExcessOnly, and ClassifySample for each of them).
[[nodiscard]] inline bool MeasuredExcess(const RecalibrationSampleFacts& facts){
    namespace gate=a0::m2::experimental::registration_gate;
    const bool cause=facts.gate_cause==gate::GateCause::lift || facts.gate_cause==gate::GateCause::pose || facts.gate_cause==gate::GateCause::displacement;
    if(!cause || !facts.gate_maximum_measured)return false;
    bool misalignment=false;
    for(const auto& reason:facts.gate_reasons){
        if(reason=="predicted-misalignment" || reason=="global-placement-mismatch" || reason=="transition-outside-band" || !KnownSeamGateReason(reason))return false;
        if(reason=="seam-misalignment")misalignment=true;
    }
    return misalignment;
}
// A measured excess and nothing beside it: the gate's own findings are empty.
[[nodiscard]] inline bool MeasuredExcessOnly(const RecalibrationSampleFacts& facts){return facts.gate_findings.empty() && MeasuredExcess(facts);}

// The gate and the estimate of the sample. The gate says `fail` for two different things: an excess that it measured (cause lift, pose,
// displacement: checked and wrong, rejected) and a seam that it could not measure (cause unmeasurable). The second, and `undetermined`,
// are told apart by the codes of the gate's findings (ClassifyGateFinding), not by the state: a paper with few marks ends in "too little
// to measure", the case the owner wants a person to be able to decide; a finding of another kind is never confirmed. A gate that is not
// `pass` and gives no finding to explain it is not trusted either (`gate-unknown`), nor is a state that this function does not know. A
// gate that did not run (`not_run`) is never confirmed, whatever the cause (the time ran short, or the stage failed): that is a check that
// did not work, not too little to measure; the cause is carried in the finding's reason, and only the sentence differs. The estimate is
// told apart by all of its reasons.
// An excess that was measured (MeasuredExcess: a seam-misalignment reason and nothing of the kinds that are not a measured excess, a
// measured maximum) is `gate-line-not-met` instead of `gate-fail` only when the policy allows it and both estimates are `verified` (the
// check of the computation and the sample's own); one that is not, or any other cause, is `gate-fail`. The gate's own findings beside
// such an excess (a stretch too short of marks to measure, a point near the line that a second measurement did not confirm) are each
// their own finding after it (ClassifyGateFinding, the unconfirmed point as `gate-line-unconfirmed`), so the person sees the number and
// what was not measured and decides (#468). One of them that is never offered (one-sided-content by the policy, transition-outside-band,
// gate-undetermined, a code that is not known) leaves the whole a `gate-fail`, as before.
// A seam that could not be measured because a point near or over the line was not confirmed (`unconfirmed-content`, cause unmeasurable) is
// `gate-line-unconfirmed` on the same two conditions (both estimates `verified`, kRecalibrationLineNotMetPolicy allows it); otherwise it
// stays `gate-unconfirmed-content`, which `policy` decides.
[[nodiscard]] inline std::vector<RecalibrationFinding> ClassifySample(const RecalibrationSampleFacts& facts,
    const a0::m2::experimental::content_registration::RegistrationLimits& limits,
    SuspectContentPolicy policy=kRecalibrationSuspectContentPolicy,
    LineNotMetPolicy line_policy=kRecalibrationLineNotMetPolicy){
    namespace cr=a0::m2::experimental::content_registration;
    namespace gate=a0::m2::experimental::registration_gate;
    std::vector<RecalibrationFinding> findings;
    const auto add=[&](FindingClass klass,const char* code,std::string reason={}){findings.push_back({klass,code,std::move(reason)});};
    if(facts.out_of_memory){add(FindingClass::rejected,"out-of-memory");return findings;}
    if(facts.threw){add(FindingClass::rejected,"sample-failed");return findings;}
    if(facts.skip){add(FindingClass::rejected,"sample-skipped");return findings;}
    if(!facts.composed){add(FindingClass::rejected,"sample-failed");return findings;}
    if(facts.estimate==cr::RegistrationState::undetermined){
        const auto assessed=cr::AssessEvidenceShortage(facts.estimate_reasons,facts.estimate_evidence,limits);
        if(assessed.shortage_only)add(FindingClass::unverified,"sample-estimate-undetermined",facts.estimate_reasons.front());
        else add(FindingClass::rejected,"sample-estimate-doubtful",assessed.doubt);
    }
    else if(facts.estimate==cr::RegistrationState::out_of_envelope)add(FindingClass::rejected,"sample-estimate-out-of-envelope");
    const bool unmeasurable=facts.gate==gate::GateState::fail && facts.gate_cause==gate::GateCause::unmeasurable;
    const bool trusted=facts.candidate_check_verified && facts.estimate==cr::RegistrationState::verified;
    if(facts.gate==gate::GateState::pass){}
    else if(facts.gate==gate::GateState::not_run)add(FindingClass::rejected,"gate-not-run",facts.gate_skipped_reason);
    else if(facts.gate==gate::GateState::fail && !unmeasurable){
        std::vector<RecalibrationFinding> beside;
        std::vector<std::string> seen;
        bool offered=MeasuredExcess(facts) && trusted && line_policy==LineNotMetPolicy::allow_with_warning;
        for(const auto& symbol:facts.gate_findings){
            if(!offered)break;
            if(std::find(seen.begin(),seen.end(),symbol)!=seen.end())continue;
            seen.push_back(symbol);
            beside.push_back(ClassifyGateFinding(symbol,policy,true));
            if(beside.back().klass!=FindingClass::unverified)offered=false;
        }
        if(offered){
            add(FindingClass::unverified,kGateLineNotMetCode);
            for(auto& finding:beside)findings.push_back(std::move(finding));
        }
        else add(FindingClass::rejected,"gate-fail");
    }
    else if(facts.gate==gate::GateState::undetermined || unmeasurable){
        std::vector<std::string> seen;
        const bool line_unconfirmed_offered=unmeasurable && trusted && line_policy==LineNotMetPolicy::allow_with_warning;
        for(const auto& symbol:facts.gate_findings){
            if(std::find(seen.begin(),seen.end(),symbol)!=seen.end())continue;
            seen.push_back(symbol);
            findings.push_back(ClassifyGateFinding(symbol,policy,line_unconfirmed_offered));
        }
        if(seen.empty())add(FindingClass::rejected,"gate-unknown");
    }
    else add(FindingClass::rejected,"gate-unknown");   // a state that is not known here is not trusted: only `pass` passes
    return findings;
}

// The verdict from the findings. A calibration without a candidate is never usable.
[[nodiscard]] inline RecalibrationVerdict DecideVerdict(const std::vector<RecalibrationFinding>& findings,UnverifiedPolicy policy,bool has_candidate){
    if(!has_candidate)return RecalibrationVerdict::unusable;
    bool unverified=false;
    for(const auto& finding:findings){
        if(finding.klass!=FindingClass::unverified)return RecalibrationVerdict::unusable;
        unverified=true;
    }
    if(!unverified)return RecalibrationVerdict::usable;
    return policy==UnverifiedPolicy::confirm_with_warning?RecalibrationVerdict::usable_unverified:RecalibrationVerdict::unusable;
}

// ---- The request and the outcome ----
// The computation, replaceable so that the rest can be tried in seconds (the tests use a fake that returns a ready proposal at once).
struct RecalibrationComputation {
    std::function<a0::m2::experimental::recalibration::Proposal(const a0::m2::experimental::recalibration::Inputs&)> propose=
        [](const a0::m2::experimental::recalibration::Inputs& in){return a0::m2::experimental::recalibration::ProposeRecalibration(in);};
    std::function<a0::m2::experimental::recalibration::Proposal(const a0::m2::experimental::recalibration::Inputs&,
        const a0::m2::experimental::content_registration::PoseParameters&,const a0::m2::experimental::recalibration::ProfileFit&,std::string)> from_pose=
        [](const a0::m2::experimental::recalibration::Inputs& in,const a0::m2::experimental::content_registration::PoseParameters& pose,
            const a0::m2::experimental::recalibration::ProfileFit& fit,std::string record){
            return a0::m2::experimental::recalibration::ProposeFromPose(in,pose,fit,std::move(record));};
    // Reads the mat grid of one photograph: the picture (stored pixel order), the camera's alias (CAM-A or CAM-B) and the camera's projection from the profile
    // in force. Empty by default: the grid measurement parts are not linked here, so a job whose caller gives no measurement stops at `mat-grid-unavailable`
    // when it was asked to measure a mat pair. A refusal of the measurement is a reading with `measured` false, not an exception.
    std::function<a0::m2::experimental::recalibration::MatGridReading(const a0::m2::render::BgrImage&,std::string_view,const a0::m2::render::CameraProjection&)> measure_grid;
    // The mat path from the two readings of the mat pair, the SHA-256 of its two photographs and the pair with the drawing (the inputs hold the latter): used instead of
    // `propose` when the request has a mat pair. The last argument is the bottom edge (micrometres) of the root revision's raster.
    std::function<a0::m2::experimental::recalibration::Proposal(const a0::m2::experimental::recalibration::Inputs&,
        const std::array<a0::m2::experimental::recalibration::MatGridReading,2>&,const std::array<std::string,2>&,std::int64_t)> propose_from_mat=
        [](const a0::m2::experimental::recalibration::Inputs& in,const std::array<a0::m2::experimental::recalibration::MatGridReading,2>& readings,
            const std::array<std::string,2>& mat_original_sha256,std::int64_t root_bottom_um){
            return a0::m2::experimental::recalibration::ProposeRecalibrationFromMat(in,readings,mat_original_sha256,root_bottom_um);};
    // Only when the cameras carried from the revision in force to the placement leave no provisional condition and the request has a mat pair: the
    // provisional condition made again from the pair with the drawing (its two pictures in slot order, the left one first). Replaceable like the others.
    std::function<a0::m2::experimental::ProvisionalFromDrawing(const a0::m2::experimental::LoadedFixedCompositeConditionV3&,std::string_view,
        const a0::m2::experimental::RigPlacement&,const a0::m2::render::BgrImage&,const a0::m2::render::BgrImage&,
        a0::m2::experimental::recalibration::RasterPlacement,a0::m2::experimental::recalibration::SeamPlacement,
        const a0::m2::experimental::FixedCompositeSha256&)> provisional_from_drawing=
        [](const a0::m2::experimental::LoadedFixedCompositeConditionV3& in_force,std::string_view profile_bytes,const a0::m2::experimental::RigPlacement& placement,
            const a0::m2::render::BgrImage& left,const a0::m2::render::BgrImage& right,a0::m2::experimental::recalibration::RasterPlacement raster,
            a0::m2::experimental::recalibration::SeamPlacement seam,const a0::m2::experimental::FixedCompositeSha256& hash){
            return a0::m2::experimental::MakeProvisionalConditionFromDrawing(in_force,profile_bytes,placement,left,right,raster,seam,hash);};
};

// The pair that is shot first, on the mat alone (no drawing laid on it), when the calibration of both cameras is asked for. The two originals of the request are
// the pair with the drawing; these two are only measured (the grid) and let go, so that one pair of originals is in memory at a time.
struct RecalibrationMatPair {
    std::filesystem::path original_a,original_b;   // JPEG files, in the stored pixel order
    std::string sha_a,sha_b;                       // SHA-256 of each: empty means "take the file's own"
    std::string pair_id,measured_at_utc;           // the identity and the time of the shot, as for the request's pair; either may be empty
};

struct RecalibrationJobRequest {
    // The two originals of the pair (JPEG files), in the stored pixel order. Their SHA-256: empty means "take the file's own".
    std::filesystem::path original_a,original_b;
    std::string sha_a,sha_b;
    // The identity of the pair (pair-..., as the capture's run) and the time of the shot (UTC, YYYY-MM-DDTHH:MM:SSZ). Empty pair_id:
    // one is made from the two hashes. measured_at_utc is required.
    std::string pair_id,measured_at_utc;
    // The pair on the mat alone. Absent: the calibration of camera B alone, from the pair above, exactly as before. Present: the grid of the mat is measured
    // first, and a camera whose grid was refused stops the job before anything else is made.
    std::optional<RecalibrationMatPair> mat_pair;
    // The placement (#463) that the pair with the drawing was taken in: which body is on the left and how each is turned. Absent: the placement of the
    // condition in force. The two originals above stay in alias order (original_a is CAM-A's); the job puts them in their slots itself.
    // The path of one pair runs only when this is the condition's placement and one that the older formats say (OnePairRecalibrationAllowed); the path
    // of the mat runs for any placement that MakeProvisionalCondition can carry the condition to, and writes a revision of that placement.
    std::optional<a0::m2::experimental::RigPlacement> rig_layout;
    // The placement that the pair on the mat alone was taken in. Absent: the same as `rig_layout`. When the two differ the job stops with
    // kPlacementChangedCode: the grid of the mat and the pair with the drawing must be read in one placement.
    std::optional<a0::m2::experimental::RigPlacement> rig_layout_at_mat;
    std::filesystem::path settings_folder;   // read only
    std::filesystem::path staging_folder;    // a new folder (in the capture's run folder); an existing one is refused
    a0::m2::experimental::recalibration::SeamPlacement seam=kRecalibrationSeamPlacement;
    a0::m2::experimental::recalibration::RasterPlacement raster=kRecalibrationRasterPlacement;
    UnverifiedPolicy unverified_policy=kRecalibrationUnverifiedPolicy;
    SuspectContentPolicy suspect_content_policy=kRecalibrationSuspectContentPolicy;
    LineNotMetPolicy line_not_met_policy=kRecalibrationLineNotMetPolicy;
    FoundWrongPolicy found_wrong_policy=kRecalibrationFoundWrongPolicy;
    a0::m2::experimental::FixedCompositeSha256 hash;
    // The caller says that the live view is stopped for the length of the job. Refused otherwise.
    bool live_view_stopped{false};
    std::stop_token stop;
    unsigned thread_count{0};                // 0: the hardware's count
    std::chrono::seconds sample_window=kRecalibrationSampleWindow;
    std::chrono::system_clock::time_point now{};   // the time of the new revision (the caller's clock)
    // Called when a stage begins, with the seconds since the job began (the screen shows the name and the seconds).
    std::function<void(RecalibrationStage,double)> on_stage;
    RecalibrationComputation computation;
};

// What the measurement of the mat pair found, kept for the record whether or not the job went on: both cameras' readings (a refused one carries what its
// measurement had filled), the SHA-256 of the two photographs, and the identity and time that the request gave the pair.
struct RecalibrationMatGrid {
    std::array<a0::m2::experimental::recalibration::MatGridReading,2> reading;   // [0] CAM-A, [1] CAM-B
    std::array<std::string,2> original_sha256;
    std::string pair_id,measured_at_utc;
};

struct RecalibrationJobOutcome {
    RecalibrationVerdict verdict{RecalibrationVerdict::unusable};
    // True when the person may confirm (usable, or usable_unverified); an unchecked calibration needs the acknowledgement.
    bool ready{};
    [[nodiscard]] bool unverified() const {return verdict==RecalibrationVerdict::usable_unverified;}
    std::vector<RecalibrationFinding> findings;
    // The screen lines are made by the core. `log_lines` is not: the core gives every log line to the sink, and a caller that wants them in
    // the outcome (the window's RunRecalibrationJob) puts them here.
    std::vector<std::string> screen_lines,log_lines;
    RecalibrationResultFacts facts;
    // What the wide search found (set when it ran), and the raster that the fine stage ran on (set when that stage was started): for the
    // report and the command line, whether or not a candidate came out.
    std::optional<a0::m2::experimental::recalibration::WideStart> wide;
    std::optional<a0::m2::render::OutputRaster> fine_fit_raster;
    // The sample, for the screen: the thumbnail of the composite and the three crops of the seam (one sheet).
    a0::m2::render::BgrImage thumbnail;
    std::optional<SeamCropsExported> seam_crops;
    // What a confirmation writes, from memory (nothing is read back from the staging folder).
    std::optional<a0::m2::experimental::recalibration::Candidate> candidate;
    std::optional<RecalibrationMatGrid> mat_grid;   // set when the pair on the mat alone was measured (both cameras)
    // The placement the job worked in (set once the condition in force was read; absent before that, and read as A on the left with no turn). A
    // candidate made for it has this placement. The confirmation compares it with the placement in force at that time.
    std::optional<a0::m2::experimental::RigPlacement> rig_layout;
    // SHA-256 of the provisional condition (rig_placement.hpp) that the calculation started from when the placement is not the condition's; empty
    // otherwise. The parent of the candidate is always the revision on disk (`parent_sha256`).
    std::string provisional_sha256;
    // True when that provisional condition was made again from the pair with the drawing, because the cameras carried from the revision in force
    // gave none (recalibration/rig_placement.hpp MakeProvisionalConditionFromDrawing).
    bool provisional_from_drawing{};
    std::string parent_sha256,pair_id;
    std::uint32_t sequence{};
    std::filesystem::path staging_folder;
    double seconds{};
};

// The lines that a screen says for an outcome (the development window and the camera program say them through this one function).
// Three findings of the job are for a caller that made a mistake, not for the person: the folder is new every time and the live view is
// stopped before the job is asked, so neither screen can make them, and if one ever came back the screen says that nothing was started
// (the verdict line and the sentence of RecalibrationNotStartedText) instead of the sentence that tells the caller what to do.
// `reasons_end` is the index after the lines that give the reasons of the verdict.
struct RecalibrationLines {std::vector<std::string> lines;std::size_t reasons_end{};};
[[nodiscard]] inline bool RecalibrationFindingIsCallerMistake(const std::string& code){
    return code=="staging-exists" || code=="live-not-stopped" || code=="staging-in-settings";
}
// `form` says how the words of a side are written (rig_layout_text.hpp). RigWordForm::plain gives the job's own lines (outcome.screen_lines),
// which go through the pipe and so never name a camera alias. RigWordForm::with_alias_when_moved is for a screen that shows the lines itself:
// at a placement whose body on a side is not today's, the lines are made again with the alias of that body after the word of the side
// ("左のカメラ（CAM-B）は 3.9°"); at today's placement, and when the outcome has no placement, the lines are the job's own, byte for byte.
[[nodiscard]] inline RecalibrationLines RecalibrationDisplayLines(const RecalibrationJobOutcome& outcome,
    rig_layout_text::RigWordForm form=rig_layout_text::RigWordForm::plain){
    RecalibrationLines result;
    for(const auto& finding:outcome.findings)
        if(RecalibrationFindingIsCallerMistake(finding.code)){
            result.lines={RecalibrationVerdictLine(RecalibrationVerdict::unusable),RecalibrationNotStartedText()};
            result.reasons_end=2;return result;
        }
    result.lines=outcome.screen_lines;
    if(form==rig_layout_text::RigWordForm::with_alias_when_moved && outcome.rig_layout && a0::m2::experimental::IsValidPlacement(*outcome.rig_layout)){
        const auto notes=rig_layout_text::SideAliasNotes(*outcome.rig_layout);
        if(!notes[0].empty() || !notes[1].empty()){
            RecalibrationResultFacts facts=outcome.facts;
            facts.side_notes=notes;
            result.lines=RecalibrationScreenLines(outcome.verdict,outcome.findings,facts);
        }
    }
    result.reasons_end=std::min(result.lines.size(),1+outcome.findings.size());
    return result;
}

// ---- What the job needs from the place that keeps its record ----
// The two originals of the sample, under the names that the review writer takes.
struct RecalibrationSampleOriginals {
    std::filesystem::path camera_a,camera_b;
};
// The names of the record files of a job, written by name through the sink.
inline constexpr std::string_view kRecalibrationReportName="recalibration-report.json";
inline constexpr std::string_view kRecalibrationEstimateRecordName="estimate-record.json";
inline constexpr std::string_view kRecalibrationCandidateProfileName="candidate-profile.json";
inline constexpr std::string_view kRecalibrationCandidateRevisionName="candidate-revision.json";
inline constexpr std::string_view kRecalibrationSeamCropsName="seam-crops.png";

// The job gives everything that it keeps to a sink. A sink throws std::exception on a failure; the job turns it into the finding `job-failed`
// (or, for the sample, `sample-failed`) and ends with an outcome. No function of the interface takes a path to write to: a record is a name
// and bytes, and where it goes is the sink's own.
class RecalibrationRecordSink {
public:
    RecalibrationRecordSink()=default;
    RecalibrationRecordSink(const RecalibrationRecordSink&)=delete;
    RecalibrationRecordSink& operator=(const RecalibrationRecordSink&)=delete;
    virtual ~RecalibrationRecordSink()=default;
    // Makes the folder of this job's record, which was not there. Returns false when it is there already (a folder that appeared since the
    // job looked is not the job's: it is refused and nothing is written into it).
    virtual bool CreateStaging()=0;
    // Keeps one record of the job. `name` is one of the names above (a plain file name, no folder part) and `bytes` its content. A record that
    // is there is never replaced.
    virtual void WriteRecord(std::string_view name,const std::vector<std::uint8_t>& bytes)=0;
    // The sample composite takes two originals named original.jpg, in folders named after the two cameras. This is asked only when the originals
    // of the job are not named so. The sink gives the same two files under those names, or refuses (std::nullopt): the job then makes no sample
    // and ends as `sample-failed`, which is never usable.
    virtual std::optional<RecalibrationSampleOriginals> SampleOriginals(const std::filesystem::path& original_a,const std::filesystem::path& original_b)=0;
    // The folder that the sample composite is written into, by the review writer's own guarded code, and that the seam crops are read from.
    virtual std::filesystem::path SampleReviewFolder()=0;
    // One line of the job's log, in the order that the job makes them.
    virtual void Log(std::string line)=0;
};

// ---- Small file helpers ----
namespace recalibration_job_detail {
namespace fs=std::filesystem;
namespace m2e=a0::m2::experimental;
namespace rc=a0::m2::experimental::recalibration;
namespace cr=a0::m2::experimental::content_registration;
namespace render=a0::m2::render;

inline constexpr std::uintmax_t kMaximumOriginalBytes=256ull*1024*1024;

inline std::optional<std::vector<std::uint8_t>> ReadPlainFile(const fs::path& path,std::uintmax_t limit){
    std::error_code ec;
    const auto status=fs::symlink_status(path,ec);
    if(ec || status.type()!=fs::file_type::regular)return std::nullopt;
    const auto size=fs::file_size(path,ec);
    if(ec || size>limit)return std::nullopt;
    std::ifstream in(path,std::ios::binary);
    if(!in)return std::nullopt;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    if(static_cast<std::size_t>(in.gcount())!=bytes.size())return std::nullopt;
    return bytes;
}
inline std::string Sha(const m2e::FixedCompositeSha256& hash,const std::vector<std::uint8_t>& bytes){
    return hash(std::vector<unsigned char>(bytes.begin(),bytes.end()));
}
inline std::string Sha(const m2e::FixedCompositeSha256& hash,const std::string& text){
    return hash(std::vector<unsigned char>(text.begin(),text.end()));
}
inline std::vector<std::uint8_t> Bytes(const std::string& text){return std::vector<std::uint8_t>(text.begin(),text.end());}

// The JPEG as BGR in the stored pixel order (the registered composite works on that order; nothing is rotated). One frame, a JPEG
// container, no more than render::kMaximumDecodedPixels. Returns an empty image on any failure.
inline render::BgrImage DecodeJpegBytes(const std::vector<std::uint8_t>& bytes){
    using Microsoft::WRL::ComPtr;
    seam_crops_detail::Apartment apartment;
    ComPtr<IWICImagingFactory> factory;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))))return {};
    ComPtr<IWICStream> stream;
    if(FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()),static_cast<DWORD>(bytes.size()))))return {};
    ComPtr<IWICBitmapDecoder> decoder;
    if(FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder)))return {};
    GUID container{};
    if(FAILED(decoder->GetContainerFormat(&container)) || !IsEqualGUID(container,GUID_ContainerFormatJpeg))return {};
    UINT frames=0;
    if(FAILED(decoder->GetFrameCount(&frames)) || frames!=1)return {};
    ComPtr<IWICBitmapFrameDecode> frame;
    if(FAILED(decoder->GetFrame(0,&frame)))return {};
    UINT width=0,height=0;
    if(FAILED(frame->GetSize(&width,&height)) || !width || !height)return {};
    if(width>render::kMaximumImageDimension || height>render::kMaximumImageDimension || static_cast<std::uint64_t>(width)*height>render::kMaximumDecodedPixels)return {};
    ComPtr<IWICFormatConverter> converter;
    if(FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(),GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,nullptr,0.0,WICBitmapPaletteTypeCustom)))return {};
    render::BgrImage image{width,height,std::vector<std::uint8_t>(static_cast<std::size_t>(width)*height*3)};
    if(FAILED(converter->CopyPixels(nullptr,width*3u,static_cast<UINT>(image.bgr.size()),image.bgr.data())))return {};
    return image;
}

// ---- A small JSON writer for the report (values are ASCII codes and numbers: no sentence and no path goes in) ----
inline std::string Esc(std::string_view text){
    std::string out="\"";
    for(const char c:text){
        if(c=='"' || c=='\\'){out+='\\';out+=c;}
        else if(static_cast<unsigned char>(c)<0x20 || static_cast<unsigned char>(c)>0x7e)out+='?';
        else out+=c;
    }
    return out+"\"";
}
// Fixed notation with up to 6 decimals (no exponent: the JSON reader of the tests takes plain numbers only), zeros trimmed.
inline std::string Num(double value){
    if(!std::isfinite(value))return "null";
    char buffer[400];
    const auto r=std::to_chars(buffer,buffer+sizeof buffer,value,std::chars_format::fixed,6);
    if(r.ec!=std::errc{})return "null";
    std::string text(buffer,r.ptr);
    if(text.find('.')!=std::string::npos){
        while(!text.empty() && text.back()=='0')text.pop_back();
        if(!text.empty() && text.back()=='.')text.pop_back();
    }
    return text=="-0" || text.empty()?"0":text;
}
inline std::string Num(const std::optional<double>& value){return value?Num(*value):"null";}
// The shortest fixed notation that reads back as the same double (no exponent), for a value that a later check compares to the bit.
inline std::string ExactNum(double value){
    if(!std::isfinite(value))return "null";
    char buffer[400];
    const auto r=std::to_chars(buffer,buffer+sizeof buffer,value,std::chars_format::fixed);
    if(r.ec!=std::errc{})return "null";
    std::string text(buffer,r.ptr);
    return text=="-0"?"0":text;
}
inline std::string Bool(bool value){return value?"true":"false";}

// The outer iterations of the check's estimate: the count that the estimate carried, or null (the log: "-") when it was not passed on (the
// default of EvidenceCounts). The default is not shown as a number.
inline bool OuterIterationsCarried(const rc::Verification& v){return v.evidence.outer_iterations!=cr::EvidenceCounts{}.outer_iterations;}
inline std::string OuterIterationsJson(const rc::Verification& v){return OuterIterationsCarried(v)?std::to_string(v.evidence.outer_iterations):std::string("null");}
// The block counts that the classification of an estimate reads, for the log: the anchors, the unique blocks, the blocks that agree with the fit,
// the anchors among those, and the anchors that pointed to another place than the vote's winner. The rival count shows a dash when the estimate
// did not carry it (the default of EvidenceCounts, as for the outer iterations above).
inline std::string EvidenceCountsLogText(const cr::EvidenceCounts& e){
    return "anchor_blocks="+std::to_string(e.anchor_blocks)+" unique_blocks="+std::to_string(e.unique_blocks)+
        " consistent_blocks="+std::to_string(e.consistent_blocks)+" consistent_anchor_blocks="+std::to_string(e.consistent_anchor_blocks)+
        " rival_anchor_support="+(e.rival_anchor_support!=cr::EvidenceCounts{}.rival_anchor_support?std::to_string(e.rival_anchor_support):std::string("-"));
}
// The change of the pose's displacement in each outer iteration, the numbers with `separator` between them.
inline std::string ChangeHistoryText(const rc::Verification& v,const char* separator){
    std::string text;
    for(std::size_t i=0;i<v.change_history_px.size();++i)text+=(i?std::string(separator):std::string{})+Num(v.change_history_px[i]);
    return text;
}

struct ReportInput {
    const RecalibrationJobOutcome* outcome{};
    std::string policy;
    std::string estimate_state;
    std::vector<std::string> estimate_reasons;
    const rc::Verification* verification{};
    std::string original_a_sha,original_b_sha;
    std::optional<std::string> level;
    // Whether the sample's capture applied a registration beyond the condition's ranges (the level's `beyond_envelope_applied`); empty when the sample was not composed.
    std::optional<bool> sample_beyond_envelope_applied;
    const RecalibrationMatGrid* mat_grid{};   // set when the pair on the mat alone was measured: the report then has a `matGrid` object, and has none otherwise
    const rc::MatReport* mat_report{};        // set when the mat path ran: the report then has a `matPath` object, and has none otherwise
    const rc::Display* display{};             // with it, the lines that the screen shows
};
// The placement the outcome was worked in: its own when the job got as far as reading the condition, A on the left with no turn otherwise.
inline m2e::RigPlacement PlacementOfOutcome(const RecalibrationJobOutcome& outcome){return outcome.rig_layout.value_or(m2e::RigPlacement{});}
inline const char* MatLineShownCode(rc::MatLineShown shown){
    switch(shown){
    case rc::MatLineShown::not_looked: return "not-looked";
    case rc::MatLineShown::unmeasurable: return "unmeasurable";
    case rc::MatLineShown::inside: return "inside";
    case rc::MatLineShown::boundary: return "boundary";
    case rc::MatLineShown::exceeded: return "exceeded";
    }
    return "not-looked";
}
// What the mat path did after the grid: the numbering it took, the frame, the tilt of each camera, the paper's shift, the bottom cut, the right edge and the state of every
// line. The numbers of a step that was not reached are 0 and its state is "not-looked".
// The stage's cameras and lines are in slots (the reference first); each is written under the alias of the body in that slot, in alias order (for A on the
// left that is the order of the slots).
inline std::string MatPathJson(const rc::MatReport& m,const rc::Display* display,const m2e::RigPlacement& placement=m2e::RigPlacement{}){
    std::ostringstream s;
    const auto slot_of_alias=[&](std::size_t alias_index){return m2e::SlotOf(m2e::SideOf(placement,m2e::RigBodyAtRegisteredIndex(alias_index)));};
    const auto& st=m.stage;
    const auto& choice=st.numbering.candidates[0];
    s<<"{\"numbering\":{\"decided\":"<<Bool(st.numbering.decided)<<",\"turns\":"<<choice.choice.turns<<",\"shiftX\":"<<choice.choice.shift_x<<",\"shiftY\":"<<choice.choice.shift_y
     <<",\"spreadCells\":"<<Num(choice.spread_cells)<<",\"currentTurnDecided\":"<<Bool(st.numbering.current_turn_decided)<<"}"
     <<",\"frame\":{\"cellMm\":"<<Num(st.frame.cell_mm)<<",\"angleDeg\":"<<Num(st.frame.angle_deg)<<",\"cameraBMoveFromCurrentMm\":"<<Num(st.frame.residual_max_mm[1])<<"},\"cameras\":{";
    for(std::size_t a=0;a<2;++a){
        const std::size_t c=slot_of_alias(a);
        const bool filled=st.reading_filled[c];
        s<<(a?",":"")<<Esc(m2e::RigBodyAlias(m2e::RigBodyAtRegisteredIndex(a)))<<":{\"filled\":"<<Bool(filled)<<",\"tiltDeg\":"<<Num(st.camera[c].tilt_deg)<<",\"remainderDeg\":"<<Num(st.camera[c].remainder_deg)
         <<",\"cornerMoveMaxMm\":"<<Num(st.camera[c].corners.max_mm)<<"}";
    }
    s<<"},\"paperShift\":";
    if(m.paper_shift){
        const auto& p=*m.paper_shift;
        s<<"{\"state\":"<<Esc(p.state==rc::PaperShiftState::measured?"measured":p.state==rc::PaperShiftState::not_measured?"not-measured":"doubtful")
         <<",\"txMm\":"<<Num(p.pose.tx_mm)<<",\"tyMm\":"<<Num(p.pose.ty_mm)<<",\"rzDeg\":"<<Num(p.pose.rz_deg)<<",\"reason\":"<<Esc(p.reason)
         <<",\"leftOut\":"<<(m.paper_shift_left_out?Esc(std::string(rc::mat::RefusalCode(*m.paper_shift_left_out))):std::string("null"))
         <<",\"numberingMovedCells\":"<<(m.numbering_moved_cells?"["+std::to_string((*m.numbering_moved_cells)[0])+","+std::to_string((*m.numbering_moved_cells)[1])+"]":std::string("null"))<<"}";
    }else s<<"null";
    s<<",\"range\":{\"looked\":"<<Bool(m.range_looked)<<",\"rowsGivenUpTop\":"<<m.given_up_top<<",\"rowsGivenUpBottom\":"<<m.given_up_bottom<<"}"
     <<",\"bottomCut\":{\"looked\":"<<Bool(m.bottom_cut_looked)<<",\"mm\":"<<Num(m.bottom_cut_mm)<<",\"rootBottomUm\":"<<m.root_bottom_um<<"}"
     <<",\"rightEdge\":{\"looked\":"<<Bool(m.right_edge_looked)<<",\"measured\":"<<Bool(m.right_edge.measured)<<",\"valueMm\":"<<Num(m.right_edge.value_mm)
     <<",\"errorMm\":"<<Num(m.right_edge.error_mm)<<",\"rows\":"<<m.right_edge.rows<<"}";
    if(display){
        const auto& l=display->mat_lines;
        s<<",\"lines\":{\"tilt\":["<<Esc(MatLineShownCode(l.tilt_state[slot_of_alias(0)]))<<","<<Esc(MatLineShownCode(l.tilt_state[slot_of_alias(1)]))<<"],\"bottomCut\":"<<Esc(MatLineShownCode(l.bottom_cut_state))
         <<",\"rightEdge\":"<<Esc(MatLineShownCode(l.right_edge_state))<<"}";
    }
    s<<",\"findings\":[";
    for(std::size_t i=0;i<m.findings.size();++i){
        // The finding's camera is a slot of the stage (-1: none); it is written as the registered index of the body in that slot.
        const int camera=m.findings[i].camera<0?m.findings[i].camera:static_cast<int>(m2e::RegisteredIndexAt(placement,m2e::SideOfSlot(static_cast<std::size_t>(m.findings[i].camera))));
        s<<(i?",":"")<<"{\"code\":"<<Esc(rc::mat::RefusalCode(m.findings[i].refusal))<<",\"camera\":"<<camera<<"}";
    }
    s<<"]}";
    return s.str();
}
// The measurement of the mat pair, for the report: one object per camera, keyed by alias, with the numbers the grid measurement gave (null for what it did not
// reach). The matrix is written only for a reading that was measured.
inline std::string MatGridJson(const RecalibrationMatGrid& grid){
    std::ostringstream s;
    s<<"{\"pairId\":"<<Esc(grid.pair_id)<<",\"measuredAtUtc\":"<<Esc(grid.measured_at_utc)
     <<",\"originalSha256\":{"<<Esc(m2e::kRigCameraA)<<":"<<Esc(grid.original_sha256[0])<<","<<Esc(m2e::kRigCameraB)<<":"<<Esc(grid.original_sha256[1])<<"},\"cameras\":{";
    // The grid is kept in alias order ([0] CAM-A, [1] CAM-B) whatever the placement: each reading is written under its own body's alias.
    for(std::size_t c=0;c<2;++c){
        const auto& r=grid.reading[c];
        s<<(c?",":"")<<Esc(m2e::RigBodyAlias(m2e::RigBodyAtRegisteredIndex(c)))<<":{\"measured\":"<<Bool(r.measured)<<",\"refusal\":"<<Esc(r.refusal)
         <<",\"tiltDeg\":"<<Num(r.tilt_deg)<<",\"tiltDegByMethod\":["<<Num(r.tilt_deg_by_method[0])<<","<<Num(r.tilt_deg_by_method[1])<<","<<Num(r.tilt_deg_by_method[2])
         <<"],\"methodSpreadDeg\":"<<Num(r.method_spread_deg)<<",\"fitRmsPx\":"<<Num(r.fit.rms_px)<<",\"fitMaxPx\":"<<Num(r.fit.max_px)<<",\"fitPoints\":"<<r.fit.points
         <<",\"visibleFraction\":"<<Num(r.visible_fraction)<<",\"lines\":["<<r.lines[0]<<","<<r.lines[1]<<"],\"settleStepPx\":"<<Num(r.settle_step_px)
         <<",\"nodes\":"<<r.nodes.size()<<",\"latticeToPlane\":";
        if(r.measured){
            s<<"[";
            for(std::size_t i=0;i<r.lattice_to_plane.size();++i)s<<(i?",":"")<<ExactNum(r.lattice_to_plane[i]);
            s<<"]";
        }else s<<"null";
        s<<"}";
    }
    s<<"}}";
    return s.str();
}
inline std::string ReportJson(const ReportInput& in){
    const auto& o=*in.outcome;
    const auto& d=o.facts.display;
    // The roles are the aliases of the bodies on the left and on the right; everything of a camera is written under its own alias.
    const auto placement=PlacementOfOutcome(o);
    // The edge shares of the display are the reference's and the target's (slots); they are written under the alias of the body in each slot.
    const auto edge_shares=m2e::AliasValuesOfSlots(placement,std::array<double,2>{d.edge_share_a,d.edge_share_b});
    std::ostringstream s;
    s<<"{\"schema\":\"a0.pair-recalibration-report.v1\",\"pairId\":"<<Esc(o.pair_id)<<",\"referenceCamera\":"<<Esc(m2e::AliasAt(placement,m2e::RigSide::left))
     <<",\"targetCamera\":"<<Esc(m2e::AliasAt(placement,m2e::RigSide::right))<<",\"verdict\":"<<Esc(RecalibrationVerdictCode(o.verdict))
     <<",\"unverified\":"<<Bool(o.unverified())<<",\"unverifiedPolicy\":"<<Esc(in.policy)<<",\"findings\":[";
    for(std::size_t i=0;i<o.findings.size();++i){
        const auto& f=o.findings[i];
        s<<(i?",":"")<<"{\"class\":"<<Esc(FindingClassCode(f.klass))<<",\"code\":"<<Esc(f.code)<<",\"reason\":"<<Esc(f.reason)<<"}";
    }
    s<<"],\"originalSha256\":{"<<Esc(m2e::kRigCameraA)<<":"<<Esc(in.original_a_sha)<<","<<Esc(m2e::kRigCameraB)<<":"<<Esc(in.original_b_sha)<<"}"
     <<",\"parent\":{\"revisionSha256\":"<<Esc(o.parent_sha256)<<"}";
    // Only a placement that the older records cannot say, or a start from a provisional condition, adds a member: today's report keeps its bytes.
    if(!m2e::IsMountOrientationPlacement(placement) || !o.provisional_sha256.empty())
        s<<",\"rigLayout\":"<<m2e::RigPlacementJson(placement)<<",\"provisionalConditionSha256\":"<<(o.provisional_sha256.empty()?std::string("null"):Esc(o.provisional_sha256));
    // Only a start from a provisional condition made again from the drawing's photographs adds this member.
    if(o.provisional_from_drawing)s<<",\"provisionalFromDrawing\":true";
    if(o.candidate){
        const auto& c=*o.candidate;
        s<<",\"candidate\":{\"sequence\":"<<c.condition.revision.sequence<<",\"revisionSha256\":"<<Esc(c.sha256)<<",\"profileFileSha256\":"<<Esc(c.condition.source.profile_file_sha256)
         <<",\"estimateRecordSha256\":"<<Esc(c.condition.revision.change.report_sha256.value_or(std::string{}))
         <<",\"seamColumn\":"<<c.condition.seam.column<<",\"widthPixels\":"<<c.condition.raster.width_pixels<<",\"heightPixels\":"<<c.condition.raster.height_pixels<<"}";
    }
    // The wide search and the raster of the fine stage: null when that stage did not run. The pose and the residuals of the wide search are
    // null when it found no pose; the pose is the target camera's against the reference camera.
    s<<",\"wideSearch\":";
    if(o.wide){
        const auto& w=*o.wide;
        s<<"{\"determined\":"<<Bool(w.determined)<<",\"reason\":"<<Esc(w.reason)<<",\"tilesAgreed\":"<<w.tiles_agreed<<",\"correspondences\":"<<w.correspondences;
        if(w.determined)
            s<<",\"txMm\":"<<Num(w.pose.tx_mm)<<",\"tyMm\":"<<Num(w.pose.ty_mm)<<",\"rzDeg\":"<<Num(w.pose.rz_deg)
             <<",\"residualRmsMm\":"<<Num(w.residual_rms_mm)<<",\"residualMaxMm\":"<<Num(w.residual_max_mm)<<"}";
        else s<<",\"txMm\":null,\"tyMm\":null,\"rzDeg\":null,\"residualRmsMm\":null,\"residualMaxMm\":null}";
    }else s<<"null";
    s<<",\"fineFitRaster\":";
    if(o.fine_fit_raster){
        const auto& r=*o.fine_fit_raster;
        s<<"{\"widthPx\":"<<r.width_pixels<<",\"heightPx\":"<<r.height_pixels<<",\"topMm\":"<<Num(static_cast<double>(r.region_um.top)/1000.0)
         <<",\"bottomMm\":"<<Num(static_cast<double>(r.region_um.bottom)/1000.0)<<",\"rightMm\":"<<Num(static_cast<double>(r.region_um.right)/1000.0)<<"}";
    }else s<<"null";
    s<<",\"estimate\":{\"state\":"<<Esc(in.estimate_state)<<",\"reasons\":[";
    for(std::size_t i=0;i<in.estimate_reasons.size();++i)s<<(i?",":"")<<Esc(in.estimate_reasons[i]);
    s<<"]}";
    if(in.verification){
        const auto& v=*in.verification;
        s<<",\"verification\":{\"performed\":"<<Bool(v.performed)<<",\"state\":"<<Esc(cr::RegistrationStateCode(v.state))<<",\"inliers\":"<<v.inliers<<",\"points\":"<<v.points<<",\"seamDisplacementPx\":"<<Num(v.seam_displacement_px)
         <<",\"limitPx\":"<<Num(v.limit_px)<<",\"passed\":"<<Bool(v.passed)<<",\"diagnostics\":{\"outerIterations\":"<<OuterIterationsJson(v)
         <<",\"converged\":"<<Bool(v.converged)<<",\"lastChangePx\":"<<Num(v.last_change_px)<<",\"changeHistoryPx\":"<<"["<<ChangeHistoryText(v,",")<<"]"
         <<",\"secondStart\":"<<Esc(cr::SecondStartCode(v.second_start))<<",\"secondStartDifferencePx\":"<<Num(v.second_start_difference_px)
         <<",\"fitWindow\":{\"grown\":"<<Bool(v.fit_window.grown)<<",\"leftPx\":"<<Num(v.fit_window.left_px)<<",\"rightPx\":"<<Num(v.fit_window.right_px)
         <<",\"leftAvailablePx\":"<<Num(v.fit_window.left_available_px)<<",\"rightAvailablePx\":"<<Num(v.fit_window.right_available_px)
         <<",\"leftCut\":"<<Bool(v.fit_window.left_cut)<<",\"rightCut\":"<<Bool(v.fit_window.right_cut)
         <<",\"corePoints\":"<<v.fit_window.core_points<<",\"refusedPoints\":"<<v.fit_window.refused_points<<"}}}";
    }
    const auto& g=o.facts.gate;
    s<<",\"sample\":{\"gateKnown\":"<<Bool(g.known);
    if(g.known)
        s<<",\"gateState\":"<<Esc(m2e::registration_gate::GateStateCode(g.state))<<",\"gateCause\":"<<Esc(m2e::registration_gate::GateCauseCode(g.cause))
         <<",\"gateMaximumPx\":"<<Num(g.maximum_px)<<",\"gateLimitPx\":"<<Num(g.limit_px)<<",\"measuredRowShare\":"<<Num(g.measured_share);
    if(in.level)s<<",\"level\":"<<Esc(*in.level);
    s<<",\"beyondEnvelopeApplied\":"<<(in.sample_beyond_envelope_applied?Bool(*in.sample_beyond_envelope_applied):std::string("null"));
    s<<"}";
    s<<",\"display\":{\"hasMotion\":"<<Bool(d.has_motion)<<",\"motionRightMm\":"<<Num(d.motion.camera_motion_mm.x)<<",\"motionDownMm\":"<<Num(d.motion.camera_motion_mm.y)
     <<",\"rotationClockwiseDeg\":"<<Num(d.motion.rotation_clockwise_deg)<<",\"tiltDeg\":"<<Num(d.pose.tilt_deg)<<",\"heightPercent\":"<<Num(d.pose.height_percent)
     <<",\"hasStartMotion\":"<<Bool(d.has_start_motion)
     <<",\"startMotionRightMm\":"<<(d.has_start_motion?Num(d.start_motion.camera_motion_mm.x):std::string("null"))
     <<",\"startMotionDownMm\":"<<(d.has_start_motion?Num(d.start_motion.camera_motion_mm.y):std::string("null"))
     <<",\"startRotationClockwiseDeg\":"<<(d.has_start_motion?Num(d.start_motion.rotation_clockwise_deg):std::string("null"))
     <<",\"hasOverlap\":"<<Bool(d.has_overlap)<<",\"narrowestOverlapMm\":"<<Num(d.narrowest_overlap_mm)
     <<",\"hasNew\":"<<Bool(d.has_new)<<",\"seamXPreviousMm\":"<<Num(d.seam_x_previous_mm)<<",\"seamXNewMm\":"<<(d.has_new?Num(d.seam_x_new_mm):std::string("null"))
     <<",\"widthPreviousPx\":"<<d.width_previous_px<<",\"widthNewPx\":"<<(d.has_new?std::to_string(d.width_new_px):std::string("null"))
     <<",\"heightPreviousPx\":"<<d.height_previous_px<<",\"heightNewPx\":"<<(d.has_new?std::to_string(d.height_new_px):std::string("null"))
     <<",\"rightPreviousMm\":"<<Num(d.right_previous_mm)<<",\"rightNewMm\":"<<(d.has_new?Num(d.right_new_mm):std::string("null"))
     <<",\"topPreviousMm\":"<<Num(d.top_previous_mm)<<",\"bottomPreviousMm\":"<<Num(d.bottom_previous_mm)
     <<",\"topNewMm\":"<<(d.has_new?Num(d.top_new_mm):std::string("null"))<<",\"bottomNewMm\":"<<(d.has_new?Num(d.bottom_new_mm):std::string("null"))
     <<",\"hasEdgeDistance\":"<<Bool(d.has_edge_distance)<<",\"edgeShare\":{"<<Esc(m2e::kRigCameraA)<<":"<<Num(edge_shares[0].value)<<","<<Esc(m2e::kRigCameraB)<<":"<<Num(edge_shares[1].value)<<"}";
    // The rows that the target camera does not see (band-uncovered), named by the role: it is a value of the target camera only.
    s<<",\"targetCoverShortfall\":";
    if(d.target_cover_shortfall.present){
        const auto& f=d.target_cover_shortfall;
        s<<"{\"pose\":"<<Esc(f.at_estimate?"estimate":"start")<<",\"rowsTop\":"<<f.rows_top<<",\"rowsBottom\":"<<f.rows_bottom
         <<",\"topMm\":"<<Num(f.top_mm)<<",\"bottomMm\":"<<Num(f.bottom_mm)<<"}";
    }else s<<"null";
    s<<"}";
    if(in.mat_grid)s<<",\"matGrid\":"<<MatGridJson(*in.mat_grid);
    if(in.mat_report)s<<",\"matPath\":"<<MatPathJson(*in.mat_report,in.display,placement);
    s<<"}";
    return s.str();
}

// True when `path` is `folder` or lies below it, compared on the real places (".." and links resolved as far as the paths exist) and by
// whole path elements, so a sibling whose name starts the same way does not count.
inline bool IsInsideFolder(const fs::path& path,const fs::path& folder){
    std::error_code ec;
    auto inner=fs::weakly_canonical(path,ec);
    if(ec)inner=fs::absolute(path,ec).lexically_normal();
    auto outer=fs::weakly_canonical(folder,ec);
    if(ec)outer=fs::absolute(folder,ec).lexically_normal();
    if(inner.empty() || outer.empty())return false;
    const auto relative=inner.lexically_relative(outer);
    return !relative.empty() && *relative.begin()!=fs::path("..");
}

// The relative place that the review writer takes for an original: a folder named after the camera's alias (ASCII, from the roles), then
// original.jpg.
inline fs::path CanonicalOriginalRelative(std::string_view alias){
    return fs::path(std::wstring(alias.begin(),alias.end()))/L"original.jpg";
}
inline bool IsCanonicalOriginal(const fs::path& file,std::string_view alias){
    return file.filename()==L"original.jpg" && file.parent_path().filename()==std::wstring(alias.begin(),alias.end());
}
}

[[nodiscard]] inline std::string_view UnverifiedPolicyCode(UnverifiedPolicy policy){
    return policy==UnverifiedPolicy::confirm_with_warning?"confirm-with-warning":"refuse-to-confirm";
}
[[nodiscard]] inline std::string_view SuspectContentPolicyCode(SuspectContentPolicy policy){
    return policy==SuspectContentPolicy::allow_with_warning?"allow-with-warning":"reject";
}
[[nodiscard]] inline std::string_view LineNotMetPolicyCode(LineNotMetPolicy policy){
    return policy==LineNotMetPolicy::allow_with_warning?"allow-with-warning":"reject";
}

// ---- The job ----
// Never writes into the settings folder, and makes no file itself: what it keeps goes to `sink`. `request.staging_folder` names the record's
// place for the checks that come before anything is made (it is not the settings folder or inside it, and nothing is there); the sink decides
// what a record is. Programming errors (no hash provider, an empty path, a time that is not a UTC time) throw std::invalid_argument;
// everything else, including every failure inside the computation, the sample (also memory) and the sink, ends as an outcome whose verdict
// is `unusable` and whose findings say why, and nothing is changed anywhere but what the sink keeps.
[[nodiscard]] inline RecalibrationJobOutcome RunRecalibrationJobCore(const RecalibrationJobRequest& request,RecalibrationRecordSink& sink){
    using namespace recalibration_job_detail;
    using Clock=std::chrono::steady_clock;
    RecalibrationJobOutcome out;
    out.pair_id=request.pair_id;out.staging_folder=request.staging_folder;
    if(!request.hash)throw std::invalid_argument("no SHA-256 provider");
    if(request.original_a.empty() || request.original_b.empty() || request.settings_folder.empty() || request.staging_folder.empty())
        throw std::invalid_argument("the originals, the settings folder and the staging folder are required");
    if(!m2e::fixed_composite_detail::IsUtcTimestamp(request.measured_at_utc))throw std::invalid_argument("the time of the shot is not a UTC time");
    for(const auto* layout:{&request.rig_layout,&request.rig_layout_at_mat})
        if(*layout && !m2e::IsValidPlacement(**layout))throw std::invalid_argument("the placement names one camera on both sides");
    if(request.mat_pair){
        const auto& mat_pair=*request.mat_pair;
        if(mat_pair.original_a.empty() || mat_pair.original_b.empty())throw std::invalid_argument("the originals of the mat pair are required");
        if(!mat_pair.measured_at_utc.empty() && !m2e::fixed_composite_detail::IsUtcTimestamp(mat_pair.measured_at_utc))
            throw std::invalid_argument("the time of the mat pair's shot is not a UTC time");
        if(!mat_pair.pair_id.empty() && !m2e::fixed_composite_detail::IsPairId(mat_pair.pair_id))throw std::invalid_argument("the identity of the mat pair is not a pair identity");
    }
    const auto log_line=[&](std::string line){sink.Log(std::move(line));};
    const auto began=Clock::now();
    const auto seconds=[&]{return std::chrono::duration<double>(Clock::now()-began).count();};
    const auto stage=[&](RecalibrationStage s){
        const double at=seconds();
        if(request.on_stage)request.on_stage(s,at);
        log_line("recalibration_stage name="+std::string(RecalibrationStageCode(s))+" at_s="+Num(at));
    };
    const auto find=[&](FindingClass klass,const char* code,std::string reason={}){out.findings.push_back({klass,code,std::move(reason)});};
    out.facts.mat_path=request.mat_pair.has_value();   // the sentences on the screen say whether the run took the path of the mat
    // A stop asked for is honoured at every step that follows a long one: whatever was found so far is dropped and the outcome says "stopped".
    const auto stop_asked=[&]{
        if(!request.stop.stop_requested())return false;
        out.findings.clear();out.candidate.reset();out.facts=RecalibrationResultFacts{};out.thumbnail=render::BgrImage{};out.seam_crops.reset();
        out.wide.reset();out.fine_fit_raster.reset();out.mat_grid.reset();
        find(FindingClass::no_candidate,"stopped");
        return true;
    };

    bool staging_made=false;
    ReportInput report;
    report.outcome=&out;report.policy=std::string(UnverifiedPolicyCode(request.unverified_policy));
    report.estimate_state=std::string(cr::RegistrationStateCode(cr::RegistrationState::undetermined));
    rc::Verification verification;
    std::optional<rc::MatReport> record_mat_report;   // what the mat path did, for the report (a copy: the proposal does not outlive the try block)
    std::array<std::string,2> shas{request.sha_a,request.sha_b};

    const auto finish=[&]()->RecalibrationJobOutcome{
        // A candidate that was made is offered with what was found (FoundWrongPolicy): the findings of that kind count as warnings.
        if(request.found_wrong_policy==FoundWrongPolicy::offer_with_warning && out.candidate){
            std::string offered;
            for(auto& finding:out.findings)
                if(finding.klass==FindingClass::rejected && OfferedWhenFoundWrong(finding.code)){
                    finding.klass=FindingClass::unverified;
                    offered+=(offered.empty()?"":",")+finding.code;
                }
            if(!offered.empty())log_line("recalibration_offered_with_warning codes="+offered);
        }
        out.verdict=DecideVerdict(out.findings,request.unverified_policy,out.candidate.has_value());
        out.ready=out.verdict!=RecalibrationVerdict::unusable;
        out.seconds=seconds();
        out.screen_lines=RecalibrationScreenLines(out.verdict,out.findings,out.facts);
        log_line("recalibration_verdict verdict="+std::string(RecalibrationVerdictCode(out.verdict))+" unverified="+(out.unverified()?"1":"0")+
            " policy="+report.policy+" candidate="+(out.candidate?"1":"0")+" total_s="+Num(out.seconds)+" camera_operations=0 settings_written=0"+
            " suspect_content_policy="+std::string(SuspectContentPolicyCode(request.suspect_content_policy))+
            " line_not_met_policy="+std::string(LineNotMetPolicyCode(request.line_not_met_policy)));
        // The raster that the candidate has, when it is not the one in force: width, height and the top and bottom edges, before and after.
        if(const auto& d=out.facts.display;d.has_new && (d.width_new_px!=d.width_previous_px || d.height_new_px!=d.height_previous_px ||
            d.top_new_mm!=d.top_previous_mm || d.bottom_new_mm!=d.bottom_previous_mm))
            log_line("recalibration_raster width_px="+std::to_string(d.width_previous_px)+"->"+std::to_string(d.width_new_px)+
                " height_px="+std::to_string(d.height_previous_px)+"->"+std::to_string(d.height_new_px)+
                " top_mm="+Num(d.top_previous_mm)+"->"+Num(d.top_new_mm)+" bottom_mm="+Num(d.bottom_previous_mm)+"->"+Num(d.bottom_new_mm));
        if(verification.performed)
            log_line("recalibration_verification state="+std::string(cr::RegistrationStateCode(verification.state))+" passed="+(verification.passed?"1":"0")+
                " seam_displacement_px="+Num(verification.seam_displacement_px)+" limit_px="+Num(verification.limit_px)+
                " outer_iterations="+(OuterIterationsCarried(verification)?std::to_string(verification.evidence.outer_iterations):std::string("-"))+
                " converged="+(verification.converged?"1":"0")+" last_change_px="+Num(verification.last_change_px)+" change_history_px="+ChangeHistoryText(verification,";")+
                " second_start="+std::string(cr::SecondStartCode(verification.second_start))+" second_start_difference_px="+Num(verification.second_start_difference_px)+
                " fit_window_grown="+(verification.fit_window.grown?"1":"0")+" "+EvidenceCountsLogText(verification.evidence));
        for(const auto& f:out.findings)
            log_line("recalibration_finding class="+std::string(FindingClassCode(f.klass))+" code="+f.code+(f.reason.empty()?std::string{}:" reason="+f.reason));
        if(staging_made){
            report.original_a_sha=shas[0];report.original_b_sha=shas[1];
            report.mat_grid=out.mat_grid?&*out.mat_grid:nullptr;
            report.mat_report=record_mat_report?&*record_mat_report:nullptr;report.display=&out.facts.display;
            report.verification=verification.performed?&verification:nullptr;
            try{sink.WriteRecord(kRecalibrationReportName,Bytes(ReportJson(report)+"\n"));}
            catch(const std::exception&){log_line("recalibration_report_written=0");}
        }
        return std::move(out);
    };

    if(!request.live_view_stopped){find(FindingClass::no_candidate,"live-not-stopped");return finish();}
    // The staging folder is never inside the settings folder: a record folder made among the revisions would make the reader refuse the
    // whole row of revisions. Nothing is made.
    if(IsInsideFolder(request.staging_folder,request.settings_folder)){find(FindingClass::no_candidate,"staging-in-settings");return finish();}
    {
        std::error_code ec;
        // A path that is not there is reported by some libraries as "not found" with an error code set: the type decides, not the code.
        const auto status=fs::symlink_status(request.staging_folder,ec);
        if(status.type()!=fs::file_type::not_found){find(FindingClass::no_candidate,"staging-exists");return finish();}
    }
    try{
        // 1. The condition in force: read only. A v1 or v2 file, a damaged chain or no revision is "no condition (v3)". A hand adjustment
        // beyond the envelope (pose_outside_envelope) is not: the chain, the profile and the single source were all checked before the range
        // was applied, so the revision in force is read again without the range and the calibration may start from it (a recalibrated
        // revision has base pose 0, which ends that state).
        stage(RecalibrationStage::read_condition);
        const auto selection=m2e::SelectFixedComposite(request.settings_folder/m2e::kFixedCompositeConditionName,request.hash);
        const auto* active=selection.loaded?std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded):nullptr;
        std::optional<m2e::LoadedFixedCompositeConditionV3> beyond_range;
        const bool beyond_range_tried=!selection.loaded && selection.reason==m2e::FixedCompositeSkip::pose_outside_envelope;
        if(beyond_range_tried){
            try{beyond_range=m2e::LoadActiveFixedCompositeRevisionV3(request.settings_folder/std::string(m2e::kFixedCompositeRevisionFolderName),request.hash);}
            catch(const std::exception&){log_line("recalibration_condition_unreadable_beyond_range=1");}
            if(beyond_range){active=&*beyond_range;log_line("recalibration_condition_outside_envelope=1");}
        }
        if(!active){
            find(FindingClass::no_candidate,"no-v3-condition");
            // A condition beyond the range that could not be read again keeps its own code, apart from the plain "outside the range".
            log_line("recalibration_condition_unusable reason="+(selection.loaded?std::string("not-v3"):
                beyond_range_tried?std::string("unreadable-beyond-range"):std::string(m2e::FixedCompositeSkipCode(selection.reason))));
            return finish();
        }
        const auto& limits=active->condition.registration.limits;
        out.parent_sha256=active->file_sha256;
        const auto profile_file=request.settings_folder/active->condition.source.profile_file;
        const auto profile_bytes=ReadPlainFile(profile_file,m2e::kMaximumFixedCompositeProfileBytes);
        if(!profile_bytes || Sha(request.hash,*profile_bytes)!=active->condition.source.profile_file_sha256){find(FindingClass::no_candidate,"profile-unreadable");return finish();}
        const std::string profile_text(profile_bytes->begin(),profile_bytes->end());

        // The pair with the drawing (alias order: CAM-A's first): read, hashed against the request's hashes (an empty one takes the file's own,
        // and the second reading of the same files is then a check that they did not change), decoded in the stored pixel order. Returns the
        // code of the finding when it fails, nullptr when it reads.
        const auto read_drawing_pair=[&](std::array<render::BgrImage,2>& images)->const char*{
            const std::array<fs::path,2> originals{request.original_a,request.original_b};
            for(std::size_t i=0;i<2;++i){
                auto bytes=ReadPlainFile(originals[i],kMaximumOriginalBytes);
                if(!bytes)return "decode-failed";
                const auto actual=Sha(request.hash,*bytes);
                if(shas[i].empty())shas[i]=actual;
                else if(shas[i]!=actual)return "hash-mismatch";
                images[i]=DecodeJpegBytes(*bytes);
                if(images[i].bgr.empty())return "decode-failed";
            }
            if(images[0].width!=images[1].width || images[0].height!=images[1].height ||
                images[0].width!=a0::m2::kD810SensorWidthPixels || images[0].height!=a0::m2::kD810SensorHeightPixels)return "size-mismatch";
            return nullptr;
        };

        // 1a. The placement (#463). The pair was taken with the cameras placed as `request.rig_layout` says (the condition's own when it does not). The path
        // of one pair rewrites the target's block alone and runs only for the condition's own placement when the older formats can say it; every other
        // placement is the path of the mat's, which measures both cameras and starts from the condition carried to that placement (a provisional
        // condition, in memory). The revision that is made names the revision on disk as its parent, never the provisional one. Nothing is made in the
        // staging folder before these checks pass.
        const m2e::RigPlacement condition_placement=m2e::PlacementOfCondition(active->condition);
        const m2e::RigPlacement layout=request.rig_layout.value_or(condition_placement);
        const bool placement_differs=layout!=condition_placement;
        out.rig_layout=layout;
        if(placement_differs)log_line("recalibration_rig_layout "+m2e::RigLayoutLogFields(layout)+" condition_layout_differs=1");
        if(request.mat_pair && request.rig_layout_at_mat.value_or(layout)!=layout){find(FindingClass::no_candidate,m2e::kPlacementChangedCode.data());return finish();}
        if(!request.mat_pair && !m2e::OnePairRecalibrationAllowed(layout,condition_placement)){find(FindingClass::no_candidate,m2e::kPlacementChangedCode.data());return finish();}
        std::optional<m2e::ProvisionalCondition> provisional;
        if(placement_differs){
            auto made=m2e::MakeProvisionalCondition(*active,profile_text,layout,request.raster,request.seam,request.hash);
            if(!made.condition){
                const std::string refusal(m2e::ProvisionalRefusalCode(*made.refusal));
                log_line("recalibration_provisional_refused reason="+refusal+" detail="+made.detail);
                // The cameras carried from the revision in force leave no provisional condition. With a mat pair, the pair with the drawing says where
                // the two cameras really are: the condition is made again from its photographs (nothing is written, and no folder is made before it).
                if(!request.mat_pair || !request.computation.provisional_from_drawing){
                    find(FindingClass::no_candidate,kPlacementUnusableCode.data(),refusal);
                    return finish();
                }
                stage(RecalibrationStage::decode);
                std::array<render::BgrImage,2> drawing;
                if(const char* failed=read_drawing_pair(drawing)){find(FindingClass::no_candidate,failed);return finish();}
                if(stop_asked())return finish();
                const auto sided_drawing=m2e::ToSides(layout,std::array<const render::BgrImage*,2>{&drawing[0],&drawing[1]});
                auto from=request.computation.provisional_from_drawing(*active,profile_text,layout,*sided_drawing[0],*sided_drawing[1],request.raster,request.seam,request.hash);
                drawing[0]=render::BgrImage{};drawing[1]=render::BgrImage{};   // one pair of originals in memory at a time
                if(stop_asked())return finish();
                if(!from.outcome.condition){
                    const std::string code(from.outcome.refusal?m2e::ProvisionalRefusalCode(*from.outcome.refusal):std::string_view("invalid"));
                    log_line("recalibration_provisional_from_drawing_refused reason="+code+" detail="+from.outcome.detail+" wide_tiles="+std::to_string(from.wide_tiles));
                    if(from.wide_ran && !from.wide_determined)find(FindingClass::no_candidate,"no-overlap",from.wide_reason);
                    else find(FindingClass::no_candidate,kPlacementUnusableCode.data(),code);
                    return finish();
                }
                log_line("recalibration_provisional_from_drawing=1 left_trim_mm="+Num(from.left_trim_mm)+" wide_tiles="+std::to_string(from.wide_tiles));
                if(from.left_trim_mm>0)out.facts.drawing_start_left_trim_mm=from.left_trim_mm;
                out.provisional_from_drawing=true;
                made=std::move(from.outcome);
            }
            // The parent of what is made is the revision on disk, checked by its hash: the provisional condition was made from exactly it.
            if(made.condition->parent_sha256!=active->file_sha256){find(FindingClass::no_candidate,m2e::kPlacementChangedCode.data());return finish();}
            provisional=*made.condition;
            out.provisional_sha256=provisional->provisional_sha256;
            log_line("recalibration_provisional_start provisional_sha256="+out.provisional_sha256);
        }
        // What the calculation draws with: the provisional condition and its profile, or the revision in force and its own.
        const m2e::FixedCompositeConditionV3& drawn_condition=provisional?provisional->loaded->condition:active->condition;
        const std::string& drawn_profile=provisional?provisional->profile_bytes:profile_text;

        // The staging folder is made now: from here on there is a record, whatever happens.
        // A folder that appeared since the check above is not ours: it is refused and not written into. Any other failure ends as job-failed.
        if(!sink.CreateStaging()){find(FindingClass::no_candidate,"staging-exists");return finish();}
        staging_made=true;

        std::optional<std::array<rc::MatGridReading,2>> mat_readings;   // set when the mat pair was measured and both cameras' grids were read
        std::int64_t root_bottom_um=0;
        // 1b. The pair on the mat alone, when it was given: each camera's grid is measured from it (through the caller's measurement), and the photographs
        // are let go before the pair with the drawing is read, so that one pair of originals is in memory at a time. A camera whose grid was refused, for
        // whatever reason, ends the job here: nothing of the other camera is used in its place, and nothing after this is made.
        if(request.mat_pair){
            const auto& mat_pair=*request.mat_pair;
            if(!request.computation.measure_grid){find(FindingClass::no_candidate,"mat-grid-unavailable");return finish();}
            stage(RecalibrationStage::decode);
            const auto parent=m2e::BindFixedCompositeProfileV3(drawn_condition,drawn_profile,request.hash);
            const std::array<fs::path,2> mat_originals{mat_pair.original_a,mat_pair.original_b};
            RecalibrationMatGrid grid;
            grid.original_sha256={mat_pair.sha_a,mat_pair.sha_b};
            grid.pair_id=mat_pair.pair_id;grid.measured_at_utc=mat_pair.measured_at_utc;
            {
                std::array<render::BgrImage,2> mat_images;
                for(std::size_t i=0;i<2;++i){
                    auto bytes=ReadPlainFile(mat_originals[i],kMaximumOriginalBytes);
                    if(!bytes){find(FindingClass::no_candidate,"mat-pair-decode-failed");return finish();}
                    const auto actual=Sha(request.hash,*bytes);
                    if(grid.original_sha256[i].empty())grid.original_sha256[i]=actual;
                    else if(grid.original_sha256[i]!=actual){find(FindingClass::no_candidate,"mat-pair-hash-mismatch");return finish();}
                    mat_images[i]=DecodeJpegBytes(*bytes);
                    if(mat_images[i].bgr.empty()){find(FindingClass::no_candidate,"mat-pair-decode-failed");return finish();}
                }
                if(mat_images[0].width!=mat_images[1].width || mat_images[0].height!=mat_images[1].height ||
                    mat_images[0].width!=a0::m2::kD810SensorWidthPixels || mat_images[0].height!=a0::m2::kD810SensorHeightPixels){
                    find(FindingClass::no_candidate,"mat-pair-size-mismatch");return finish();
                }
                if(stop_asked())return finish();
                // The binding's cameras are in slots (the left one first); the grid of each photograph is measured with the lens and the matrix of its own
                // body, so they are put back in alias order here ([0] CAM-A: the order of the photographs and of the readings).
                const std::array<const render::CameraProjection*,2> slot_projections{&parent.parameters.camera_a,&parent.parameters.camera_b};
                const auto projections=m2e::ToRegistered(layout,slot_projections);
                const std::array<std::string_view,2> aliases{m2e::kRigCameraA,m2e::kRigCameraB};
                for(std::size_t i=0;i<2;++i){
                    grid.reading[i]=request.computation.measure_grid(mat_images[i],aliases[i],*projections[i]);
                    mat_images[i]=render::BgrImage{};
                    if(stop_asked())return finish();   // after each of the long measurements
                }
            }
            bool refused=false;
            for(std::size_t i=0;i<2;++i){
                const auto& r=grid.reading[i];
                log_line(std::string("recalibration_mat_grid camera=")+(i?"b":"a")+" measured="+(r.measured?"1":"0")+" refusal="+(r.refusal.empty()?std::string("-"):r.refusal)+
                    " tilt_deg="+Num(r.tilt_deg)+" method_spread_deg="+Num(r.method_spread_deg)+" fit_rms_px="+Num(r.fit.rms_px)+" visible_fraction="+Num(r.visible_fraction)+
                    " nodes="+std::to_string(r.nodes.size()));
                // A placement that is not the condition's: the refusal says on one line which way the cameras were placed and turned, so
                // that a grid that could not be read after a turn is told apart from one that could not be read at all. Today's
                // placement logs nothing more.
                if(!r.measured && placement_differs)
                    log_line("recalibration_mat_grid_refused "+m2e::RigLayoutLogFields(layout)+" camera="+(i?"b":"a")+" refusal="+(r.refusal.empty()?std::string("-"):r.refusal));
            }
            // The findings and the flags of the screen are by side (RecalibrationResultFacts::mat_grid_refused is 0 = left, 1 = right, and the
            // n-th finding of the grid is said of the n-th refused side, left first), while the readings are in alias order: each side takes the
            // reading of the body that sits on it. With CAM-A on the left this is the alias order, so the findings are those of before.
            for(const auto side:{m2e::RigSide::left,m2e::RigSide::right}){
                const auto& r=grid.reading[m2e::RegisteredIndexAt(layout,side)];
                if(r.measured)continue;
                find(FindingClass::rejected,"mat-grid-not-measured",r.refusal);out.facts.mat_grid_refused[m2e::SlotOf(side)]=true;refused=true;
            }
            out.mat_grid=std::move(grid);
            if(refused)return finish();
            mat_readings=out.mat_grid->reading;
            // The bottom edge of the root revision's raster (the revision with no parent): what the bottom cut is measured against. A chain that cannot be
            // read is a failure of the job (the active revision was read from the same chain).
            root_bottom_um=active->condition.raster.region_um.bottom;
            if(active->condition.revision.sequence>1)
                root_bottom_um=m2e::LoadFixedCompositeConditionV3(request.settings_folder/std::string(m2e::kFixedCompositeRevisionFolderName)/m2e::FixedCompositeRevisionFileName(1),request.hash)
                    .condition.raster.region_um.bottom;
        }

        // 2. The two originals: read, hashed, decoded in the stored pixel order (the registered composite does not rotate them).
        stage(RecalibrationStage::decode);
        std::array<render::BgrImage,2> images;
        if(const char* failed=read_drawing_pair(images)){find(FindingClass::no_candidate,failed);return finish();}
        if(out.pair_id.empty())out.pair_id="recal-"+shas[0].substr(0,12)+"-"+shas[1].substr(0,12);
        if(request.stop.stop_requested()){find(FindingClass::no_candidate,"stopped");return finish();}

        // 3. The computation. The images are let go as soon as it returns (the sample decodes them again).
        const auto stop=request.stop;
        rc::Inputs in;
        // The originals and their hashes are in alias order (CAM-A's first); the computation takes them in slots (the left one, the reference, first).
        const auto sided_images=m2e::ToSides(layout,std::array<const render::BgrImage*,2>{&images[0],&images[1]});
        const auto sided_shas=m2e::ToSides(layout,shas);
        in.camera_a=sided_images[0];in.camera_b=sided_images[1];
        // The candidate's parent is the revision on disk (its hash); the profile and the record that are drawn with are the provisional ones when the placement is not the condition's.
        in.active=drawn_condition;in.active_sha256=active->file_sha256;in.profile_bytes=drawn_profile;
        in.seam=request.seam;in.raster=request.raster;
        // The mat path decides the candidate's range anew from what the two cameras see (#470) whenever the placement rules are the calibration's own,
        // in every placement of the cameras (the owner, 2026-12-27). The path of one pair does not read it.
        //  - A camera turned by an odd number of quarter turns, in the placement or against the revision on disk: as before (the rows of the revision
        //    before cannot follow a range of another shape).
        //  - Every other placement: the same runs, and the range decided anew is held against the range that follows the revision, so that deciding
        //    it anew never costs a calibration what following would have kept (rc::Inputs::raster_anew_keeps_rows).
        in.raster_anew=mat_readings.has_value() && rc::RasterMayBeDecidedAnew(request.raster,request.seam);
        in.raster_anew_keeps_rows=in.raster_anew && !rc::RasterIsDecidedAnew(layout,condition_placement,request.raster,request.seam);
        // A calibration past one of the three lines of the mat path is offered with a warning when findings of the kind "it looked wrong" are.
        in.mat_line_policy=request.found_wrong_policy==FoundWrongPolicy::offer_with_warning?rc::MatLinePolicy::offer:rc::MatLinePolicy::stop;
        in.layer_two=m2e::LayerTwoStrainDesignV3{m2e::parallax_correction::kParallaxDesignDraft.weight_falloff_px,m2e::parallax_correction::kParallaxDesignDraft.maximum_strain};
        in.pair_id=out.pair_id;in.original_a_sha256=sided_shas[0];in.original_b_sha256=sided_shas[1];in.measured_at_utc=request.measured_at_utc;
        in.hash=request.hash;in.design=cr::kRegistrationDesignDraft;
        in.thread_count=request.thread_count?std::clamp(request.thread_count,1u,256u):std::clamp(std::thread::hardware_concurrency(),1u,256u);
        in.control.stop=[stop]{return stop.stop_requested();};
        in.now=request.now;
        in.progress=[&](rc::Stage s){stage(RecalibrationStageOf(s));};
        auto proposal=[&]{
            if(!mat_readings)return request.computation.propose(in);
            // The readings and the hashes of the mat photographs are kept in alias order; the mat path takes them in slots like the pair.
            const auto sided_readings=m2e::ToSides(layout,*mat_readings);
            const auto sided_mat_shas=m2e::ToSides(layout,out.mat_grid->original_sha256);
            return request.computation.propose_from_mat(in,sided_readings,sided_mat_shas,root_bottom_um);
        }();
        images[0]=render::BgrImage{};images[1]=render::BgrImage{};in.camera_a=nullptr;in.camera_b=nullptr;
        // How the mat path decided the range: anew from what the cameras see, and the code of the refusal when that run was dropped for the revision's range.
        // `base`: what the range decided anew was cut out of (the narrower base when the first run was dropped). The second line says the rows
        // that both cameras see and the rows that the candidate holds, so that what is left out at the top and at the bottom can be told.
        // A run that was not asked to decide the range anew writes the lines too when it came to that as its last stage (fallback begins with "follow:").
        if(in.raster_anew || !proposal.range_anew_fallback.empty()){
            const bool anew=proposal.mat && proposal.mat->range_anew;
            log_line(std::string("recalibration_mat_range anew=")+(anew?"1":"0")+" fallback="+
                (proposal.range_anew_fallback.empty()?std::string("-"):proposal.range_anew_fallback)+" base="+
                (!anew?"-":proposal.mat->range_anew_base==rc::AnewBase::cameras?"cameras":"right-in-sheet")+
                (in.raster_anew_keeps_rows?std::string(" keeps_rows=1 gives_up_mm=")+Num(proposal.mat?proposal.mat->range_anew_gives_up_mm:0.0):std::string()));
            if(anew && proposal.mat->range_anew_seen && proposal.candidate){
                const auto& region=proposal.candidate->condition.raster.region_um;
                log_line("recalibration_mat_range_rows seen_top_mm="+Num(proposal.mat->range_anew_seen->top_mm)+" seen_bottom_mm="+
                    Num(proposal.mat->range_anew_seen->bottom_mm)+" top_mm="+Num(static_cast<double>(region.top)/1000.0)+
                    " bottom_mm="+Num(static_cast<double>(region.bottom)/1000.0));
            }
        }
        if(stop_asked())return finish();   // the computation is done; the rebuild, the sample and the crops are not started

        out.facts.display=proposal.display;
        if(proposal.wide_performed)out.wide=proposal.wide;
        out.fine_fit_raster=proposal.fine_raster;
        report.estimate_state=std::string(cr::RegistrationStateCode(proposal.estimate.state));report.estimate_reasons=proposal.estimate.reasons;
        verification=proposal.verification;
        out.findings=ClassifyProposal(proposal,limits);
        std::optional<rc::Candidate> candidate=proposal.candidate;
        bool only_unverified=false;
        if(mat_readings){
            // The mat path made its own check of the candidate (the estimator on the new profile, on the pair with the drawing). A check that could not be made for want of
            // marks alone leaves the candidate in the proposal with that one refusal, when the paper's shift was measured: it is offered as unchecked, as it stands (it is not
            // rebuilt from a pose, the mat path has none). Everything else that is not `ready` has no candidate.
            record_mat_report=proposal.mat;
            // The paper's shift not measured and the check not made: nothing confirms the numbering. The candidate is kept and offered with
            // `numbering-not-confirmed` (#470); before, the computation gave none here.
            // A shift that was left out (past its line, or doubtful) confirms the numbering no more than one that was not measured.
            const bool shift_not_measured=proposal.mat && proposal.mat->paper_shift && (proposal.mat->paper_shift->state==rc::PaperShiftState::not_measured ||
                proposal.mat->paper_shift_left_out.has_value());
            const bool check_only_unmade=!proposal.ready && proposal.candidate && proposal.refusals.size()==1 && proposal.refusals.front()==rc::Refusal::reestimate_not_verified &&
                out.findings.size()==1 && out.findings.front().klass==FindingClass::unverified;
            // It is offered all the same, with the warning that says so (kNumberingNotConfirmedCode, below): a calibration is not stopped for want of
            // marks on the paper.
            // The same when the check was made and did not come out verified (doubtful, or out of range): with the paper's shift confirming nothing,
            // a numbering that is whole cells off is what such a check would look like.
            const bool check_not_verified=!proposal.ready && proposal.candidate &&
                std::find(proposal.refusals.begin(),proposal.refusals.end(),rc::Refusal::reestimate_not_verified)!=proposal.refusals.end();
            const bool numbering_unconfirmed=check_not_verified && shift_not_measured;
            // The check held and found a displacement over its line: the candidate that the computation kept is offered with that one finding (#468).
            const bool displacement_kept=!proposal.ready && proposal.candidate && proposal.refusals.size()==1 && proposal.refusals.front()==rc::Refusal::reestimate_displacement &&
                out.findings.size()==1 && out.findings.front().klass==FindingClass::unverified;
            const bool kept_unverified=check_only_unmade || displacement_kept;
            if(proposal.ready && !candidate)find(FindingClass::rejected,"profile-invalid");
            // A candidate that the computation kept with a check that did not pass for another reason goes on to the sample when such findings are offered.
            if(!proposal.ready && !kept_unverified && request.found_wrong_policy!=FoundWrongPolicy::offer_with_warning)candidate.reset();
            // A shift of the paper that could not be measured leaves the matrices as the stage made them: a candidate whose check of the new profile came out verified may be used, and says that it was not checked there.
            if(candidate && proposal.mat && proposal.mat->paper_shift && proposal.mat->paper_shift->state==rc::PaperShiftState::not_measured)
                find(FindingClass::unverified,"paper-shift-not-measured",proposal.mat->paper_shift->reason);
            // A shift of the paper that was past its line or doubtful was left out of the matrices: the candidate is offered, and says so (#470).
            if(candidate && proposal.mat && proposal.mat->paper_shift_left_out)
                find(FindingClass::unverified,kPaperShiftLeftOutCode.data(),std::string(rc::mat::RefusalCode(*proposal.mat->paper_shift_left_out)));
            // The right edge of the range that the grid of the mat could not measure: the candidate is offered, and says so (#468).
            // The reason is the mat stage's own code of the first finding. A right edge that was measured is not this (it is inside its line, or past it: below).
            if(candidate && proposal.mat && proposal.mat->right_edge_looked && !proposal.mat->right_edge.measured && !proposal.mat->right_edge.findings.empty())
                find(FindingClass::unverified,kRightEdgeNotConfirmedCode.data(),std::string(rc::mat::RefusalCode(proposal.mat->right_edge.findings.front().refusal)));
            // Past one of the three lines and offered all the same (rc::MatLinePolicy::offer): one warning for each, with the number that the screen shows.
            if(proposal.mat && !proposal.mat->over_line.empty()){
                bool exceeded=false,boundary=false,bottom=false,right=false;
                for(const auto& over:proposal.mat->over_line){
                    exceeded=exceeded || over.refusal==rc::mat::Refusal::tilt_exceeded;
                    boundary=boundary || over.refusal==rc::mat::Refusal::tilt_boundary;
                    bottom=bottom || over.refusal==rc::mat::Refusal::bottom_cut_exceeded;
                    right=right || over.refusal==rc::mat::Refusal::right_edge_exceeded;
                }
                log_line(std::string("recalibration_mat_over_line tilt_exceeded=")+(exceeded?"1":"0")+" tilt_boundary="+(boundary?"1":"0")+" bottom_cut="+(bottom?"1":"0")+
                    " right_edge="+(right?"1":"0")+" candidate="+(candidate?"1":"0"));
                if(candidate){
                    const auto one_decimal=[](double v){char text[32];std::snprintf(text,sizeof text,"%.1f",v);return std::string(text);};
                    if(exceeded)find(FindingClass::unverified,kTiltOverLineCode.data(),std::string(kTiltOverLineExceededReason));
                    if(boundary)find(FindingClass::unverified,kTiltOverLineCode.data(),std::string(kTiltOverLineBoundaryReason));
                    if(bottom)find(FindingClass::unverified,kBottomCutOverLineCode.data(),one_decimal(proposal.mat->bottom_cut_mm/10.0));
                    if(right)find(FindingClass::unverified,kRightEdgeOverLineCode.data(),one_decimal(std::abs(proposal.mat->right_edge.value_mm)));
                }else{
                    // No candidate, for another reason than the lines: the tilt past its line is said after that reason. It used to be the reason
                    // itself, and a tilt left as it is may well be what the next try ends on again.
                    if(exceeded)find(FindingClass::unverified,kTiltOverLineCode.data(),std::string(kTiltOverLineExceededStoppedReason));
                    if(boundary)find(FindingClass::unverified,kTiltOverLineCode.data(),std::string(kTiltOverLineBoundaryStoppedReason));
                }
            }
            if(candidate && numbering_unconfirmed)
                find(FindingClass::unverified,kNumberingNotConfirmedCode.data(),check_only_unmade?std::string():std::string(kNumberingNotAgreedReason));
            // The numbering was moved by whole cells on the word of the paper's content: the candidate is offered, and says so (#470).
            if(proposal.mat && proposal.mat->numbering_moved_cells){
                const auto& cells=*proposal.mat->numbering_moved_cells;
                log_line("recalibration_mat_numbering_moved cells="+std::to_string(cells[0])+","+std::to_string(cells[1])+" candidate="+(candidate?"1":"0"));
                if(candidate)find(FindingClass::unverified,kNumberingMovedCode.data(),std::to_string(std::max(std::abs(cells[0]),std::abs(cells[1]))));
            }
            // The grid of the mat read with the three ways of getting the tilt further apart than usual: the candidate is offered, and says so.
            if(candidate){
                double spread=0;
                for(const auto& reading:*mat_readings)if(reading.measured && std::isfinite(reading.method_spread_deg))spread=std::max(spread,reading.method_spread_deg);
                if(spread>rc::kMatGridMethodSpreadUsualDeg){
                    char text[32];
                    std::snprintf(text,sizeof text,"%.2f",spread);
                    find(FindingClass::unverified,kMatGridMethodsDifferCode.data(),text);
                }
                double rms=0;
                for(const auto& reading:*mat_readings)if(reading.measured && std::isfinite(reading.fit.rms_px))rms=std::max(rms,reading.fit.rms_px);
                if(rms>rc::kMatGridFitRmsUsualPx){
                    char text[32];
                    std::snprintf(text,sizeof text,"%.2f",rms);
                    find(FindingClass::unverified,kMatGridFitLooseCode.data(),text);
                }
            }
            // The covers of the two cameras overlap by too little for the seam to stay inside the overlap over the registration's whole ranges: the
            // candidate was made with the ranges held to a share of themselves. It is offered, and says so.
            if(proposal.alignment_range_share<1.0)log_line("recalibration_alignment_range share="+Num(proposal.alignment_range_share)+" candidate="+(candidate?"1":"0"));
            if(candidate && proposal.alignment_range_share<1.0)
                find(FindingClass::unverified,kAlignmentRangeNarrowedCode.data(),std::to_string(static_cast<int>(std::lround(proposal.alignment_range_share*100.0))));
        }else{
        only_unverified=OnlyUnverifiedCheck(proposal,limits);
        if(proposal.ready && !candidate){find(FindingClass::rejected,"profile-invalid");}
        else if(only_unverified){
            // The check on the new profile could not be made; nothing found wrong. The computation let the candidate go, so it is made
            // again from the pose it found (the same pure steps as before, no images).
            const auto rebuilt=request.computation.from_pose(in,proposal.pose,proposal.fit,proposal.estimate_record_text);
            if(rebuilt.candidate && rebuilt.refusals.empty()){candidate=rebuilt.candidate;out.facts.display=rebuilt.display;}
            else for(auto& f:ClassifyProposal(rebuilt,limits))out.findings.push_back(std::move(f));
        }
        if(!proposal.ready && !only_unverified)candidate.reset();
        }
        if(stop_asked())return finish();   // before the record and the sample
        if(!candidate){
            if(out.findings.empty())find(FindingClass::rejected,"profile-invalid");   // a proposal that is not ready and says nothing is not offered
            return finish();
        }

        // 4. What a confirmation would write is kept in memory; the staging folder gets a copy for the record.
        out.candidate=std::move(candidate);
        out.sequence=out.candidate->condition.revision.sequence;
        out.facts.creation_checked=true;
        out.facts.alignment_range_percent=proposal.alignment_range_share<1.0?static_cast<int>(std::lround(proposal.alignment_range_share*100.0)):100;
        sink.WriteRecord(kRecalibrationEstimateRecordName,Bytes(proposal.estimate_record_text));
        sink.WriteRecord(kRecalibrationCandidateProfileName,Bytes(out.candidate->profile_bytes));
        sink.WriteRecord(kRecalibrationCandidateRevisionName,Bytes(out.candidate->text));

        // 5. The sample: the composite that a capture makes, with the candidate as the selection (nothing is written to the settings).
        stage(RecalibrationStage::sample);
        RecalibrationSampleFacts sample;
        sample.candidate_check_verified=CandidateCheckEstimateHeld(proposal);
        PairCompositeOutcome composed;
        fs::path review_folder;   // set when the sample is made; the seam crops are read from it
        try{
            fs::path a=fs::absolute(request.original_a),b=fs::absolute(request.original_b);
            bool originals_usable=true;
            if(!IsCanonicalOriginal(a,m2e::kRigCameraA) || !IsCanonicalOriginal(b,m2e::kRigCameraB)){
                // The review writer takes originals named original.jpg in folders named after the two cameras. The sink gives them under those
                // names, or refuses: then there is no sample, which ends as `sample-failed` (never usable).
                const auto named=sink.SampleOriginals(a,b);
                if(named){a=named->camera_a;b=named->camera_b;}
                else{originals_usable=false;log_line("recalibration_sample_originals refused=1");}
            }
            if(originals_usable){
                review_folder=sink.SampleReviewFolder();
                const auto selected=rc::SelectionOfCandidate(*out.candidate);
                // The registered composite does not use these values: they are fixed numbers, the same as the window's smoke passes. (A pair capture
                // records the live view's values.)
                // The candidate's counts by side: the one orientation they can be said with (normal for counts it cannot say; the review then
                // takes the candidate's own placement, which a v4 candidate carries, and reports it as v14).
                const auto candidate_turns=m2e::SideTurnsOfCondition(out.candidate->condition);
                m2e::PreviewReviewGeometry geometry{460,307,229,3,11,m2e::UniformMountOrientationOfTurns(candidate_turns).value_or(m2e::MountOrientation::normal)};
                m2e::StillReviewRequest review{a,b,review_folder,shas[0],shas[1],out.pair_id,geometry,Clock::now()+request.sample_window};
                composed=ComposePairWithSelection(selected,std::move(review),std::nullopt);
            }
        }catch(const std::bad_alloc&){sample.out_of_memory=true;}
        catch(const std::exception& error){sample.threw=true;log_line("recalibration_sample_failure: "+ErrorSummary(error));}
        sample.skip=composed.skip;
        if(composed.review && composed.review->fixed_composite_registration){
            const auto& record=*composed.review->fixed_composite_registration;
            const auto& capture=record.registration;
            sample.composed=true;sample.estimate=capture.registration.state;sample.gate=capture.gate.state;sample.gate_cause=capture.gate.cause;
            sample.estimate_reasons=capture.registration.reasons;
            sample.estimate_evidence=cr::EvidenceCountsOf(capture.registration.diagnostics);
            for(const auto& gate_finding:capture.gate.gate_findings)sample.gate_findings.push_back(gate_finding.reason);
            for(const auto& seam_finding:capture.gate.findings)sample.gate_reasons.push_back(seam_finding.reason);
            sample.gate_maximum_measured=capture.gate.seam_gate && capture.gate.seam_gate->maximum_px && !capture.gate.seam_gate->maximum_is_prediction;
            for(const auto& skipped:capture.time_budget.skipped)
                if(skipped.stage==m2e::ReviewStage::gate)sample.gate_skipped_reason=skipped.reason;
            auto& gate_facts=out.facts.gate;
            gate_facts.known=true;gate_facts.state=capture.gate.state;gate_facts.cause=capture.gate.cause;
            gate_facts.maximum_px=registration_text_detail::GateMaximum(capture.gate);
            gate_facts.limit_px=out.candidate->condition.seam_gate.limit_px;
            gate_facts.pitch_mm=out.candidate->condition.raster.dpi?25.4/static_cast<double>(out.candidate->condition.raster.dpi):std::numeric_limits<double>::quiet_NaN();
            gate_facts.measured_share=capture.gate.rows.rows_with_content?
                static_cast<double>(capture.gate.rows.rows_measured)/static_cast<double>(capture.gate.rows.rows_with_content):std::numeric_limits<double>::quiet_NaN();
            report.level=std::string(m2e::GeometryLevelCode(capture.level.level));
            report.sample_beyond_envelope_applied=capture.level.beyond_envelope_applied;
            out.thumbnail=composed.review->thumbnail;
            // The position line names the cameras of the candidate's own placement (the left one is the reference): today's placement gives
            // today's line, byte for byte.
            for(auto& line:DescribeRegistrationReview(*composed.review,m2e::CompositePlacement{m2e::PlacementOfCondition(out.candidate->condition)}).log)
                log_line(std::move(line));
        }
        for(auto& f:ClassifySample(sample,out.candidate->condition.registration.limits,request.suspect_content_policy,request.line_not_met_policy))out.findings.push_back(std::move(f));
        if(sample.composed)log_line("recalibration_sample_evidence "+EvidenceCountsLogText(sample.estimate_evidence));

        // 6. The seam at native size, for the screen (a failure here loses the crops, not the result).
        if(stop_asked())return finish();   // before the crops (the sample is in the staging folder, nothing of it is offered)
        if(composed.review){
            stage(RecalibrationStage::crops);
            try{
                auto cut=CutSeamCropsSheet(review_folder);
                sink.WriteRecord(kRecalibrationSeamCropsName,EncodeSeamCropsSheetPng(cut));
                out.seam_crops=std::move(cut);
            }
            catch(const std::exception& error){log_line("recalibration_crops_failure: "+ErrorSummary(error));}
        }
        return finish();
    }catch(const std::bad_alloc&){
        find(FindingClass::rejected,"out-of-memory");
    }catch(const std::exception& error){
        find(FindingClass::rejected,"job-failed");
        log_line("recalibration_job_failure: "+ErrorSummary(error));
    }
    return finish();
}
}
