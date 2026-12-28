#pragma once
// The desk of the one-button recalibration in the camera agent (stage 4). It keeps the state of the flow (recalibration_flow.hpp), asks it
// about every press and every end of a step, and does what the flow's effects say that is its own: it keeps or drops the pair on the mat,
// runs the job (recalibration_job_core.hpp), runs the confirmation (recalibration_confirm_core.hpp) and makes the composite of the drawing's
// pair after the decision (the same compose as a pair capture). It never begins a capture and never starts Live: the session that holds it
// begins the shots through the stage 3 capture path and starts Live when the desk says so. Its state is the answer to the optional operation
// `calibration` of v3 (wpd_camera_agent_v3_calibration.hpp).
//
// What the desk writes goes through the sinks of its boundaries (the job's record, the confirmation with the mark, the profile copy and the
// revision); what it reads of the settings comes from its boundaries (the mark, the condition in force). Every sentence it shows is a function
// of recalibration_text.hpp; the desk makes none. The job, the confirmation and the composite run one at a time on the desk's one worker.
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/recalibration_confirm_core.hpp"
#include "a0/phase0/experimental/recalibration_flow.hpp"
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/recalibration_mark.hpp"
#include "a0/phase0/experimental/recalibration_mark_reader.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_calibration.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"
#include "a0/phase0/record_store/agent_records.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// What the session gives the desk at each step.
struct WpdAgentRecalibrationFacts {
    RecalibrationHostFacts flow;                       // filled by the session from the stage 3 session's CalibrationFacts() only
    bool sessions_closed{};
    std::optional<std::uint32_t> sequence_in_force;    // the revision of the condition the live session read; empty: none
    // The position that the live view is drawn with was set by hand (placement.source is manual). Only the rows of the way in read it: a
    // position by hand is dropped when a calibration is used, and the rows say so.
    bool position_set_by_hand{};
    // The placement of the two bodies in force (rig_placement.hpp); empty when the session does not say it. No row reads it now: a placement
    // whose bodies are turned one by an odd and one by an even count is calibrated like any other, so the way in warns of none.
    std::optional<a0::m2::experimental::RigPlacement> placement;
    // The placement in force has no condition that can draw it (the condition's code layout_uncovered): the way in says so in one row and the
    // calibration starts from the two photographs it takes.
    bool placement_uncovered{};
};

// What the desk needs from the outside. The product's are made by MakeWpdAgentProductRecalibrationBoundaries; a test gives its own.
struct WpdAgentRecalibrationBoundaries {
    // The sink of one job's record, in the run of the drawing's pair (recalibration\ and recalibration\review\ of that run).
    std::function<std::unique_ptr<RecalibrationRecordSink>(const record_store::RecordRun& drawing_run)> job_sink;
    // The sink of one confirmation: the settings root, the confirmation record in the run of the drawing's pair, and the candidate's profile.
    std::function<std::unique_ptr<RecalibrationConfirmSink>(const record_store::RecordRun& drawing_run,
        const std::string& candidate_profile_sha256)> confirm_sink;
    std::function<RecalibrationMarkState()> read_mark;                    // the one shared reader (ReadRecalibrationMark)
    // The condition in force now, read from the settings folder (after a commit, for the decided composite).
    std::function<std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>()> read_condition;
    // The composite of the drawing's pair after the decision (the same compose as a pair capture). Given by the Agent's main, which holds the
    // capture's code: the desk does not read it. The product's boundaries do not set it; a desk without it is not connected and never opens.
    WpdAgentRecalibrationCompose compose_pair;
    std::filesystem::path settings_read_folder;                         // RecalibrationJobRequest::settings_folder (read only)
    a0::m2::experimental::FixedCompositeSha256 hash;
    RecalibrationComputation computation;                               // the product sets measure_grid; a test gives a fake
    std::function<bool()> lifetime_permits;                             // two shots, the sample and the decided composite still fit
    std::function<std::string()> utc_now;                               // YYYY-MM-DDTHH:MM:SSZ
    std::function<std::uint64_t()> seed;                                // the starts of flowSerial and outcomeId
    std::function<void(const std::function<void()>&)> low_priority;     // the worker one step below normal; empty: as it is
    std::function<void(std::string_view)> log;                          // a hash only as an 8-hex tag (L3)
    unsigned thread_count{0};
    // The placement of the two cameras (#463), made by the product's boundaries under the same settings root. The desk does not use them: the
    // unit of the calibration hands them on to the boundary (WpdAgentRecalibrationBoundary::rig_layout). A test leaves them empty.
    AgentRigLayoutParts rig_layout;
    // The keeping of a position set by hand as the calibration (#471), made by the product's boundaries. The desk does not use it: it is handed
    // on to the boundary as the placement's parts are (WpdAgentRecalibrationBoundary::keep_hand). A test leaves it empty or gives its own.
    WpdAgentHandKeep keep_hand;
};

// The time an Agent must still have to open or shoot: two shots with their close, the sample and the decided composite (L8).
inline constexpr std::chrono::seconds kWpdAgentRecalibrationLifetimeNeed =
    2 * (std::chrono::seconds{180} + kWpdAgentStillCloseBudget) + 2 * kRecalibrationSampleWindow;

// True when every boundary that the calibration needs is there. A desk without them never opens: the session says the lifetime is short.
[[nodiscard]] inline bool WpdAgentRecalibrationConnected(const WpdAgentRecalibrationBoundaries& boundaries) {
    return boundaries.job_sink && boundaries.confirm_sink && boundaries.read_mark && boundaries.read_condition && boundaries.hash &&
        boundaries.lifetime_permits && boundaries.utc_now && boundaries.compose_pair && !boundaries.settings_read_folder.empty();
}

struct WpdAgentRecalibrationTick {
    bool resume_live{};                                                  // the flow said resume_live
    std::optional<std::pair<WpdAgentV3Result, WpdAgentCapturePurpose>> composed;   // to ShowCalibrationResult
    std::optional<WpdAgentV3SeamView> seam_view;                         // with `composed`: the answer to seamView of that composite
    std::optional<WpdAgentRemakeBasis> remake;                           // with `composed` (#471): the basis of its hand adjustment, as the compose gave it
    std::string condition_in_force_sha256;                               // with `composed` (#471): the condition read when the composing began (empty: none)
    // No verified report: a calibration composite never moves the live view (ShouldApplyVerifiedReview is true for a pair capture only).
    bool condition_written{};                                            // a revision was written: the mark was read again
    // A revision was written, or the commit stopped where one may have been placed all the same (#304): a stop after the write of the
    // revision began (its read-back failed, or a write threw), or a worker that threw. Only the stops that come before anything of the
    // revision is written (StoppedBeforeWriting) leave it false. The session reads the condition again when it is set; reading it again
    // when nothing was written changes nothing, while a revision in force that is not read again would leave "not calibrated" on the screen.
    bool condition_may_be_written{};
};

