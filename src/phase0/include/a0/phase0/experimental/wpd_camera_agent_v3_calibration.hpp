#pragma once

// The answer to the optional operation `calibration` of `a0.camera-agent.wpd-dual.v3` (#351, #439: the one-button recalibration of the
// operator app). Its fields are the nine of the calibration of the flow: the step, the serial of the flow, the rows of the way in and of
// the step, the busy mark, the choices, the outcome of the job, the condition in force and the suggestion. The rules are those of the
// optional parts of docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md.
//
// This header holds the types, the limits, the writer of the answer and the checks that the answer decides alone. The checks that tie the
// answer to a state (the capture, the cameras, the press table, the placement) are not here: `calibration` and `state` are read apart and
// may be read at different moments, so those checks belong to the tests of the Agent. The request side (the Recalibration press and its
// action) is in wpd_camera_agent_protocol_v3.hpp, which this header builds on and does not change.
//
// Like the v3 header, this one only reads and writes bytes. It does not know the flow: the words of the flow are in recalibration_flow.hpp,
// its sentences in recalibration_text.hpp and the mark in recalibration_mark.hpp. A value that breaks a rule is not sent: the writer throws
// instead. A sentence of the calibration never names a camera alias and is at most kWpdAgentMaxTextBytes long (IsWpdAgentV3DisplayText).

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace a0::phase0::experimental {

// The name of the answer (kWpdAgentV3ResultCalibration) is in wpd_camera_agent_protocol_v3.hpp with the success code of every operation.

// The limits of the answer.
inline constexpr std::size_t kWpdAgentV3MaxCalibrationRows = 16;      // entryRows (1 to 16), rows (0 to 16), inForce.rows, suggest.rows
inline constexpr std::size_t kWpdAgentV3MaxCalibrationChoices = 4;
inline constexpr std::size_t kWpdAgentV3MaxOutcomeImages = 2;
inline constexpr std::uint32_t kWpdAgentV3MaxSequence = 999'999;      // the revision number of the condition in force (inForce.sequence)
static_assert(kWpdAgentV3MaxCalibrationRows <= kWpdAgentV3MaxRows, "a list of rows of the calibration fits the rows of v3");
// The flow serial, the outcome id and the numbers of the Recalibration press are 1 to 2,147,483,647, the counter of v3.
static_assert(kWpdAgentV3MaxCounter == 2'147'483'647U, "the counter of the calibration is the one of the document");
static_assert(kWpdAgentV3MaxSequence <= kWpdAgentV3MaxCounter, "the revision number of the condition in force is a counter");

// The step of the flow (RecalibrationPhase, in its order).
enum class WpdAgentV3CalibrationPhase {
    Idle,
    Guide,
    CapturingMat,
    AwaitingDrawing,
    CapturingDrawing,
    Computing,
    Result,
    Committing,
    Composing,
};
enum class WpdAgentV3Verdict { Usable, UsableUnverified, Unusable };
enum class WpdAgentV3UnverifiedKind { None, Unchecked, LineNotMet };
enum class WpdAgentV3ImagePart { Sample, SeamCrops };
enum class WpdAgentV3Mark { Checked, Unchecked, LineNotMet, Unknown, NotCalibrated };

inline constexpr std::array<std::string_view, 9> kWpdAgentV3CalibrationPhaseNames{
    "idle", "guide", "capturingMat", "awaitingDrawing", "capturingDrawing", "computing", "result", "committing", "composing"};
inline constexpr std::array<std::string_view, 3> kWpdAgentV3VerdictNames{"usable", "usableUnverified", "unusable"};
inline constexpr std::array<std::string_view, 3> kWpdAgentV3UnverifiedKindNames{"none", "unchecked", "lineNotMet"};
inline constexpr std::array<std::string_view, 2> kWpdAgentV3ImagePartNames{"sample", "seamCrops"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV3MarkNames{
    "checked", "unchecked", "lineNotMet", "unknown", "notCalibrated"};

[[nodiscard]] constexpr std::string_view WpdAgentV3CalibrationPhaseName(WpdAgentV3CalibrationPhase value) noexcept {
    return wpd_agent_v3_detail::NameIn(kWpdAgentV3CalibrationPhaseNames, value);
}
[[nodiscard]] constexpr std::optional<WpdAgentV3CalibrationPhase> WpdAgentV3CalibrationPhaseFromName(std::string_view name) noexcept {
    return wpd_agent_v3_detail::FromNameIn<WpdAgentV3CalibrationPhase>(kWpdAgentV3CalibrationPhaseNames, name);
}
[[nodiscard]] constexpr std::string_view WpdAgentV3VerdictName(WpdAgentV3Verdict value) noexcept {
    return wpd_agent_v3_detail::NameIn(kWpdAgentV3VerdictNames, value);
}
[[nodiscard]] constexpr std::optional<WpdAgentV3Verdict> WpdAgentV3VerdictFromName(std::string_view name) noexcept {
    return wpd_agent_v3_detail::FromNameIn<WpdAgentV3Verdict>(kWpdAgentV3VerdictNames, name);
}
[[nodiscard]] constexpr std::string_view WpdAgentV3UnverifiedKindName(WpdAgentV3UnverifiedKind value) noexcept {
    return wpd_agent_v3_detail::NameIn(kWpdAgentV3UnverifiedKindNames, value);
}
[[nodiscard]] constexpr std::optional<WpdAgentV3UnverifiedKind> WpdAgentV3UnverifiedKindFromName(std::string_view name) noexcept {
    return wpd_agent_v3_detail::FromNameIn<WpdAgentV3UnverifiedKind>(kWpdAgentV3UnverifiedKindNames, name);
}
[[nodiscard]] constexpr std::string_view WpdAgentV3ImagePartName(WpdAgentV3ImagePart value) noexcept {
    return wpd_agent_v3_detail::NameIn(kWpdAgentV3ImagePartNames, value);
}
[[nodiscard]] constexpr std::optional<WpdAgentV3ImagePart> WpdAgentV3ImagePartFromName(std::string_view name) noexcept {
    return wpd_agent_v3_detail::FromNameIn<WpdAgentV3ImagePart>(kWpdAgentV3ImagePartNames, name);
}
[[nodiscard]] constexpr std::string_view WpdAgentV3MarkName(WpdAgentV3Mark value) noexcept {
    return wpd_agent_v3_detail::NameIn(kWpdAgentV3MarkNames, value);
}
[[nodiscard]] constexpr std::optional<WpdAgentV3Mark> WpdAgentV3MarkFromName(std::string_view name) noexcept {
    return wpd_agent_v3_detail::FromNameIn<WpdAgentV3Mark>(kWpdAgentV3MarkNames, name);
}

// ---------------------------------------------------------------------------
// The answer
// ---------------------------------------------------------------------------

struct WpdAgentV3CalibrationChoice {
    // The action that the Recalibration press sends back for this choice.
    WpdAgentV3RecalibrationAction action{WpdAgentV3RecalibrationAction::Open};
    std::string label;
    bool enabled{true};
    // Non-empty exactly when enabled is false.
    std::string reason;
    // Only the quit choice may be the safe one.
    bool safe{false};
};

struct WpdAgentV3CalibrationImage {
    WpdAgentV3ImagePart part{WpdAgentV3ImagePart::Sample};
    std::string sha256;
    std::uint32_t bytes{0};
};

struct WpdAgentV3SeamColumns {
    std::uint32_t new_px{0};
    // Empty when there is no earlier calibration.
    std::optional<std::uint32_t> previous_px;
};

struct WpdAgentV3CalibrationOutcome {
    std::uint32_t outcome_id{0};
    WpdAgentV3Verdict verdict{WpdAgentV3Verdict::Unusable};
    WpdAgentV3UnverifiedKind unverified_kind{WpdAgentV3UnverifiedKind::None};
    std::string run_id;
    std::vector<WpdAgentV3CalibrationImage> images;
    // There exactly when an image is the sample.
    std::optional<WpdAgentV3SeamColumns> seam_columns;
};

struct WpdAgentV3InForce {
    // Empty when no revision of the condition in force is known.
    std::optional<std::uint32_t> sequence;
    WpdAgentV3Mark mark{WpdAgentV3Mark::NotCalibrated};
    // Non-empty exactly when the mark is unchecked, lineNotMet or unknown.
    std::string chip;
    std::vector<WpdAgentV3Row> rows;
};

struct WpdAgentV3Calibration {
    WpdAgentV3CalibrationPhase phase{WpdAgentV3CalibrationPhase::Idle};
    std::uint32_t flow_serial{1};
    std::vector<WpdAgentV3Row> entry_rows;
    std::vector<WpdAgentV3Row> rows;
    bool busy{false};
    std::vector<WpdAgentV3CalibrationChoice> choices;
    // There exactly when the phase is Result or Committing.
    std::optional<WpdAgentV3CalibrationOutcome> outcome;
    WpdAgentV3InForce in_force;
    // The rows of a suggestion: only in the idle phase.
    std::optional<std::vector<WpdAgentV3Row>> suggest;
};

// ---------------------------------------------------------------------------
// The checks that the answer decides alone (shared with the writer, so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_calibration_detail {

using wpd_agent_v3_detail::CheckRows;

[[nodiscard]] inline const char* CheckCalibrationRows(const std::vector<WpdAgentV3Row>& rows) {
    if (rows.size() > kWpdAgentV3MaxCalibrationRows) return "a list of rows of the calibration is longer than the limit";
    return CheckRows(rows, true);
}

// The choices of each step, in their order.
[[nodiscard]] inline std::vector<WpdAgentV3RecalibrationAction> ExpectedChoices(const WpdAgentV3Calibration& calibration) {
    using Phase = WpdAgentV3CalibrationPhase;
    using Action = WpdAgentV3RecalibrationAction;
    switch (calibration.phase) {
    case Phase::Idle: return {Action::Open};
    case Phase::Guide: return {Action::ShootMat, Action::Leave};
    case Phase::AwaitingDrawing: return {Action::ShootDrawing, Action::Leave};
    case Phase::Computing: return {Action::Abort};
    case Phase::Result:
        if (!calibration.outcome.has_value()) return {};
        switch (calibration.outcome->verdict) {
        case WpdAgentV3Verdict::Usable: return {Action::Use, Action::Retake, Action::Quit};
        case WpdAgentV3Verdict::UsableUnverified: return {Action::UseUnchecked, Action::Retake, Action::Quit};
        case WpdAgentV3Verdict::Unusable: return {Action::Retake, Action::Quit};
        }
        return {};
    case Phase::CapturingMat:
    case Phase::CapturingDrawing:
    case Phase::Committing:
    case Phase::Composing:
        return {};
    }
    return {};
}

[[nodiscard]] inline bool IsDisablable(WpdAgentV3RecalibrationAction action) noexcept {
    return action == WpdAgentV3RecalibrationAction::Open || action == WpdAgentV3RecalibrationAction::ShootMat ||
           action == WpdAgentV3RecalibrationAction::ShootDrawing || action == WpdAgentV3RecalibrationAction::Abort;
}

[[nodiscard]] inline const char* CheckOutcome(const WpdAgentV3CalibrationOutcome& outcome) {
    if (outcome.outcome_id < 1U || outcome.outcome_id > kWpdAgentV3MaxCounter) return "an outcome id is out of range";
    if (!IsWpdAgentV3RunId(outcome.run_id)) return "the run id of the outcome does not have the form run-<digits>-<digits>";
    // Both ways: usableUnverified exactly when the kind is unchecked or lineNotMet.
    if ((outcome.verdict == WpdAgentV3Verdict::UsableUnverified) != (outcome.unverified_kind != WpdAgentV3UnverifiedKind::None)) {
        return "the unverified kind and the verdict disagree";
    }
    if (outcome.images.size() > kWpdAgentV3MaxOutcomeImages) return "there are more outcome images than the limit";
    bool sample = false;
    std::unordered_set<int> parts;
    for (const auto& image : outcome.images) {
        if (!parts.insert(static_cast<int>(image.part)).second) return "an outcome image part is given twice";
        if (image.part == WpdAgentV3ImagePart::Sample) sample = true;
        if (!IsWpdAgentV3Sha256(image.sha256)) return "an outcome image digest is not 64 hex characters";
        if (image.bytes < 1U || image.bytes > kWpdAgentV3MaxCounter) return "an outcome image size is out of range";
    }
    if (outcome.seam_columns.has_value() != sample) return "the seam columns are there exactly when the sample image is";
    if (outcome.verdict != WpdAgentV3Verdict::Unusable && !sample) return "a usable outcome has no sample image";
    if (outcome.seam_columns.has_value()) {
        if (outcome.seam_columns->new_px > kWpdAgentV3MaxCounter ||
            (outcome.seam_columns->previous_px.has_value() && *outcome.seam_columns->previous_px > kWpdAgentV3MaxCounter)) {
            return "a seam column of the outcome is out of range";
        }
    }
    return nullptr;
}

} // namespace wpd_agent_v3_calibration_detail

// The rules of the answer that the answer decides alone: the types and ranges, the rows and their limits, the choices of each step (the
// step and the choices are in the same answer), the outcome and the steps that have one, the condition in force and the suggestion. Null
// when the answer keeps them; otherwise the first rule it breaks.
[[nodiscard]] inline const char* CheckWpdAgentV3Calibration(const WpdAgentV3Calibration& calibration) {
    using namespace wpd_agent_v3_calibration_detail;
    using Phase = WpdAgentV3CalibrationPhase;
    using Action = WpdAgentV3RecalibrationAction;
    const Phase phase = calibration.phase;
    const bool idle = phase == Phase::Idle;
    if (WpdAgentV3CalibrationPhaseName(phase).empty()) return "the step of the calibration is not one of the steps";

    if (calibration.flow_serial < 1U || calibration.flow_serial > kWpdAgentV3MaxCounter) return "the flow serial is out of range";

    if (calibration.entry_rows.empty()) return "the entry rows are empty";
    if (const char* reason = CheckCalibrationRows(calibration.entry_rows)) return reason;
    if (const char* reason = CheckCalibrationRows(calibration.rows)) return reason;
    if (!idle && calibration.rows.empty()) return "a calibration step that is not idle has no rows";
    const bool expected_busy = phase == Phase::CapturingMat || phase == Phase::CapturingDrawing || phase == Phase::Computing ||
                               phase == Phase::Committing || phase == Phase::Composing;
    if (calibration.busy != expected_busy) return "the busy mark does not fit the calibration step";

    if (calibration.outcome.has_value() != (phase == Phase::Result || phase == Phase::Committing)) {
        return "the outcome is there exactly in the steps result and committing";
    }
    if (calibration.outcome.has_value()) {
        if (const char* reason = CheckOutcome(*calibration.outcome)) return reason;
    }
    if (calibration.choices.size() > kWpdAgentV3MaxCalibrationChoices) return "there are more choices than the limit";
    const std::vector<Action> expected = ExpectedChoices(calibration);
    if (calibration.choices.size() != expected.size()) return "the choices do not fit the calibration step";
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const WpdAgentV3CalibrationChoice& choice = calibration.choices[index];
        if (choice.action != expected[index]) return "the choices do not fit the calibration step";
        if (!IsWpdAgentV3DisplayText(choice.label)) return "a choice label is not allowed";
        if (!IsWpdAgentV3DisplayText(choice.reason, true)) return "a choice reason is not allowed";
        if (choice.enabled != choice.reason.empty()) return "the reason and the enabled flag of a choice disagree";
        if (!choice.enabled && !IsDisablable(choice.action)) return "a choice that cannot be disabled is disabled";
        if (choice.safe && choice.action != Action::Quit) return "a choice other than quit is the safe one";
    }

    const WpdAgentV3InForce& in_force = calibration.in_force;
    if (in_force.sequence.has_value() && (*in_force.sequence < 1U || *in_force.sequence > kWpdAgentV3MaxSequence)) {
        return "the sequence of the condition in force is out of range";
    }
    if (WpdAgentV3MarkName(in_force.mark).empty()) return "the mark of the condition in force is not one of the marks";
    if (!IsWpdAgentV3DisplayText(in_force.chip, true)) return "the chip of the condition in force is not allowed";
    const bool chip_mark = in_force.mark == WpdAgentV3Mark::Unchecked || in_force.mark == WpdAgentV3Mark::LineNotMet ||
                           in_force.mark == WpdAgentV3Mark::Unknown;
    if (in_force.chip.empty() == chip_mark) return "the chip is there exactly when the mark is unchecked, lineNotMet or unknown";
    if (const char* reason = CheckCalibrationRows(in_force.rows)) return reason;
    if (in_force.rows.size() != (chip_mark ? 1U : 0U)) return "the rows of the condition in force do not fit the chip";
    if (!in_force.sequence.has_value() && in_force.mark != WpdAgentV3Mark::NotCalibrated) {
        return "a condition in force without a sequence is not marked notCalibrated";
    }

    if (calibration.suggest.has_value()) {
        if (!idle) return "a suggestion is given outside the idle step";
        if (calibration.suggest->empty()) return "a suggestion has no row";
        if (const char* reason = CheckCalibrationRows(*calibration.suggest)) return reason;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The writer
// ---------------------------------------------------------------------------

// The answer to `calibration`. Throws WpdAgentBuildError when the answer breaks a rule of CheckWpdAgentV3Calibration, so that the client
// never reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3CalibrationResponse(std::string_view request_id, const WpdAgentV3Calibration& calibration) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3Calibration(calibration) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultCalibration);
    output += "{\"phase\":" + Quote(WpdAgentV3CalibrationPhaseName(calibration.phase));
    output += ",\"flowSerial\":" + Number(calibration.flow_serial);
    output += ",\"entryRows\":";
    AppendRows(output, calibration.entry_rows);
    output += ",\"rows\":";
    AppendRows(output, calibration.rows);
    output += calibration.busy ? ",\"busy\":true" : ",\"busy\":false";
    output += ",\"choices\":[";
    for (std::size_t index = 0; index < calibration.choices.size(); ++index) {
        const auto& choice = calibration.choices[index];
        if (index != 0) output += ',';
        output += "{\"action\":" + Quote(WpdAgentV3RecalibrationActionName(choice.action));
        output += ",\"label\":" + Quote(choice.label);
        output += choice.enabled ? ",\"enabled\":true" : ",\"enabled\":false";
        output += ",\"reason\":" + Quote(choice.reason);
        output += choice.safe ? ",\"safe\":true}" : ",\"safe\":false}";
    }
    output += "],\"outcome\":";
    if (calibration.outcome.has_value()) {
        const WpdAgentV3CalibrationOutcome& outcome = *calibration.outcome;
        output += "{\"outcomeId\":" + Number(outcome.outcome_id);
        output += ",\"verdict\":" + Quote(WpdAgentV3VerdictName(outcome.verdict));
        output += ",\"unverifiedKind\":" + Quote(WpdAgentV3UnverifiedKindName(outcome.unverified_kind));
        output += ",\"runId\":" + Quote(outcome.run_id);
        output += ",\"images\":[";
        for (std::size_t index = 0; index < outcome.images.size(); ++index) {
            const auto& image = outcome.images[index];
            if (index != 0) output += ',';
            output += "{\"part\":" + Quote(WpdAgentV3ImagePartName(image.part));
            output += ",\"sha256\":" + Quote(image.sha256);
            output += ",\"bytes\":" + Number(image.bytes) + "}";
        }
        output += "],\"seamColumns\":";
        if (outcome.seam_columns.has_value()) {
            output += "{\"newPx\":" + Number(outcome.seam_columns->new_px);
            output += ",\"previousPx\":" +
                      (outcome.seam_columns->previous_px.has_value() ? Number(*outcome.seam_columns->previous_px) : std::string("null")) +
                      "}";
        } else {
            output += "null";
        }
        output += "}";
    } else {
        output += "null";
    }
    const WpdAgentV3InForce& in_force = calibration.in_force;
    output += ",\"inForce\":{\"sequence\":" + (in_force.sequence.has_value() ? Number(*in_force.sequence) : std::string("null"));
    output += ",\"mark\":" + Quote(WpdAgentV3MarkName(in_force.mark));
    output += ",\"chip\":" + Quote(in_force.chip);
    output += ",\"rows\":";
    AppendRows(output, in_force.rows);
    output += "},\"suggest\":";
    if (calibration.suggest.has_value()) {
        output += "{\"rows\":";
        AppendRows(output, *calibration.suggest);
        output += "}";
    } else {
        output += "null";
    }
    output += "}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

} // namespace a0::phase0::experimental