// ---- The names of the pipe for the words of the flow, and the sentences of the refusals ----
// The answer is the one of the optional operation `calibration` of v3 (wpd_camera_agent_v3_calibration.hpp).
namespace wpd_agent_recalibration_pipe_detail {

[[nodiscard]] inline WpdAgentV3CalibrationPhase PipePhaseOf(RecalibrationPhase phase) {
    using P = RecalibrationPhase;
    using Q = WpdAgentV3CalibrationPhase;
    switch (phase) {
    case P::idle: return Q::Idle;
    case P::guide: return Q::Guide;
    case P::capturing_mat: return Q::CapturingMat;
    case P::awaiting_drawing: return Q::AwaitingDrawing;
    case P::capturing_drawing: return Q::CapturingDrawing;
    case P::computing: return Q::Computing;
    case P::result: return Q::Result;
    case P::committing: return Q::Committing;
    case P::composing: return Q::Composing;
    }
    throw std::logic_error("unknown recalibration phase");
}

// The action of the pipe; empty for the one-pair shot, which only the development window offers.
[[nodiscard]] inline std::optional<WpdAgentV3RecalibrationAction> PipeActionOf(RecalibrationAction action) {
    using A = RecalibrationAction;
    using B = WpdAgentV3RecalibrationAction;
    switch (action) {
    case A::open: return B::Open;
    case A::shoot_single: return std::nullopt;
    case A::shoot_mat: return B::ShootMat;
    case A::shoot_drawing: return B::ShootDrawing;
    case A::abort: return B::Abort;
    case A::use: return B::Use;
    case A::use_unchecked: return B::UseUnchecked;
    case A::retake: return B::Retake;
    case A::quit: return B::Quit;
    case A::leave: return B::Leave;
    }
    return std::nullopt;
}

[[nodiscard]] inline WpdAgentV3Verdict PipeVerdictOf(RecalibrationVerdict verdict) {
    switch (verdict) {
    case RecalibrationVerdict::usable: return WpdAgentV3Verdict::Usable;
    case RecalibrationVerdict::usable_unverified: return WpdAgentV3Verdict::UsableUnverified;
    case RecalibrationVerdict::unusable: return WpdAgentV3Verdict::Unusable;
    }
    return WpdAgentV3Verdict::Unusable;
}

[[nodiscard]] inline WpdAgentV3UnverifiedKind PipeUnverifiedKindOf(RecalibrationUnverifiedKind kind) {
    switch (kind) {
    case RecalibrationUnverifiedKind::none: return WpdAgentV3UnverifiedKind::None;
    case RecalibrationUnverifiedKind::unchecked: return WpdAgentV3UnverifiedKind::Unchecked;
    case RecalibrationUnverifiedKind::line_not_met: return WpdAgentV3UnverifiedKind::LineNotMet;
    }
    return WpdAgentV3UnverifiedKind::None;
}

[[nodiscard]] inline WpdAgentV3Mark PipeMarkOf(RecalibrationMarkState state) {
    switch (state) {
    case RecalibrationMarkState::not_calibrated: return WpdAgentV3Mark::NotCalibrated;
    case RecalibrationMarkState::checked: return WpdAgentV3Mark::Checked;
    case RecalibrationMarkState::unchecked: return WpdAgentV3Mark::Unchecked;
    case RecalibrationMarkState::line_not_met: return WpdAgentV3Mark::LineNotMet;
    case RecalibrationMarkState::unknown: return WpdAgentV3Mark::Unknown;
    }
    return WpdAgentV3Mark::Unknown;
}

// The code of PressNotAllowed for a refusal of the flow; empty for `none`. Every code is one of the seven of CapturePair, so that the
// Recalibration press needs no code of its own: the reason is said by the refusal row of the calibration (RefusalSentenceOf), and the
// Agent's log keeps the word of the flow (RecalibrationRefusalCode).
[[nodiscard]] inline std::optional<WpdAgentV3PressCode> PressCodeOf(RecalibrationRefusal refusal) {
    using R = RecalibrationRefusal;
    using C = WpdAgentV3PressCode;
    switch (refusal) {
    case R::none: return std::nullopt;
    case R::capture_running: return C::CaptureRunning;
    case R::calibrating: return C::CaptureRunning;
    case R::busy: return C::SeenSerialChanged;
    case R::flow_changed: return C::SeenSerialChanged;
    case R::shot_not_offered: return C::SeenSerialChanged;
    case R::outcome_changed: return C::SeenSerialChanged;
    case R::decision_not_offered: return C::SeenSerialChanged;
    case R::not_computing: return C::SeenSerialChanged;
    case R::no_condition: return C::CompositeNotReady;
    case R::condition_changed: return C::SeenSerialChanged;
    case R::registration_changed: return C::SeenSerialChanged;
    case R::lifetime_short: return C::CompositeNotReady;
    case R::live_not_running: return C::LiveNotRunning;
    case R::composite_not_ready: return C::CompositeNotReady;
    case R::camera_hold: return C::CameraHold;
    case R::hold_record_unreadable: return C::HoldRecordUnreadable;
    case R::settings_write_hold: return C::SettingsWriteHold;
    }
    return std::nullopt;
}

// The sentence of a refusal of the flow for the shot it concerns: the calibration's own sentence where recalibration_text.hpp has one (the
// eleven of the flow, and the drawing's shot that a hold refuses); otherwise the sentence of the same refusal of the earlier presses
// (capture_stage_text.hpp), as recalibration_flow.hpp asks. Empty only for `none`.
[[nodiscard]] inline std::string RefusalSentenceOf(RecalibrationRefusal refusal, RecalibrationShot shot) {
    if (const auto sentence = RecalibrationRefusalSentence(refusal, shot)) return RecalibrationSentenceText(*sentence);
    const auto code = PressCodeOf(refusal);
    if (!code) return {};
    const auto found = std::ranges::find(capture_stage_text::kPressRefusals, WpdAgentV3PressCodeName(*code), &capture_stage_text::Refusal::code);
    return found == capture_stage_text::kPressRefusals.end() ? std::string{} : std::string(found->text);
}

} // namespace wpd_agent_recalibration_pipe_detail

namespace wpd_agent_recalibration_desk_detail {

// A 64-hex value in a line of the log becomes its first 8 hex (L3). Shorter runs stay.
[[nodiscard]] inline std::string TagHashes(std::string_view line) {
    const auto hex = [](char ch) { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F'); };
    std::string out;
    std::size_t i = 0;
    while (i < line.size()) {
        if (!hex(line[i])) {
            out += line[i++];
            continue;
        }
        std::size_t j = i;
        while (j < line.size() && hex(line[j])) ++j;
        out += j - i >= 64 ? line.substr(i, 8) : line.substr(i, j - i);
        i = j;
    }
    return out;
}

// Whether a confirmation that was not written stopped before anything of the revision was written (RunRecalibrationConfirm,
// recalibration_confirm_core.hpp): the outcome could not be used or was not acknowledged, the placement changed, or the revision in force is
// not the one the candidate was made from. Every other reason, an unknown one included, may come after the revision was placed.
[[nodiscard]] inline bool StoppedBeforeWriting(std::string_view reason) noexcept {
    return reason == "not-usable" || reason == "not-acknowledged" || reason == "condition-changed" ||
        reason == a0::m2::experimental::kPlacementChangedCode;
}

// Whether the chain of revisions holds no revision of the new record format (a v4 record) yet. An empty chain says false: with no revision
// there is nothing to compare, and the calibration always comes from one.
[[nodiscard]] inline bool ChainHasNoNewFormatRevision(const std::vector<RecalibrationRevisionLink>& chain) noexcept {
    return !chain.empty() && std::none_of(chain.begin(), chain.end(), [](const RecalibrationRevisionLink& link) { return link.new_format; });
}

// Whether the revision that a confirmation would write is the first one of the new record format (#464 H-4): its own text is a v4 record and
// no revision of the chain in the settings folder is one yet. Both are said by the same reader, ParseFixedCompositeConditionV3, whose
// `placement` is set exactly when the record is a v4 (the writer, FormatFixedCompositeConditionV3, writes v4 exactly for a condition
// with a placement): the text here, the chain through the one reader of the chain (RecalibrationFolderMarkSource). The text is the one the
// confirmation writes (RunRecalibrationConfirmCore checks it against the writer).
// Read only. Anything that cannot be read or told, the folder included, says false: the row is a warning, and a missing warning stops nothing.
[[nodiscard]] inline bool WritesFirstNewFormatRevision(std::string_view revision_text, const std::filesystem::path& settings_folder,
    const a0::m2::experimental::FixedCompositeSha256& hash) noexcept {
    namespace m2e = a0::m2::experimental;
    try {
        if (!m2e::ParseFixedCompositeConditionV3(revision_text).placement) return false;
        // A folder that is not given, or not absolute, would be read from the current folder.
        if (settings_folder.empty() || !settings_folder.is_absolute() || !hash) return false;
        RecalibrationFolderMarkSource source(settings_folder, std::filesystem::path{}, hash);
        return ChainHasNoNewFormatRevision(source.ReadRevisionChain());
    } catch (...) {
        return false;
    }
}

// A row of the calibration: a sentence the pipe's rules refuse is left out, and the list keeps its limit.
inline void AddRow(std::vector<WpdAgentV3Row>& rows, RecalibrationRowKind kind, std::string text) {
    auto fitted = wpd_agent_still_capture_detail::FitPipeTextOrEmpty(std::move(text));
    if (fitted.empty() || rows.size() >= kWpdAgentV3MaxCalibrationRows) return;
    rows.push_back({std::string(RecalibrationRowKindCode(kind)), std::move(fitted)});
}

// The place of a row of a composite's result. The rows that the limit of the rows never drops come first, in this order: result,
// unconfirmed, calibrationMark, calibration (R0 invariant 7), then calibrationRevision, which says which revision the composite was made
// with and stands on the same place as calibration (after it). Every other row comes after them.
[[nodiscard]] inline int ResultRowRank(std::string_view kind) noexcept {
    if (kind == "result") return 0;
    if (kind == "unconfirmed") return 1;
    if (kind == "calibrationMark") return 2;
    if (kind == "calibration" || kind == "calibrationRevision") return 3;
    return 4;
}

// A row of a composite's result (its kind is the pipe's word, not the calibration's). A row of the kept kinds goes to its place among
// them; when the list is full, the last row that may be dropped makes room for it. The notice of a hold is never that row (#304): a
// composite and its notice can fill the list (AppendHoldNotice of wpd_camera_agent_v3_capture.hpp), and the row of the mark comes after
// them. Any other row goes at the end while there is room.
// True when the row was placed; false when the sentence was refused by the pipe's rules or the list had no room for it.
inline bool AddResultRow(WpdAgentV3Result& result, std::string_view kind, std::string text) {
    auto fitted = wpd_agent_still_capture_detail::FitPipeTextOrEmpty(std::move(text));
    if (fitted.empty()) return false;
    const int rank = ResultRowRank(kind);
    if (rank == 4) {
        if (result.rows.size() >= kWpdAgentV3MaxRows) return false;
        result.rows.push_back({std::string(kind), std::move(fitted)});
        return true;
    }
    if (result.rows.size() >= kWpdAgentV3MaxRows) {
        const auto droppable = std::find_if(result.rows.rbegin(), result.rows.rend(),
            [](const WpdAgentV3Row& row) { return ResultRowRank(row.kind) == 4 && row.kind != "holdNotice"; });
        if (droppable == result.rows.rend()) return false;
        result.rows.erase(std::next(droppable).base());
    }
    const auto place = std::find_if(result.rows.begin(), result.rows.end(),
        [rank](const WpdAgentV3Row& row) { return ResultRowRank(row.kind) > rank; });
    result.rows.insert(place, WpdAgentV3Row{std::string(kind), std::move(fitted)});
    return true;
}

// ---- A composite made while the calibration in force was unchecked (ADR-0048, using it in the camera app, 4) ----
// The development window says it on the row of the result, in the capture's record (events.jsonl: the state ComposedOnUncheckedCalibration with
// the state's code) and in the log; the camera program says it in the same three places, with the same judgement: a composite was made, and the
// mark fixed when the composing began is on the side of "unchecked" (RecalibrationComposedOnUncheckedRow gives its sentence).
inline constexpr std::string_view kComposedOnUncheckedRecordStem = "composed-on-unchecked-calibration";

// The record: one file in the folder `state` of the capture's run, with the window's state and code.
[[nodiscard]] inline std::string ComposedOnUncheckedRecordText(RecalibrationMarkState mark) {
    return "{\"state\":\"ComposedOnUncheckedCalibration\",\"errorDetail\":\"" + std::string(RecalibrationMarkStateCode(mark)) + "\"}\n";
}

// True: the composite in `result` carries the mark, and its row was given (when the list had room for it).
[[nodiscard]] inline bool AddComposedOnUncheckedRow(WpdAgentV3Result& result, RecalibrationMarkState mark) {
    if (result.kind != WpdAgentV3ResultKind::Composite) return false;
    const auto row = RecalibrationComposedOnUncheckedRow(mark);
    if (!row) return false;
    AddResultRow(result, "calibrationMark", *row);
    return true;
}

// Writes the record in the run, once (the store refuses a name that is there). False when it could not be written; nothing is thrown.
[[nodiscard]] inline bool WriteComposedOnUncheckedRecord(const record_store::RecordRun& run, RecalibrationMarkState mark) noexcept {
    try {
        const auto stem = record_store::SafeName::Check(kComposedOnUncheckedRecordStem);
        if (!stem) return false;
        const auto text = ComposedOnUncheckedRecordText(mark);
        record_store::CreateRunPart(run, record_store::RunPart::state);
        record_store::WriteRunFileExclusive(run, record_store::RunPart::state, std::nullopt, *stem, record_store::FileSuffix::json,
            std::vector<unsigned char>(text.begin(), text.end()));
        return true;
    } catch (...) {
        return false;
    }
}

// The mark that the composite after a decision carries, judged by the condition that the composite was made with (decided on the worker,
// before the record is written). The mark read after the revision was written belongs to that revision; it is used only when the composite
// was made with that revision. When the revision that was written could not be read again (no reader, an empty answer or a throw), the
// composite is made with the condition of the shot, and when what was read is not the revision that was written, the mark read after the
// write is not the mark of the composite's condition: both are `unknown`, on the side of "unchecked".
// When nothing was written, the composite is made with the condition in force when the composing began (`used`), or with the shot's own
// condition (`shot_condition_sha256`) when that could not be read. The mark read stands only when it is known to belong to the condition
// the composite is made with: `mark_condition_sha256` is the condition that the mark was read for, which the desk keeps with the mark
// (WpdAgentRecalibrationDesk::RefreshMark; for the composite, the one it held when the composing began). A revision in force that is another one than the
// shot's (written by another tool while the result was on the screen) has a mark that this desk did not read; a mark whose condition is not
// the one that the composite is made with, or not known, is not its mark either: all of these are `unknown`, on the side of "unchecked".
struct DecidedComposeMark {
    RecalibrationMarkState mark{RecalibrationMarkState::unknown};
    // false: the condition in force could not be read (when a revision was written: that revision could not be read again). The composite
    // is then made with the condition of the shot.
    bool condition_reread{true};
    bool revision_matches{true};     // false: the mark read is not known to belong to the condition that the composite is made with
};

[[nodiscard]] inline DecidedComposeMark DecidedComposeMarkOf(RecalibrationMarkState mark_read, bool use_written,
    const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>& used, std::string_view written_revision_sha256,
    std::string_view shot_condition_sha256 = {}, std::string_view mark_condition_sha256 = {}) {
    DecidedComposeMark decided;
    decided.mark = mark_read;
    if (!use_written) {
        decided.condition_reread = used.has_value();
        if (used && !shot_condition_sha256.empty() && used->file_sha256 != shot_condition_sha256) {
            decided.mark = RecalibrationMarkState::unknown;
            decided.revision_matches = false;
            return decided;
        }
        // The condition that the composite is made with: the one read, else the shot's own. The mark read is its mark only when it is known
        // for that same condition; with nothing to compare (no condition named on either side) it is not known, and that is `unknown`.
        const std::string_view made_with = used ? std::string_view(used->file_sha256) : shot_condition_sha256;
        if (made_with.empty() || mark_condition_sha256.empty() || mark_condition_sha256 != made_with) {
            decided.mark = RecalibrationMarkState::unknown;
            decided.revision_matches = false;
        }
        return decided;
    }
    if (!used) {
        decided.mark = RecalibrationMarkState::unknown;
        decided.condition_reread = false;
        decided.revision_matches = false;
        return decided;
    }
    if (written_revision_sha256.empty() || used->file_sha256 != written_revision_sha256) {
        decided.mark = RecalibrationMarkState::unknown;
        decided.revision_matches = false;
    }
    return decided;
}

// An outcome that the job did not make (it could not start, or its pairs were not all verified): unusable, with the finding `job-failed`.
[[nodiscard]] inline RecalibrationJobOutcome FailedOutcome(const std::string& pair_id) {
    RecalibrationJobOutcome outcome;
    outcome.pair_id = pair_id;
    outcome.verdict = RecalibrationVerdict::unusable;
    outcome.findings = {{FindingClass::rejected, "job-failed", ""}};
    outcome.screen_lines = RecalibrationScreenLines(outcome.verdict, outcome.findings, outcome.facts);
    return outcome;
}

[[nodiscard]] inline RecalibrationCaptureEnd FlowEndOf(WpdAgentCalibrationShotEnd end) {
    switch (end) {
    case WpdAgentCalibrationShotEnd::complete: return RecalibrationCaptureEnd::complete;
    case WpdAgentCalibrationShotEnd::stopped_after_originals: return RecalibrationCaptureEnd::stopped_after_originals;
    case WpdAgentCalibrationShotEnd::failed: return RecalibrationCaptureEnd::failed;
    }
    return RecalibrationCaptureEnd::failed;
}

[[nodiscard]] inline std::string RunIdOf(const record_store::RecordRun& run) {
    return run.Path().filename().string();
}

// What the job's sink was asked that the state needs: the folder of the sample and the bytes of the seam crops (their SHA-256 and size).
// Everything is passed on to the sink as it is.
class ObservingRecordSink final : public RecalibrationRecordSink {
public:
    ObservingRecordSink(RecalibrationRecordSink& inner, a0::m2::experimental::FixedCompositeSha256 hash)
        : inner_(inner), hash_(std::move(hash)) {}
    bool CreateStaging() override { return inner_.CreateStaging(); }
    void WriteRecord(std::string_view name, const std::vector<std::uint8_t>& bytes) override {
        inner_.WriteRecord(name, bytes);
        if (name == kRecalibrationSeamCropsName && !bytes.empty() && bytes.size() <= kWpdAgentV3MaxCounter) {
            try {
                crops_ = WpdAgentV3CalibrationImage{WpdAgentV3ImagePart::SeamCrops,
                    hash_(std::vector<unsigned char>(bytes.begin(), bytes.end())), static_cast<std::uint32_t>(bytes.size())};
            } catch (...) {
                crops_.reset();
            }
        }
    }
    std::optional<RecalibrationSampleOriginals> SampleOriginals(const std::filesystem::path& original_a,
        const std::filesystem::path& original_b) override {
        return inner_.SampleOriginals(original_a, original_b);
    }
    std::filesystem::path SampleReviewFolder() override {
        sample_folder_ = inner_.SampleReviewFolder();
        return sample_folder_;
    }
    void Log(std::string line) override { inner_.Log(std::move(line)); }

    [[nodiscard]] const std::optional<WpdAgentV3CalibrationImage>& Crops() const noexcept { return crops_; }
    [[nodiscard]] const std::filesystem::path& SampleFolder() const noexcept { return sample_folder_; }

private:
    RecalibrationRecordSink& inner_;
    a0::m2::experimental::FixedCompositeSha256 hash_;
    std::optional<WpdAgentV3CalibrationImage> crops_;
    std::filesystem::path sample_folder_;
};

// The sample composite that the review writer made in the sink's folder: its SHA-256 and size, read through the writer's own verified reader.
[[nodiscard]] inline std::optional<WpdAgentV3CalibrationImage> SampleImageOf(const std::filesystem::path& folder, const std::string& pair_id) {
    if (folder.empty()) return std::nullopt;
    try {
        const auto saved = a0::m2::experimental::LoadSavedStillReview(folder / "uncalibrated-review.json");
        if (saved.pair_id != pair_id || saved.jpeg_bytes < 1 || saved.jpeg_bytes > kWpdAgentV3MaxCounter || saved.jpeg_sha256.size() != 64)
            return std::nullopt;
        return WpdAgentV3CalibrationImage{WpdAgentV3ImagePart::Sample, saved.jpeg_sha256, static_cast<std::uint32_t>(saved.jpeg_bytes)};
    } catch (...) {
        return std::nullopt;
    }
}

// What the job's stages say while it runs (written by the worker, read by the state).
struct JobProgress {
    std::mutex mutex;
    std::optional<RecalibrationStage> stage;
    std::chrono::steady_clock::time_point began{std::chrono::steady_clock::now()};
    std::chrono::steady_clock::time_point stage_began{std::chrono::steady_clock::now()};
};

} // namespace wpd_agent_recalibration_desk_detail

class WpdAgentRecalibrationDesk final {
public:
    explicit WpdAgentRecalibrationDesk(WpdAgentRecalibrationBoundaries boundaries) : boundaries_(std::move(boundaries)) {
        std::uint64_t flow_seed = 0, outcome_seed = 0;
        try {
            if (boundaries_.seed) {
                flow_seed = boundaries_.seed();
                outcome_seed = boundaries_.seed();
            } else {
                std::random_device random;
                flow_seed = (static_cast<std::uint64_t>(random()) << 32) | random();
                outcome_seed = (static_cast<std::uint64_t>(random()) << 32) | random();
            }
        } catch (...) {}
        state_ = RecalibrationFlowStart(flow_seed, outcome_seed);
        // The condition that the mark is for is not known yet: the mark is used only after a refresh names one. The name is empty, so there is
        // nothing to check the mark against (a revision in force is no revision's by this name): the read is for what is shown.
        RefreshMark({});
    }
    ~WpdAgentRecalibrationDesk() {
        RequestStop();
        try { Wait(); } catch (...) {}
    }
    WpdAgentRecalibrationDesk(const WpdAgentRecalibrationDesk&) = delete;
    WpdAgentRecalibrationDesk& operator=(const WpdAgentRecalibrationDesk&) = delete;

    // Asks the flow about a press. Changes nothing: the session begins a shot first when the step asks for one, then Adopt()s it.
    [[nodiscard]] RecalibrationFlowStep Judge(const RecalibrationFlowEvent& press, const WpdAgentRecalibrationFacts& facts) const {
        return RecalibrationFlowApply(state_, press, facts.flow);
    }

    // Takes the step and does its effects that are the desk's (keep/drop the mat pair, start or stop the job, commit, compose, discard).
    // True: the step says resume_live (the session calls ResumeLiveOnce). A refused step is taken too: the one refusal that changes the
    // state (the drawing's shot under another condition or registration) goes back to the guide and drops the mat pair.
    [[nodiscard]] bool Adopt(const RecalibrationFlowStep& step, const WpdAgentRecalibrationFacts& facts) {
        const auto before = state_;
        if (step.accepted) {
            // The rows at the head of `rows` (a refusal, a failed shot) go when the next press is taken.
            refusal_rows_.reset();
            failure_rows_.reset();
            if ((before.phase == RecalibrationPhase::guide || before.phase == RecalibrationPhase::awaiting_drawing) &&
                step.next.phase == RecalibrationPhase::idle) {
                next_notice_.clear();
                wpd_agent_recalibration_desk_detail::AddRow(next_notice_, RecalibrationRowKind::notice, RecalibrationLeftText(before.mat_held));
            }
            if (before.phase == RecalibrationPhase::result && step.next.phase == RecalibrationPhase::composing) {
                next_notice_.clear();
                wpd_agent_recalibration_desk_detail::AddRow(next_notice_, RecalibrationRowKind::notice, RecalibrationQuitText());
            }
            if (before.phase == RecalibrationPhase::idle) notice_rows_.clear();
        }
        return Take(step, facts, nullptr);
    }

    // The end of a shot (TakeCalibrationShot). Feeds capture_finished; keeps the shot as the mat pair or gives it to the job. A failed shot
    // puts its rows at the head of `rows` (warning rows: the calibration's sentence that the shot could not be taken, then the sentences of the
    // reasons that the capture's failed result gave, `shot_rows`), until flowSerial moves or the next press is taken. A shot that did not
    // fail can come with rows too (#426: the warning that it was taken with Live View stopped and closed first, so the focus may have
    // moved): they are put at the head the same way, as warning rows, without the sentence of a failed shot. The flow goes on as always.
    [[nodiscard]] bool ShotEnded(WpdAgentCalibrationShot shot, const WpdAgentRecalibrationFacts& facts,
        std::vector<WpdAgentV3Row> shot_rows = {}) {
        const bool expected = (state_.phase == RecalibrationPhase::capturing_mat && shot.purpose == WpdAgentCapturePurpose::calibration_mat) ||
            (state_.phase == RecalibrationPhase::capturing_drawing && shot.purpose == WpdAgentCapturePurpose::calibration_drawing);
        if (!expected) {
            Log("recalibration_shot_ignored=1");
            return false;
        }
        // The pair on the mat is kept with the condition and the registration it was taken under (the frozen view's), not those of now.
        auto shot_facts = facts.flow;
        shot_facts.condition_sha256 = shot.condition_sha256;
        shot_facts.registration_sha256 = shot.registration_digest;
        next_notice_.clear();
        failure_rows_.reset();
        const bool failed = shot.end == WpdAgentCalibrationShotEnd::failed;
        if (shot.end == WpdAgentCalibrationShotEnd::stopped_after_originals)
            wpd_agent_recalibration_desk_detail::AddRow(next_notice_, RecalibrationRowKind::notice, RecalibrationNotCalibratedText(false));
        const auto step = RecalibrationFlowApply(state_,
            RecalibrationFlowEvent::CaptureFinished(wpd_agent_recalibration_desk_detail::FlowEndOf(shot.end)), shot_facts);
        const bool resume = Take(step, facts, &shot);
        if (failed) {
            HeadRows rows;
            rows.flow_serial = state_.flow_serial;
            wpd_agent_recalibration_desk_detail::AddRow(rows.rows, RecalibrationRowKind::warning, RecalibrationShotFailedText());
            for (auto& row : shot_rows)
                wpd_agent_recalibration_desk_detail::AddRow(rows.rows, RecalibrationRowKind::warning, std::move(row.text));
            failure_rows_ = std::move(rows);
        } else if (!shot_rows.empty()) {
            HeadRows rows;
            rows.flow_serial = state_.flow_serial;
            for (auto& row : shot_rows)
                wpd_agent_recalibration_desk_detail::AddRow(rows.rows, RecalibrationRowKind::warning, std::move(row.text));
            if (!rows.rows.empty()) failure_rows_ = std::move(rows);
        }
        return resume;
    }

    // A Recalibration press that was refused (by the flow, or by the capture path for the shot the flow asked for): one refusal row at the
    // head of `rows` with the calibration's sentence for the shot it concerns, until flowSerial moves or the next press is taken, and the
    // flow's word in the log (the code of the answer is one of seven, so the log keeps the reason). `sentence`: what the row says when the
    // capture path gave a sentence of its own (#469); empty: the sentence of the refusal.
    void Refused(RecalibrationRefusal refusal, RecalibrationShot shot, std::string sentence = {}) {
        Log("recalibration_press_refused=" + std::string(RecalibrationRefusalCode(refusal)));
        HeadRows row;
        row.flow_serial = state_.flow_serial;
        wpd_agent_recalibration_desk_detail::AddRow(row.rows, RecalibrationRowKind::refusal,
            sentence.empty() ? wpd_agent_recalibration_pipe_detail::RefusalSentenceOf(refusal, shot) : std::move(sentence));
        refusal_rows_ = std::move(row);
    }

    // From Tick: the job, the commit and the composite (each on the desk's one worker) feed job_finished, committed and composed. The pair
    // on the mat that was taken under another condition or registration than now's is dropped (the flow goes back to the guide).
    [[nodiscard]] WpdAgentRecalibrationTick Advance(const WpdAgentRecalibrationFacts& facts) {
        WpdAgentRecalibrationTick tick;
        if (state_.phase == RecalibrationPhase::awaiting_drawing && state_.mat_held && facts.flow.condition_available &&
            !facts.flow.registration_sha256.empty() && (facts.flow.condition_sha256 != state_.mat_condition_sha256 ||
            facts.flow.registration_sha256 != state_.mat_registration_sha256)) {
            Log("recalibration_mat_pair_outdated=1");
            tick.resume_live = Take(RecalibrationFlowApply(state_, RecalibrationFlowEvent::MatPairOutdated(), facts.flow), facts, nullptr);
        }
        if (!worker_.valid() || worker_.wait_for(std::chrono::seconds{0}) != std::future_status::ready) return tick;
        Work work;
        try {
            work = worker_.get();
        } catch (...) {
            work.kind = pending_work_;
        }
        switch (work.kind) {
        case WorkKind::job: tick.resume_live = JobEnded(std::move(work), facts) || tick.resume_live; break;
        case WorkKind::commit: {
            const bool written = work.confirm && work.confirm->written;
            tick.condition_may_be_written =
                written || !work.confirm || !wpd_agent_recalibration_desk_detail::StoppedBeforeWriting(work.confirm->reason);
            if (work.confirm) {
                for (const auto& line : work.confirm->log_lines) Log(line);
            } else {
                Log("recalibration_confirmed=0 reason=write-failed");
            }
            next_notice_.clear();
            written_revision_sha256_.clear();
            written_sequence_ = 0;
            if (written) {
                // The revision that was written: the composite of the decision carries the mark read below only when it is made with it.
                written_revision_sha256_ = work.confirm->revision_sha256;
                written_sequence_ = work.confirm->sequence;
                // The mark is read again after a revision was written: the composite of the decision says how the new one was checked.
                // The mark read now is the written revision's, and the desk keeps it with that revision, whatever the session has read. No
                // check against the revision in force is needed here: the revision was written by this confirmation and read again by it, and
                // this is the revision that the mark of the confirmation (just written beside it) is of.
                RefreshMark(written_revision_sha256_);
                tick.condition_written = true;
                for (auto& line : RecalibrationConfirmedLines(work.confirm->sequence, work.confirm->unverified ? state_.unverified_kind :
                         RecalibrationUnverifiedKind::none))
                    wpd_agent_recalibration_desk_detail::AddRow(next_notice_, RecalibrationRowKind::notice, std::move(line));
            } else {
                wpd_agent_recalibration_desk_detail::AddRow(next_notice_, RecalibrationRowKind::notice,
                    work.confirm ? work.confirm->message : RecalibrationNotConfirmedText("write-failed"));
            }
            tick.resume_live = Take(RecalibrationFlowApply(state_, RecalibrationFlowEvent::Committed(written), facts.flow), facts, nullptr) ||
                tick.resume_live;
            break;
        }
        case WorkKind::compose: {
            if (work.composed) {
                auto result = std::move(*work.composed);
                if (compose_purpose_ == WpdAgentCapturePurpose::calibration_drawing)
                    wpd_agent_recalibration_desk_detail::AddResultRow(result, "calibration", RecalibrationNotCalibratedText(false));
                // The revision was written but could not be read again: the composite was made with the condition of the shot, and the
                // row says so instead of the line of the revision. When nothing was written the notice below is the row; the condition
                // that could not be read is said by the log and by the mark (unknown) alone, and no sentence names a revision.
                else if (!work.condition_reread && work.after_writing)
                    wpd_agent_recalibration_desk_detail::AddResultRow(result, "calibration",
                        RecalibrationComposedOnEarlierConditionText(written_sequence_));
                // The composite after a decision says which decision it follows: the first line of the notice that the decision left (the
                // revision that was written, or that nothing was written). No sentence is made here.
                else if (!next_notice_.empty())
                    wpd_agent_recalibration_desk_detail::AddResultRow(result, "calibration", next_notice_.front().text);
                // A composite made with a revision that is not the one the flow went by (another tool wrote a revision while the result was on
                // the screen, or the read-back of the confirmation failed after its revision was placed) says which revision it was made with.
                if (work.revision_row) {
                    const bool added =
                        wpd_agent_recalibration_desk_detail::AddResultRow(result, "calibrationRevision", std::move(*work.revision_row));
                    Log(added ? "recalibration_decided_composite composed_on_another_revision=1"
                              : "recalibration_decided_composite composed_on_another_revision=1 row_added=0");
                }
                // Only a composite that was made carries the mark (the window's judgement), judged by the condition it was made with; the
                // worker wrote its record in the run.
                if (wpd_agent_recalibration_desk_detail::AddComposedOnUncheckedRow(result, work.mark)) {
                    Log("recalibration_decided_composite composed_on_unchecked=1 mark_state=" + std::string(RecalibrationMarkStateCode(work.mark)) +
                        " camera_operations=0");
                    if (!work.mark_recorded) Log("recalibration_decided_composite composed_on_unchecked_record=0");
                }
                tick.composed.emplace(std::move(result), compose_purpose_);
                tick.seam_view = std::move(work.seam_view);
                tick.remake = std::move(work.remake);
                tick.condition_in_force_sha256 = std::move(work.condition_in_force_sha256);
            }
            if (!work.condition_reread) Log("recalibration_decided_composite condition_reread=0");
            else if (!work.revision_matches) Log("recalibration_decided_composite condition_revision_matches=0");
            tick.resume_live = Take(RecalibrationFlowApply(state_, RecalibrationFlowEvent::Composed(), facts.flow), facts, nullptr) ||
                tick.resume_live;
            break;
        }
        }
        return tick;
    }

    // `calibration` of the state. Every sentence from recalibration_text.hpp; the desk makes none.
    [[nodiscard]] WpdAgentV3Calibration StateOf(const WpdAgentRecalibrationFacts& facts) const {
        namespace names = wpd_agent_recalibration_pipe_detail;
        using wpd_agent_recalibration_desk_detail::AddRow;
        WpdAgentV3Calibration calibration;
        calibration.phase = names::PipePhaseOf(state_.phase);
        calibration.flow_serial = state_.flow_serial;
        calibration.entry_rows = EntryRows(facts);
        calibration.rows = WithHeadRows(RowsOf(facts));
        calibration.busy = RecalibrationBusy(state_.phase);
        for (const auto& choice : RecalibrationChoicesOf(state_, facts.flow)) {
            const auto action = names::PipeActionOf(choice.action);
            if (!action) continue;
            WpdAgentV3CalibrationChoice pipe;
            pipe.action = *action;
            pipe.label = std::string(RecalibrationActionLabel(choice.action).value_or(std::string_view{}));
            pipe.enabled = choice.enabled;
            pipe.safe = choice.safe;
            if (!choice.enabled) {
                const auto shot = choice.action == RecalibrationAction::shoot_drawing ? RecalibrationShot::drawing : RecalibrationShot::mat;
                pipe.reason = wpd_agent_still_capture_detail::FitPipeTextOrEmpty(names::RefusalSentenceOf(choice.refusal, shot));
                // A disabled choice always says why: a sentence the rules refuse falls back to the sentence of the press's own refusal.
                if (pipe.reason.empty()) pipe.reason = RecalibrationPressRefusalText("busy").value_or(std::string{});
            }
            calibration.choices.push_back(std::move(pipe));
        }
        if (state_.phase == RecalibrationPhase::result || state_.phase == RecalibrationPhase::committing) calibration.outcome = OutcomeOf();
        calibration.in_force = InForceOf(facts);
        return calibration;
    }

    [[nodiscard]] RecalibrationPhase Phase() const noexcept { return state_.phase; }
    // The decided composite (or the stopped drawing pair) is being made.
    [[nodiscard]] bool Composing() const noexcept { return state_.phase == RecalibrationPhase::composing; }
    // The purpose of the composite that is being made (calibration_decided, or calibration_drawing for a stopped drawing pair).
    [[nodiscard]] WpdAgentCapturePurpose ComposingPurpose() const noexcept { return compose_purpose_; }
    [[nodiscard]] RecalibrationMarkState MarkInForce() const noexcept { return mark_; }
    // The condition that the mark in force was read for (empty: not known). It is kept with the mark and changes only with it.
    [[nodiscard]] const std::string& MarkConditionSha256() const noexcept { return mark_condition_sha256_; }
    // Reads the mark and keeps it with the revision `condition_sha256` that it is the mark of (empty: not known, and then the mark stands for no
    // composite). The mark that the reader gives is the one of the revision in force now, so the caller must know that the revision in force
    // is the one it names. Two callers know it: the desk when it is made (the name is empty, nothing is checked against it: the read is for what
    // is shown), and the desk after a confirmation wrote a revision (the revision was written and read again by that confirmation; the mark is
    // the one it just wrote beside it). The condition that the live session read is not known in force, and goes through RefreshMarkOfSession.
    // The mark and its condition are set together, so that a composite never takes the mark of one revision for another.
    void RefreshMark(std::string_view condition_sha256) {
        mark_ = RecalibrationMarkState::unknown;
        mark_condition_sha256_.assign(condition_sha256);
        mark_verified_ = !condition_sha256.empty();
        if (!boundaries_.read_mark) return;
        try { mark_ = boundaries_.read_mark(); }
        catch (...) { mark_ = RecalibrationMarkState::unknown; }
    }
    // The same for the condition that the live session read (the facts' condition, when it changed since the last facts). Another tool may have
    // written a revision since the session read its condition, and the reader of the mark gives the mark of the revision in force, so the
    // revision in force is read first: when it is the session's, the mark is the session's (RefreshMark). When it is another one, or cannot be
    // read, the mark is `unknown` and the name stays the session's: the mark of the revision that the session reads is not known, and a pair
    // capture reads the revision in force again (MarkForPair) instead of taking this for its mark. A name that is already the one of a mark
    // that was read for it is left as it is (the confirmation wrote it: the session read it after the Live restart that followed).
    void RefreshMarkOfSession(std::string_view session_condition_sha256) {
        if (session_condition_sha256.empty()) {
            RefreshMark(session_condition_sha256);
            return;
        }
        if (mark_verified_ && session_condition_sha256 == mark_condition_sha256_) return;
        if (ConditionInForceSha256() == session_condition_sha256) {
            RefreshMark(session_condition_sha256);
            return;
        }
        mark_ = RecalibrationMarkState::unknown;
        mark_condition_sha256_.assign(session_condition_sha256);
        mark_verified_ = false;
    }
    // The mark that a pair capture pressed now carries (the window's RecalibrationComposeMarkOfWindow, which does the same: the mark that its
    // session read for the condition that the session reads, `unknown` when the mark is not that condition's, no mark when the session has no
    // condition v3). `session_condition_sha256` is the condition that the live session draws the capture with (the frozen view of the pair
    // capture is a copy of it): the composite is made with that condition, so its mark is that condition's mark, and nothing else's.
    //  - empty: no condition v3 is drawn (no registered composite is made); no mark, as the window's none.
    //  - the one the mark was read for (and known to be that revision's): that mark, with no read at all.
    //  - another one: the revision in force is read, once. When it is the session's, its mark is read for it and kept (the next press reads
    //    nothing). When it is another revision (a tool wrote it after the session read its condition, so the mark of the session's condition
    //    is not read), or cannot be read, the answer is `unknown`, on the side of "unchecked", and the desk keeps what it had: a mark that was
    //    read for another condition is never the session's mark, and nor is the condition that the session last gave to `calibration`.
    [[nodiscard]] std::optional<RecalibrationMarkState> MarkForPair(std::string_view session_condition_sha256) {
        if (session_condition_sha256.empty()) return std::nullopt;
        if (mark_verified_ && session_condition_sha256 == mark_condition_sha256_) return mark_;
        if (ConditionInForceSha256() != session_condition_sha256) return RecalibrationMarkState::unknown;
        RefreshMark(session_condition_sha256);
        return mark_;
    }
    // The Agent ends: asks the job to stop.
    void RequestStop() noexcept { stop_.request_stop(); }
    // StopAndClose: the worker ends before the stage 3 session closes.
    void Wait() {
        if (worker_.valid()) worker_.wait();
    }

private:
    // The SHA-256 of the revision in force in the settings now, read by the reader that the decided composite uses. Empty: it could not be read
    // (no reader, nothing there, a revision the reader refuses, or a throw): then nothing is known about it.
    [[nodiscard]] std::string ConditionInForceSha256() const {
        if (!boundaries_.read_condition) return {};
        try {
            const auto loaded = boundaries_.read_condition();
            if (loaded) return loaded->file_sha256;
        } catch (...) {}
        return {};
    }

    enum class WorkKind { job, commit, compose };
    struct Work {
        WorkKind kind{WorkKind::job};
        std::optional<RecalibrationJobOutcome> outcome;
        std::vector<WpdAgentV3CalibrationImage> images;
        std::optional<RecalibrationConfirmResult> confirm;
        std::optional<WpdAgentV3Result> composed;
        std::optional<WpdAgentV3SeamView> seam_view;
        std::optional<WpdAgentRemakeBasis> remake;   // (#471) of `composed`, handed on to the session and not read here
        std::string condition_in_force_sha256;       // (#471) of the condition read for the compose (empty: none was read)
        bool mark_recorded{};   // the record of a composite made on an unchecked calibration was written in the run
        // The composite's mark, judged on the worker by the condition it was made with (DecidedComposeMarkOf), and what was found.
        RecalibrationMarkState mark{RecalibrationMarkState::unknown};
        bool condition_reread{true};
        bool revision_matches{true};
        bool after_writing{};   // the composite follows a revision that was written (the sentence of its row says which one)
        // The sentence that says which revision a composite was made with, when that is not the one the flow went by (made on the worker).
        std::optional<std::string> revision_row;
        // The revision of the job's candidate is a v4 record and the chain has none yet (#464 H-4), judged on the worker.
        bool first_new_format{};
    };

    void Log(std::string_view line) const {
        if (!boundaries_.log) return;
        try { boundaries_.log(wpd_agent_recalibration_desk_detail::TagHashes(line)); }
        catch (...) {}
    }

    std::string UtcNow() const {
        try { return boundaries_.utc_now ? boundaries_.utc_now() : std::string{}; }
        catch (...) { return {}; }
    }

    template<class Run>
    void StartWorker(WorkKind kind, Run run) {
        pending_work_ = kind;
        auto low_priority = boundaries_.low_priority;
        worker_ = std::async(std::launch::async, [kind, run = std::move(run), low_priority = std::move(low_priority)]() mutable {
            Work work;
            work.kind = kind;
            const std::function<void()> body = [&] { run(work); };
            try {
                if (low_priority) low_priority(body);
                else body();
            } catch (...) {}
            return work;
        });
    }

    // Takes a step of the flow and does its effects in the flow's order: the mat pair first, then the rest. `shot` is the shot that just
    // ended (ShotEnded only). True when the step, or a step it led to at once, said resume_live.
    bool Take(const RecalibrationFlowStep& step, const WpdAgentRecalibrationFacts& facts, const WpdAgentCalibrationShot* shot) {
        const auto before = state_.phase;
        state_ = step.next;
        if (state_.phase != before) Log("recalibration_phase=" + std::string(RecalibrationPhaseCode(state_.phase)));
        const auto& effects = step.effects;
        bool resume = effects.resume_live;
        if (effects.drop_mat_pair) mat_shot_.reset();
        if (effects.keep_mat_pair && shot) {
            mat_shot_ = *shot;
            mat_measured_utc_ = shot_requested_utc_;
        }
        if (effects.request_capture) shot_requested_utc_ = UtcNow();
        if (effects.request_stop) stop_.request_stop();
        if (effects.discard_outcome) ForgetOutcome();
        if (state_.phase == RecalibrationPhase::idle || state_.phase == RecalibrationPhase::guide) {
            ForgetOutcome();
            if (!effects.compose_pair) drawing_shot_.reset();
        }
        if (state_.phase == RecalibrationPhase::idle && before != RecalibrationPhase::idle) {
            notice_rows_ = std::move(next_notice_);
            next_notice_.clear();
        }
        if (effects.start_job && shot) resume = StartJob(*shot, effects.job_uses_mat_pair, facts) || resume;
        if (effects.commit) resume = StartCommit(effects.acknowledge_unverified, facts) || resume;
        if (effects.compose_pair) {
            if (shot) drawing_shot_ = *shot;
            resume = StartCompose(shot ? WpdAgentCapturePurpose::calibration_drawing : WpdAgentCapturePurpose::calibration_decided,
                facts) || resume;
        }
        return resume;
    }

    void ForgetOutcome() {
        outcome_.reset();
        outcome_images_.clear();
        first_new_format_ = false;
    }

    // L1: the job starts only when the SHA-256 of the two pairs that the capture verified are all there.
    bool StartJob(const WpdAgentCalibrationShot& drawing, bool uses_mat, const WpdAgentRecalibrationFacts& facts) {
        namespace detail = wpd_agent_recalibration_desk_detail;
        drawing_shot_ = drawing;
        drawing_measured_utc_ = shot_requested_utc_;
        std::optional<WpdAgentCalibrationShot> mat;
        if (uses_mat) {
            mat = std::move(mat_shot_);
            mat_shot_.reset();
        }
        const auto verified = [](const WpdAgentCalibrationShot& pair) {
            return pair.run && std::ranges::all_of(pair.originals, [](const WpdAgentVerifiedOriginal& original) {
                return !original.sha256.empty() && !original.path.empty();
            });
        };
        const std::string pair_id = drawing.run ? detail::RunIdOf(*drawing.run) : std::string{};
        mat_registration_ = mat ? mat->registration_digest : std::string{};
        std::unique_ptr<RecalibrationRecordSink> sink;
        if (WpdAgentRecalibrationConnected(boundaries_) && verified(drawing) && (!uses_mat || (mat && verified(*mat)))) {
            try { sink = boundaries_.job_sink(*drawing.run); }
            catch (...) { sink.reset(); }
        }
        if (!sink) {
            Log("recalibration_job_started=0");
            Work work;
            work.kind = WorkKind::job;
            work.outcome = detail::FailedOutcome(pair_id);
            return JobEnded(std::move(work), facts);
        }
        RecalibrationJobRequest request;
        request.original_a = drawing.originals[0].path;
        request.original_b = drawing.originals[1].path;
        request.sha_a = drawing.originals[0].sha256;
        request.sha_b = drawing.originals[1].sha256;
        request.pair_id = pair_id;
        request.measured_at_utc = drawing_measured_utc_;
        // The placement of the two cameras that each pair was taken with (fixed when its view froze): the job refuses a pair on the mat that
        // was taken with another placement than the drawing's, and makes the provisional parent from the drawing's.
        if (drawing.setup.composite_placement) request.rig_layout = drawing.setup.composite_placement->placement;
        if (mat && mat->setup.composite_placement) request.rig_layout_at_mat = mat->setup.composite_placement->placement;
        if (mat) {
            RecalibrationMatPair pair;
            pair.original_a = mat->originals[0].path;
            pair.original_b = mat->originals[1].path;
            pair.sha_a = mat->originals[0].sha256;
            pair.sha_b = mat->originals[1].sha256;
            pair.pair_id = detail::RunIdOf(*mat->run);
            pair.measured_at_utc = mat_measured_utc_;
            request.mat_pair = std::move(pair);
        }
        request.settings_folder = boundaries_.settings_read_folder;
        request.staging_folder = drawing.run->Path() / "recalibration";
        request.hash = boundaries_.hash;
        request.live_view_stopped = facts.sessions_closed;
        stop_ = std::stop_source{};
        request.stop = stop_.get_token();
        request.thread_count = boundaries_.thread_count;
        request.now = std::chrono::system_clock::now();
        progress_ = std::make_shared<detail::JobProgress>();
        request.on_stage = [progress = progress_](RecalibrationStage stage, double) {
            std::lock_guard lock(progress->mutex);
            progress->stage = stage;
            progress->stage_began = std::chrono::steady_clock::now();
        };
        request.computation = boundaries_.computation;
        Log("recalibration_job_started=1 mat_pair=" + std::string(mat ? "1" : "0"));
        StartWorker(WorkKind::job, [request = std::move(request), sink = std::shared_ptr<RecalibrationRecordSink>(std::move(sink)),
            hash = boundaries_.hash, pair_id](Work& work) {
            detail::ObservingRecordSink observing(*sink, hash);
            try {
                work.outcome = RunRecalibrationJobCore(request, observing);
            } catch (...) {
                work.outcome = detail::FailedOutcome(pair_id);
            }
            // Read on the worker (it reads the chain of revisions): whether the revision to be written is the first of the new format.
            if (work.outcome->candidate)
                work.first_new_format = detail::WritesFirstNewFormatRevision(work.outcome->candidate->text, request.settings_folder, request.hash);
            if (const auto sample = detail::SampleImageOf(observing.SampleFolder(), work.outcome->pair_id))
                work.images.push_back(*sample);
            if (observing.Crops()) work.images.push_back(*observing.Crops());
        });
        return false;
    }

    // The end of the job: the outcome is kept for the screen and the confirmation. An outcome that may be used but whose sample cannot be shown
    // is not offered (the person decides on the sample).
    bool JobEnded(Work work, const WpdAgentRecalibrationFacts& facts) {
        namespace detail = wpd_agent_recalibration_desk_detail;
        auto outcome = work.outcome ? std::move(*work.outcome) : detail::FailedOutcome(drawing_shot_ && drawing_shot_->run ?
            detail::RunIdOf(*drawing_shot_->run) : std::string{});
        for (const auto& line : outcome.log_lines) Log(line);
        const bool has_sample = std::ranges::any_of(work.images, [](const WpdAgentV3CalibrationImage& image) {
            return image.part == WpdAgentV3ImagePart::Sample;
        });
        if (outcome.verdict != RecalibrationVerdict::unusable && !has_sample) {
            outcome.verdict = RecalibrationVerdict::unusable;
            outcome.ready = false;
            outcome.findings.push_back({FindingClass::rejected, "sample-failed", ""});
            outcome.screen_lines = RecalibrationScreenLines(outcome.verdict, outcome.findings, outcome.facts);
        }
        const auto verdict = outcome.verdict;
        const auto kind = RecalibrationUnverifiedKindOf(verdict, outcome.findings);
        if (state_.abort_requested) {
            next_notice_.clear();
            detail::AddRow(next_notice_, RecalibrationRowKind::notice, RecalibrationAbortedText());
        }
        outcome_ = std::move(outcome);
        outcome_images_ = std::move(work.images);
        first_new_format_ = work.first_new_format;
        Log("recalibration_job_finished=1 verdict=" + std::string(RecalibrationVerdictCode(verdict)));
        return Take(RecalibrationFlowApply(state_, RecalibrationFlowEvent::JobFinished(verdict, kind), facts.flow), facts, nullptr);
    }

    // The checks of a confirmation that the core does not make: both sessions closed, and the registration of the cameras the same as when
    // the two pairs were taken. Either failing, nothing is written (Committed(false)).
    bool StartCommit(bool acknowledge_unverified, const WpdAgentRecalibrationFacts& facts) {
        const bool same_registration = drawing_shot_ && !facts.flow.registration_sha256.empty() &&
            facts.flow.registration_sha256 == drawing_shot_->registration_digest &&
            (mat_registration_.empty() || facts.flow.registration_sha256 == mat_registration_);
        std::unique_ptr<RecalibrationConfirmSink> sink;
        const char* refused = !facts.sessions_closed ? "sessions-open" : !same_registration ? "registration-changed" :
            (!outcome_ || !outcome_->candidate || !drawing_shot_->run) ? "not-usable" : nullptr;
        if (!refused) {
            try { sink = boundaries_.confirm_sink(*drawing_shot_->run, outcome_->candidate->condition.source.profile_file_sha256); }
            catch (...) { sink.reset(); }
            if (!sink) refused = "write-failed";
        }
        if (refused) {
            Log("recalibration_confirmed=0 reason=" + std::string(refused));
            next_notice_.clear();
            wpd_agent_recalibration_desk_detail::AddRow(next_notice_, RecalibrationRowKind::notice,
                RecalibrationNotConfirmedText(std::string_view(refused) == "registration-changed" ? "condition-changed" : "write-failed"));
            return Take(RecalibrationFlowApply(state_, RecalibrationFlowEvent::Committed(false), facts.flow), facts, nullptr);
        }
        // The outcome stays as it is while the worker reads it: nothing changes it in the stage committing.
        // The placement cannot change while a calibration is open (the press that changes it is refused in every phase), so the placement of
        // the drawing's shot is the placement now.
        std::optional<a0::m2::experimental::RigPlacement> rig_now;
        if (drawing_shot_ && drawing_shot_->setup.composite_placement) rig_now = drawing_shot_->setup.composite_placement->placement;
        StartWorker(WorkKind::commit, [outcome = &*outcome_, hash = boundaries_.hash, acknowledge_unverified, rig_now,
            sink = std::shared_ptr<RecalibrationConfirmSink>(std::move(sink))](Work& work) {
            RecalibrationConfirmOptions options;
            options.acknowledge_unverified = acknowledge_unverified;
            options.rig_layout_now = rig_now;
            work.confirm = RunRecalibrationConfirmCore(*outcome, hash, options, RecalibrationMarkWrite::keep, *sink);
        });
        return false;
    }

    // The composite of the drawing's pair: with the condition in force when the composing starts, whichever way the person decided (the
    // development window reads the settings folder then too). When nothing could be read, with the frozen view of the shot.
    bool StartCompose(WpdAgentCapturePurpose purpose, const WpdAgentRecalibrationFacts& facts) {
        compose_purpose_ = purpose;
        compose_mark_ = mark_;
        compose_mark_condition_sha256_ = mark_condition_sha256_;
        if (!drawing_shot_ || !drawing_shot_->run || drawing_shot_->end == WpdAgentCalibrationShotEnd::failed) {
            Log("recalibration_composed=0");
            return Take(RecalibrationFlowApply(state_, RecalibrationFlowEvent::Composed(), facts.flow), facts, nullptr);
        }
        const bool use_written = purpose == WpdAgentCapturePurpose::calibration_decided && state_.commit_written;
        StartWorker(WorkKind::compose, [shot = *drawing_shot_, use_written, read_condition = boundaries_.read_condition,
            deadline = WpdAgentStillClock::now() + kRecalibrationSampleWindow, mark_read = compose_mark_,
            written_revision_sha256 = written_revision_sha256_, compose_pair = boundaries_.compose_pair,
            mark_condition_sha256 = compose_mark_condition_sha256_](Work& work) {
            std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3> used;
            if (read_condition) {
                try { used = read_condition(); }
                catch (...) { used.reset(); }
            }
            // The mark is the one of the condition that the composite is made with (`used`, or the shot's own when `used` is empty), and
            // the mark read is that one only when it was read for that condition (the condition that the desk kept with the mark).
            const auto decided = wpd_agent_recalibration_desk_detail::DecidedComposeMarkOf(
                mark_read, use_written, used, written_revision_sha256, shot.condition_sha256, mark_condition_sha256);
            work.after_writing = use_written;
            work.mark = decided.mark;
            work.condition_reread = decided.condition_reread;
            work.revision_matches = decided.revision_matches;
            // The compose gives no verified_review: the decided composite is not given to the live view (ShouldApplyVerifiedReview).
            if (!compose_pair) throw std::logic_error("the desk has no compose of the drawing's pair");
            if (used) work.condition_in_force_sha256 = used->file_sha256;
            work.composed = compose_pair(shot, used, deadline, work.seam_view, work.remake);
            // The revision that the flow went by: the one it wrote, or the one the drawing's shot was taken under. A composite that was made with
            // another revision says which (the development window says it too). A composite that kept the shot's own condition (a provisional
            // shot whose calibration was not used, or a condition read for another placement) was not made with the revision read: no row.
            if (used && work.composed->kind == WpdAgentV3ResultKind::Composite && !DecidedComposeKeepsShotCondition(shot.setup, used)) {
                const std::string_view expected = use_written ? std::string_view(written_revision_sha256) : std::string_view(shot.condition_sha256);
                work.revision_row = RecalibrationDecidedRevisionRow(expected, used->file_sha256, used->condition.revision.sequence);
            }
            // The record of a composite made on an unchecked calibration, in the run of the drawing's pair (the row is given on the host thread).
            if (work.composed->kind == WpdAgentV3ResultKind::Composite && RecalibrationComposedOnUncheckedRow(work.mark) && shot.run)
                work.mark_recorded = wpd_agent_recalibration_desk_detail::WriteComposedOnUncheckedRecord(*shot.run, work.mark);
        });
        return false;
    }

    // The refusal row, then the rows of a shot (a failed one, or the warnings of one that did not fail), then `rows`. Only those made at the flowSerial that stands are shown. The limit of the
    // rows drops the rows at the end, never the ones at the head.
    std::vector<WpdAgentV3Row> WithHeadRows(std::vector<WpdAgentV3Row> rows) const {
        std::vector<WpdAgentV3Row> head;
        if (refusal_rows_ && refusal_rows_->flow_serial == state_.flow_serial)
            head.insert(head.end(), refusal_rows_->rows.begin(), refusal_rows_->rows.end());
        if (failure_rows_ && failure_rows_->flow_serial == state_.flow_serial)
            head.insert(head.end(), failure_rows_->rows.begin(), failure_rows_->rows.end());
        if (head.empty()) return rows;
        head.insert(head.end(), std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
        if (head.size() > kWpdAgentV3MaxCalibrationRows) head.resize(kWpdAgentV3MaxCalibrationRows);
        return head;
    }

    // The rows of the way in (`entryRows` of the answer to `calibration`, wpd_camera_agent_v3_calibration.hpp):
    // with a condition, when to calibrate, what not to touch and what the level will say, and the row of the hand position only while the
    // position was set by hand; without a condition, when to calibrate and the warning, and nothing that needs a condition.
    std::vector<WpdAgentV3Row> EntryRows(const WpdAgentRecalibrationFacts& facts) const {
        using wpd_agent_recalibration_desk_detail::AddRow;
        std::vector<WpdAgentV3Row> rows;
        AddRow(rows, RecalibrationRowKind::text, RecalibrationEntryWhenText());
        if (!facts.flow.condition_available) {
            AddRow(rows, RecalibrationRowKind::warning, RecalibrationNoConditionWarningText());
            return rows;
        }
        AddRow(rows, RecalibrationRowKind::text, RecalibrationEntryHandsOffText());
        AddRow(rows, RecalibrationRowKind::text, RecalibrationEntryLevelText());
        if (facts.placement_uncovered) AddRow(rows, RecalibrationRowKind::text, RecalibrationEntryUncoveredText());
        if (facts.position_set_by_hand) AddRow(rows, RecalibrationRowKind::hand_reset, RecalibrationHandResetText());
        return rows;
    }

    std::vector<WpdAgentV3Row> RowsOf(const WpdAgentRecalibrationFacts& facts) const {
        using wpd_agent_recalibration_desk_detail::AddRow;
        using K = RecalibrationRowKind;
        std::vector<WpdAgentV3Row> rows;
        switch (state_.phase) {
        case RecalibrationPhase::idle:
            return notice_rows_;
        case RecalibrationPhase::guide:
            AddRow(rows, K::head, RecalibrationMatShotGuideText());
            break;
        case RecalibrationPhase::capturing_mat:
            AddRow(rows, K::head, RecalibrationMatShotTitle());
            AddRow(rows, K::progress, RecalibrationCapturingText());
            break;
        case RecalibrationPhase::awaiting_drawing:
            AddRow(rows, K::head, RecalibrationDrawingShotGuideText());
            if (!facts.flow.live_running) AddRow(rows, K::warning, RecalibrationDrawingLiveStoppedText());
            break;
        case RecalibrationPhase::capturing_drawing:
            AddRow(rows, K::head, RecalibrationDrawingShotTitle());
            AddRow(rows, K::progress, RecalibrationCapturingText());
            break;
        case RecalibrationPhase::computing: {
            AddRow(rows, K::head, RecalibrationComputingTitle());
            AddRow(rows, K::text, RecalibrationComputingLiveStoppedText());
            if (progress_) {
                std::optional<RecalibrationStage> stage;
                std::chrono::steady_clock::time_point began, stage_began;
                {
                    std::lock_guard lock(progress_->mutex);
                    stage = progress_->stage;
                    began = progress_->began;
                    stage_began = progress_->stage_began;
                }
                const auto now = std::chrono::steady_clock::now();
                const auto seconds = [now](std::chrono::steady_clock::time_point from) {
                    return std::chrono::duration<double>(now - from).count();
                };
                if (stage) AddRow(rows, K::progress, RecalibrationStageNowText(RecalibrationStageName(*stage), seconds(stage_began)));
                AddRow(rows, K::progress, RecalibrationTotalTimeText(seconds(began)));
            }
            AddRow(rows, K::progress, RecalibrationAbortLineText(state_.abort_requested));
            break;
        }
        case RecalibrationPhase::result: {
            // The development window's lines: the same function, so a job that could not start says the same two sentences in both.
            const auto lines = outcome_ ? RecalibrationDisplayLines(*outcome_).lines :
                RecalibrationScreenLines(state_.verdict, {}, RecalibrationResultFacts{});
            for (std::size_t i = 0; i < lines.size(); ++i) AddRow(rows, i == 0 ? K::head : K::text, lines[i]);
            if (state_.verdict == RecalibrationVerdict::unusable) {
                AddRow(rows, K::text, RecalibrationUnusableNoteText());
            } else {
                if (state_.verdict == RecalibrationVerdict::usable_unverified) AddRow(rows, K::warning, RecalibrationUncheckedChoiceWarningText());
                AddRow(rows, K::warning, RecalibrationNoUndoText());
                // After the rows that were there: it only adds one, and stops and asks for nothing.
                if (first_new_format_ && outcome_ && outcome_->candidate) AddRow(rows, K::warning, RecalibrationFirstNewFormatRevisionWarningText());
            }
            break;
        }
        case RecalibrationPhase::committing:
            AddRow(rows, K::progress, RecalibrationCommittingText());
            break;
        case RecalibrationPhase::composing:
            AddRow(rows, K::progress, RecalibrationComposingText());
            if (compose_purpose_ == WpdAgentCapturePurpose::calibration_drawing) AddRow(rows, K::notice, RecalibrationNotCalibratedText(true));
            break;
        }
        // A stage that is not idle always says something (the pipe's rule); the head of the flow is the last resort.
        if (rows.empty()) AddRow(rows, K::head, RecalibrationGuideTitle());
        return rows;
    }

    WpdAgentV3CalibrationOutcome OutcomeOf() const {
        namespace names = wpd_agent_recalibration_pipe_detail;
        WpdAgentV3CalibrationOutcome outcome;
        outcome.outcome_id = state_.outcome_id;
        outcome.verdict = names::PipeVerdictOf(state_.verdict);
        outcome.unverified_kind = state_.verdict == RecalibrationVerdict::usable_unverified ?
            names::PipeUnverifiedKindOf(state_.unverified_kind) : WpdAgentV3UnverifiedKind::None;
        if (drawing_shot_ && drawing_shot_->run) outcome.run_id = wpd_agent_recalibration_desk_detail::RunIdOf(*drawing_shot_->run);
        outcome.images = outcome_images_;
        const bool sample = std::ranges::any_of(outcome.images, [](const WpdAgentV3CalibrationImage& image) {
            return image.part == WpdAgentV3ImagePart::Sample;
        });
        if (sample && outcome_) {
            const auto& display = outcome_->facts.display;
            outcome.seam_columns = WpdAgentV3SeamColumns{display.seam_column_new, display.seam_column_previous};
        }
        return outcome;
    }

    WpdAgentV3InForce InForceOf(const WpdAgentRecalibrationFacts& facts) const {
        WpdAgentV3InForce in_force;
        in_force.sequence = facts.sequence_in_force;
        if (!in_force.sequence) return in_force;   // no revision in force: notCalibrated, no chip
        in_force.mark = wpd_agent_recalibration_pipe_detail::PipeMarkOf(mark_);
        const auto chip = RecalibrationMarkChip(mark_);
        const auto row = RecalibrationMarkRow(mark_);
        // The chip and its row are fixed sentences of recalibration_text.hpp. Were one of them refused by the pipe's rules, the state would
        // break the rule of the mark and the session would answer AgentFailure: the mark is never said as checked in their place.
        if (chip) in_force.chip = *chip;
        if (row) wpd_agent_recalibration_desk_detail::AddRow(in_force.rows, RecalibrationRowKind::mark, *row);
        return in_force;
    }

    WpdAgentRecalibrationBoundaries boundaries_;
    RecalibrationFlowState state_;
    RecalibrationMarkState mark_{RecalibrationMarkState::unknown};
    std::string mark_condition_sha256_;   // the condition that `mark_` was read for (empty: not known); set only with `mark_`
    // `mark_` was read while the revision in force was known to be `mark_condition_sha256_` (the desk was told so by a confirmation that wrote
    // it, or the revision in force was read and was that one). False: the name is the session's and the revision in force was another or could
    // not be read, so the mark stands for nothing and a pair capture reads the revision in force again.
    bool mark_verified_{};
    std::optional<WpdAgentCalibrationShot> mat_shot_;
    std::optional<WpdAgentCalibrationShot> drawing_shot_;
    std::string shot_requested_utc_, mat_measured_utc_, drawing_measured_utc_, mat_registration_;
    std::optional<RecalibrationJobOutcome> outcome_;
    bool first_new_format_{false};   // the revision of outcome_'s candidate is the first of the new record format (#464 H-4)
    std::vector<WpdAgentV3CalibrationImage> outcome_images_;
    WpdAgentCapturePurpose compose_purpose_{WpdAgentCapturePurpose::calibration_decided};
    RecalibrationMarkState compose_mark_{RecalibrationMarkState::unknown};
    std::string compose_mark_condition_sha256_;   // `mark_condition_sha256_` when the composing began
    // The revision that the last confirmation wrote (its SHA-256 and number); empty and 0 when the last one wrote nothing.
    std::string written_revision_sha256_;
    std::uint32_t written_sequence_{};
    std::vector<WpdAgentV3Row> notice_rows_, next_notice_;
    // The rows at the head of `rows`, each with the flowSerial it was made at.
    struct HeadRows {
        std::uint32_t flow_serial{};
        std::vector<WpdAgentV3Row> rows;
    };
    std::optional<HeadRows> refusal_rows_;
    // The rows of the shot that ended last: those of a failed shot, or the warnings of a shot that did not fail.
    std::optional<HeadRows> failure_rows_;
    std::shared_ptr<wpd_agent_recalibration_desk_detail::JobProgress> progress_;
    std::stop_source stop_;
    WorkKind pending_work_{WorkKind::job};
    std::future<Work> worker_;
};

} // namespace a0::phase0::experimental
