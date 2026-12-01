#pragma once

// Codec for the WPD dual Camera Agent protocol `a0.camera-agent.wpd-dual.v4`
// (Issue #351, stage 4: the one-button calibration of the operator app). The wire
// format, limits, evaluation order and samples are specified in
// docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V4.md and tests/fixtures/wpd-camera-agent-v4/.
//
// This header builds on the v3 header, which it does not change. What v4 keeps as
// it is is used from v3 and not written again: the operations, the refusal codes
// and sentences (but one), the rows, the hold, the settings, the result of a
// capture, the photo tilt, the value shapes and the text rules. What v4 adds is
// here: the twelve presses and the 26 codes of PressNotAllowed, `capture.purpose`
// and the `calibration` block of a state. The envelope is its own, so a v3 reader
// and a v4 reader refuse each other's bytes at the protocol identity check.
//
// Like v1 to v3, this header only reads and writes bytes. It does not open a
// camera, a pipe, a file or a process, and it does not know the state of a
// session: whether a press is allowed (and with which code it is refused) is
// decided by the caller, which then asks this header to word the answer.
//
// This header holds the types, the limits, the request reader and the writers of
// the answers (what the Agent uses). The strict reader of the answers is in
// wpd_camera_agent_v4_response_reader.hpp, which the Agent does not include.
//
// Rules held here, besides those of v3:
//   - The checks of a state are those of the document (the checks 3 to 14 of v3
//     with the changes of v4, and the checks 15 to 26). The rules of v3 that v4
//     does not change are applied by the v3 function on a v3 view of the state
//     (WpdAgentV4V3ViewOf), so that they cannot drift from v3.
//   - A value that breaks a rule is not sent: the builders throw instead.
//   - The sentences are made by the caller and checked here. A sentence of the
//     calibration never names a camera alias.

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v4_text.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

inline constexpr std::string_view kWpdAgentV4SchemaVersion = "a0.camera-agent.wpd-dual.v4";

// The stage that a v4 hello answers with.
inline constexpr std::uint32_t kWpdAgentV4Stage = 4;
inline constexpr std::uint32_t kWpdAgentV4MaxCounter = kWpdAgentV3MaxCounter;
// At most 16 rows in each list of rows, in the calibration too.
inline constexpr std::size_t kWpdAgentV4MaxRows = kWpdAgentV3MaxRows;
inline constexpr std::size_t kWpdAgentV4MaxCalibrationRows = 16;
inline constexpr std::size_t kWpdAgentV4MaxCalibrationChoices = 4;
inline constexpr std::size_t kWpdAgentV4MaxOutcomeImages = 2;
inline constexpr std::size_t kWpdAgentV4MaxPressRefusals = 26;
inline constexpr std::size_t kWpdAgentV4MaxPresses = 12;
// The warning codes are those of v3 (the 24 of the record and the deadline).
inline constexpr std::size_t kWpdAgentV4MaxWarnings = kWpdAgentV3MaxWarnings;
// The revision number of the condition in force (inForce.sequence).
inline constexpr std::uint32_t kWpdAgentV4MaxSequence = 999'999;

// What v4 takes from v3 as it is.
using WpdAgentV4Operation = WpdAgentV3Operation;
using WpdAgentV4Rejection = WpdAgentV3Rejection;
using WpdAgentV4Row = WpdAgentV3Row;
using WpdAgentV4Measure = WpdAgentV3Measure;
using WpdAgentV4Placement = WpdAgentV3Placement;
using WpdAgentV4Result = WpdAgentV3Result;
using WpdAgentV4Hold = WpdAgentV3Hold;
using WpdAgentV4Settings = WpdAgentV3Settings;
using WpdAgentV4LevelEntry = WpdAgentV3LevelEntry;

// The twelve presses of `hello`: the seven of v3 in their order, then the five of
// the calibration.
enum class WpdAgentV4Press {
    StartLive,
    StopLive,
    StepPosition,
    CapturePair,
    ReturnToAutomatic,
    ReleaseCameraHold,
    ApproveCaptureSettings,
    RecalibrationOpen,
    RecalibrationShoot,
    RecalibrationAbort,
    RecalibrationDecide,
    RecalibrationLeave,
};

// The 26 codes of PressNotAllowed, in the order of the refusal table of `hello`:
// the 15 of v3 in their order, then the 11 of v4.
enum class WpdAgentV4PressCode {
    LiveNotRunning,
    LiveRunning,
    CaptureRunning,
    SeenSerialChanged,
    CompositeNotReady,
    CameraHold,
    HoldRecordUnreadable,
    SettingsWriteHold,
    SettingsMismatch,
    SettingsSerialChanged,
    NoSettingsToApprove,
    HoldChanged,
    HoldNotFound,
    HoldMoveFailed,
    NoManualPosition,
    Calibrating,
    Busy,
    FlowChanged,
    ShotNotOffered,
    OutcomeChanged,
    DecisionNotOffered,
    NotComputing,
    NoCondition,
    ConditionChanged,
    RegistrationChanged,
    LifetimeShort,
};

// What a capture that a state shows was taken for.
enum class WpdAgentV4CapturePurpose { None, Pair, CalibrationMat, CalibrationDrawing, CalibrationDecided };
enum class WpdAgentV4CalibrationPhase {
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
enum class WpdAgentV4CalibrationAction {
    Open,
    ShootMat,
    ShootDrawing,
    Abort,
    Use,
    UseUnchecked,
    Retake,
    Quit,
    Leave,
};
enum class WpdAgentV4Shot { Mat, Drawing };
enum class WpdAgentV4Decision { Use, UseUnchecked, Retake, Quit };
enum class WpdAgentV4Verdict { Usable, UsableUnverified, Unusable };
enum class WpdAgentV4UnverifiedKind { None, Unchecked, LineNotMet };
enum class WpdAgentV4ImagePart { Sample, SeamCrops };
enum class WpdAgentV4Mark { Checked, Unchecked, LineNotMet, Unknown, NotCalibrated };

// ---------------------------------------------------------------------------
// Names (the order of each table is the order of its enum)
// ---------------------------------------------------------------------------

inline constexpr std::array<std::string_view, 12> kWpdAgentV4PressNames{
    "StartLive", "StopLive", "StepPosition", "CapturePair", "ReturnToAutomatic", "ReleaseCameraHold",
    "ApproveCaptureSettings", "RecalibrationOpen", "RecalibrationShoot", "RecalibrationAbort",
    "RecalibrationDecide", "RecalibrationLeave"};
inline constexpr std::array<std::string_view, 26> kWpdAgentV4PressCodeNames{
    "liveNotRunning", "liveRunning", "captureRunning", "seenSerialChanged", "compositeNotReady",
    "cameraHold", "holdRecordUnreadable", "settingsWriteHold", "settingsMismatch",
    "settingsSerialChanged", "noSettingsToApprove", "holdChanged", "holdNotFound", "holdMoveFailed",
    "noManualPosition", "calibrating", "busy", "flowChanged", "shotNotOffered", "outcomeChanged",
    "decisionNotOffered", "notComputing", "noCondition", "conditionChanged", "registrationChanged",
    "lifetimeShort"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV4CapturePurposeNames{
    "none", "pair", "calibrationMat", "calibrationDrawing", "calibrationDecided"};
inline constexpr std::array<std::string_view, 9> kWpdAgentV4CalibrationPhaseNames{
    "idle", "guide", "capturingMat", "awaitingDrawing", "capturingDrawing", "computing", "result", "committing",
    "composing"};
inline constexpr std::array<std::string_view, 9> kWpdAgentV4CalibrationActionNames{
    "open", "shootMat", "shootDrawing", "abort", "use", "useUnchecked", "retake", "quit", "leave"};
inline constexpr std::array<std::string_view, 2> kWpdAgentV4ShotNames{"mat", "drawing"};
inline constexpr std::array<std::string_view, 4> kWpdAgentV4DecisionNames{"use", "useUnchecked", "retake", "quit"};
inline constexpr std::array<std::string_view, 3> kWpdAgentV4VerdictNames{"usable", "usableUnverified", "unusable"};
inline constexpr std::array<std::string_view, 3> kWpdAgentV4UnverifiedKindNames{"none", "unchecked", "lineNotMet"};
inline constexpr std::array<std::string_view, 2> kWpdAgentV4ImagePartNames{"sample", "seamCrops"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV4MarkNames{
    "checked", "unchecked", "lineNotMet", "unknown", "notCalibrated"};

#define A0_WPD_AGENT_V4_NAMES(Type, Table)                                                              \
    [[nodiscard]] constexpr std::string_view Type##Name(Type value) noexcept {                         \
        return wpd_agent_v3_detail::NameIn(Table, value);                                                \
    }                                                                                                    \
    [[nodiscard]] constexpr std::optional<Type> Type##FromName(std::string_view name) noexcept {      \
        return wpd_agent_v3_detail::FromNameIn<Type>(Table, name);                                       \
    }

A0_WPD_AGENT_V4_NAMES(WpdAgentV4Press, kWpdAgentV4PressNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4PressCode, kWpdAgentV4PressCodeNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4CapturePurpose, kWpdAgentV4CapturePurposeNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4CalibrationPhase, kWpdAgentV4CalibrationPhaseNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4CalibrationAction, kWpdAgentV4CalibrationActionNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4Shot, kWpdAgentV4ShotNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4Decision, kWpdAgentV4DecisionNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4Verdict, kWpdAgentV4VerdictNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4UnverifiedKind, kWpdAgentV4UnverifiedKindNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4ImagePart, kWpdAgentV4ImagePartNames)
A0_WPD_AGENT_V4_NAMES(WpdAgentV4Mark, kWpdAgentV4MarkNames)

#undef A0_WPD_AGENT_V4_NAMES

inline constexpr std::array<WpdAgentV4Press, 12> kWpdAgentV4Presses{
    WpdAgentV4Press::StartLive,
    WpdAgentV4Press::StopLive,
    WpdAgentV4Press::StepPosition,
    WpdAgentV4Press::CapturePair,
    WpdAgentV4Press::ReturnToAutomatic,
    WpdAgentV4Press::ReleaseCameraHold,
    WpdAgentV4Press::ApproveCaptureSettings,
    WpdAgentV4Press::RecalibrationOpen,
    WpdAgentV4Press::RecalibrationShoot,
    WpdAgentV4Press::RecalibrationAbort,
    WpdAgentV4Press::RecalibrationDecide,
    WpdAgentV4Press::RecalibrationLeave};

// The first seven presses and the first 15 codes are those of v3 in their places, so that a value of v3 is written as a value of v4 by
// static_cast (the stage 4 session does it when it takes the state of the stage 3 session).
namespace wpd_agent_v4_detail {
[[nodiscard]] constexpr bool FirstPressesAreThoseOfV3() noexcept {
    for (std::size_t index = 0; index < kWpdAgentV3PressNames.size(); ++index) {
        if (kWpdAgentV4PressNames[index] != kWpdAgentV3PressNames[index]) return false;
        if (static_cast<std::size_t>(kWpdAgentV4Presses[index]) != index) return false;
        if (kWpdAgentV3Presses[index] != static_cast<WpdAgentV3Press>(static_cast<std::size_t>(kWpdAgentV4Presses[index]))) {
            return false;
        }
    }
    return true;
}
[[nodiscard]] constexpr bool FirstCodesAreThoseOfV3() noexcept {
    for (std::size_t index = 0; index < kWpdAgentV3PressCodeNames.size(); ++index) {
        if (kWpdAgentV4PressCodeNames[index] != kWpdAgentV3PressCodeNames[index]) return false;
    }
    return static_cast<std::size_t>(WpdAgentV4PressCode::NoManualPosition) + 1U == kWpdAgentV3PressCodeNames.size() &&
           static_cast<std::size_t>(WpdAgentV3PressCode::NoManualPosition) + 1U == kWpdAgentV3PressCodeNames.size() &&
           static_cast<std::size_t>(WpdAgentV4PressCode::Calibrating) == kWpdAgentV3PressCodeNames.size();
}
} // namespace wpd_agent_v4_detail
static_assert(wpd_agent_v4_detail::FirstPressesAreThoseOfV3(), "the first seven presses of v4 are those of v3, in order");
static_assert(wpd_agent_v4_detail::FirstCodesAreThoseOfV3(), "the first 15 codes of v4 are those of v3, in order");

// The five presses of the calibration.
[[nodiscard]] constexpr bool IsWpdAgentV4RecalibrationPress(WpdAgentV4Press press) noexcept {
    return press == WpdAgentV4Press::RecalibrationOpen || press == WpdAgentV4Press::RecalibrationShoot ||
           press == WpdAgentV4Press::RecalibrationAbort || press == WpdAgentV4Press::RecalibrationDecide ||
           press == WpdAgentV4Press::RecalibrationLeave;
}

// The phases in which the capture is a calibration shot, and the phases in which
// the cameras are stopped, are tables of the document; the functions are here so
// that the checks and the tests read the same tables.
[[nodiscard]] constexpr bool IsWpdAgentV4CalibrationShot(WpdAgentV4CapturePurpose purpose) noexcept {
    return purpose == WpdAgentV4CapturePurpose::CalibrationMat ||
           purpose == WpdAgentV4CapturePurpose::CalibrationDrawing;
}

// ---------------------------------------------------------------------------
// The codes of PressNotAllowed, per press
// ---------------------------------------------------------------------------

namespace wpd_agent_v4_detail {

using C = WpdAgentV4PressCode;
// Each list is in the order of the document's table of the codes of a press.
inline constexpr std::array<C, 3> kStartLiveCodes{C::CaptureRunning, C::Calibrating, C::LiveRunning};
inline constexpr std::array<C, 1> kStopLiveCodes{C::LiveNotRunning};
inline constexpr std::array<C, 3> kStepCodes{C::CaptureRunning, C::Calibrating, C::LiveNotRunning};
inline constexpr std::array<C, 8> kCapturePairCodes{
    C::CaptureRunning, C::Calibrating,     C::HoldRecordUnreadable, C::CameraHold,
    C::LiveNotRunning, C::CompositeNotReady, C::SettingsWriteHold,    C::SeenSerialChanged};
inline constexpr std::array<C, 4> kReturnCodes{C::CaptureRunning, C::Calibrating, C::LiveNotRunning, C::NoManualPosition};
inline constexpr std::array<C, 7> kReleaseCodes{C::CaptureRunning, C::Calibrating,   C::LiveRunning, C::HoldRecordUnreadable,
                                                C::HoldNotFound,   C::HoldChanged, C::HoldMoveFailed};
inline constexpr std::array<C, 5> kApproveCodes{C::CaptureRunning, C::Calibrating, C::SettingsSerialChanged,
                                                C::NoSettingsToApprove, C::SettingsMismatch};
inline constexpr std::array<C, 5> kOpenCodes{C::CaptureRunning, C::Busy, C::LiveNotRunning, C::CompositeNotReady,
                                             C::LifetimeShort};
inline constexpr std::array<C, 12> kShootCodes{
    C::CaptureRunning,     C::FlowChanged,    C::ShotNotOffered,    C::HoldRecordUnreadable,
    C::CameraHold,         C::LiveNotRunning, C::NoCondition,       C::CompositeNotReady,
    C::SettingsWriteHold,  C::LifetimeShort,  C::ConditionChanged,  C::RegistrationChanged};
inline constexpr std::array<C, 3> kAbortCodes{C::CaptureRunning, C::FlowChanged, C::NotComputing};
inline constexpr std::array<C, 4> kDecideCodes{C::CaptureRunning, C::FlowChanged, C::OutcomeChanged,
                                               C::DecisionNotOffered};
inline constexpr std::array<C, 2> kLeaveCodes{C::CaptureRunning, C::FlowChanged};

} // namespace wpd_agent_v4_detail

// The codes a press may be refused with, in the order of the document's table.
[[nodiscard]] constexpr std::span<const WpdAgentV4PressCode> WpdAgentV4PressCodesOf(
    WpdAgentV4Press press) noexcept {
    using namespace wpd_agent_v4_detail;
    switch (press) {
    case WpdAgentV4Press::StartLive: return kStartLiveCodes;
    case WpdAgentV4Press::StopLive: return kStopLiveCodes;
    case WpdAgentV4Press::StepPosition: return kStepCodes;
    case WpdAgentV4Press::CapturePair: return kCapturePairCodes;
    case WpdAgentV4Press::ReturnToAutomatic: return kReturnCodes;
    case WpdAgentV4Press::ReleaseCameraHold: return kReleaseCodes;
    case WpdAgentV4Press::ApproveCaptureSettings: return kApproveCodes;
    case WpdAgentV4Press::RecalibrationOpen: return kOpenCodes;
    case WpdAgentV4Press::RecalibrationShoot: return kShootCodes;
    case WpdAgentV4Press::RecalibrationAbort: return kAbortCodes;
    case WpdAgentV4Press::RecalibrationDecide: return kDecideCodes;
    case WpdAgentV4Press::RecalibrationLeave: return kLeaveCodes;
    }
    return {};
}

[[nodiscard]] constexpr bool IsWpdAgentV4PressCodeOf(WpdAgentV4Press press, WpdAgentV4PressCode code) noexcept {
    for (const WpdAgentV4PressCode candidate : WpdAgentV4PressCodesOf(press)) {
        if (candidate == code) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Refusals
// ---------------------------------------------------------------------------

inline constexpr std::string_view kWpdAgentV4ProtocolRequiredDetail =
    "the request is not the WPD dual v4 protocol for this host";

// The fixed sentence of a refusal code: the one of v3, except WpdDualProtocolRequired.
[[nodiscard]] inline std::string_view WpdAgentV4RejectionDetail(WpdAgentV4Rejection rejection) noexcept {
    if (rejection == WpdAgentV4Rejection::WpdDualProtocolRequired) return kWpdAgentV4ProtocolRequiredDetail;
    return WpdAgentV3RejectionDetail(rejection);
}

[[nodiscard]] inline std::string_view WpdAgentV4RejectionCode(WpdAgentV4Rejection rejection) noexcept {
    return WpdAgentV3RejectionCode(rejection);
}

[[nodiscard]] inline std::optional<WpdAgentV4Rejection> WpdAgentV4RejectionFromCode(
    std::string_view code) noexcept {
    return WpdAgentV3RejectionFromCode(code);
}

namespace wpd_agent_v4_detail {

using ::a0::common::protocol_json::JsonKind;
using ::a0::common::protocol_json::JsonValue;
using wpd_agent_detail::HasExactKeys;
using wpd_agent_detail::JsonDepth;
using wpd_agent_detail::JsonReadFailure;
using wpd_agent_detail::Member;
using wpd_agent_detail::Parser;
using wpd_agent_detail::Quote;
using wpd_agent_detail::ReadCount;
using wpd_agent_detail::SafeRequestIdOf;
using wpd_agent_v3_detail::Number;
using wpd_agent_v3_detail::RequireBuild;

[[nodiscard]] inline std::string ResponsePrefix(
    std::string_view request_id, bool success, std::string_view result_code) {
    std::string output;
    output += "{\"schemaVersion\":";
    output += Quote(kWpdAgentV4SchemaVersion);
    output += ",\"simulation\":false,\"marker\":";
    output += Quote(kWpdAgentMarker);
    output += ",\"requestId\":";
    output += Quote(request_id);
    output += success ? ",\"success\":true" : ",\"success\":false";
    output += ",\"resultCode\":";
    output += Quote(result_code);
    output += ",\"payload\":";
    return output;
}

// The presses that carry the serial of the picture on the screen.
[[nodiscard]] constexpr bool PressHasSeenSerial(WpdAgentV4Press press) noexcept {
    return press == WpdAgentV4Press::StepPosition || press == WpdAgentV4Press::CapturePair ||
           press == WpdAgentV4Press::ReturnToAutomatic;
}

// The presses that carry the serial of the step of the calibration on the screen.
[[nodiscard]] constexpr bool PressHasSeenFlowSerial(WpdAgentV4Press press) noexcept {
    return press == WpdAgentV4Press::RecalibrationShoot || press == WpdAgentV4Press::RecalibrationAbort ||
           press == WpdAgentV4Press::RecalibrationDecide || press == WpdAgentV4Press::RecalibrationLeave;
}

} // namespace wpd_agent_v4_detail

// ---------------------------------------------------------------------------
// Requests (WPF to Agent)
// ---------------------------------------------------------------------------

struct WpdAgentV4Request {
    std::string request_id;
    WpdAgentV4Operation operation{WpdAgentV4Operation::Hello};
    // press only
    WpdAgentV4Press press{WpdAgentV4Press::StartLive};
    std::string press_id;
    // frame, and StepPosition
    std::string camera_alias;
    // StepPosition only
    WpdAgentV2Direction direction{WpdAgentV2Direction::Left};
    WpdAgentV2StepSize size{WpdAgentV2StepSize::Fine};
    // StepPosition, CapturePair and ReturnToAutomatic: the serial of the picture
    // on the screen (0 to 2,147,483,647). Whether it is stale is for the session.
    std::uint32_t seen_serial{0};
    // ReleaseCameraHold: the holdSerial of the row whose button was pressed (1 to 2,147,483,647).
    std::uint32_t seen_hold_serial{0};
    // ApproveCaptureSettings: the settingsSerial on the screen (1 to 2,147,483,647).
    std::uint32_t seen_settings_serial{0};
    // RecalibrationShoot only.
    WpdAgentV4Shot shot{WpdAgentV4Shot::Mat};
    // RecalibrationDecide only.
    WpdAgentV4Decision decision{WpdAgentV4Decision::Quit};
    // The four presses of the calibration after the opening one: calibration.flowSerial on the
    // screen (1 to 2,147,483,647). Whether it is stale is for the session.
    std::uint32_t seen_flow_serial{0};
    // RecalibrationDecide only: calibration.outcome.outcomeId on the screen (1 to 2,147,483,647).
    std::uint32_t seen_outcome_id{0};
};

struct WpdAgentV4RequestParse {
    bool ok{false};
    // Valid when ok.
    WpdAgentV4Request request;
    // Valid when !ok.
    WpdAgentV4Rejection rejection{WpdAgentV4Rejection::AgentFailure};
    // The request id to answer with when !ok: the request's own id when it was
    // read and has the right shape, otherwise "rejected".
    std::string request_id = std::string(kWpdAgentRejectedRequestId);
};

namespace wpd_agent_v4_detail {

[[nodiscard]] inline WpdAgentV4RequestParse RefuseRequest(WpdAgentV4Rejection rejection, std::string request_id) {
    WpdAgentV4RequestParse result;
    result.ok = false;
    result.rejection = rejection;
    result.request_id = std::move(request_id);
    return result;
}

[[nodiscard]] inline WpdAgentV4RequestParse RefuseRequest(WpdAgentV4Rejection rejection) {
    return RefuseRequest(rejection, std::string(kWpdAgentRejectedRequestId));
}

// The fields of each press, the press name and id first.
[[nodiscard]] inline bool PressFieldsMatch(const JsonValue& payload, WpdAgentV4Press press) {
    switch (press) {
    case WpdAgentV4Press::StartLive:
    case WpdAgentV4Press::StopLive:
    case WpdAgentV4Press::RecalibrationOpen:
        return HasExactKeys(payload, {"press", "pressId"});
    case WpdAgentV4Press::StepPosition:
        return HasExactKeys(payload, {"press", "pressId", "cameraAlias", "direction", "size", "seenSerial"});
    case WpdAgentV4Press::CapturePair:
    case WpdAgentV4Press::ReturnToAutomatic:
        return HasExactKeys(payload, {"press", "pressId", "seenSerial"});
    case WpdAgentV4Press::ReleaseCameraHold:
        return HasExactKeys(payload, {"press", "pressId", "seenHoldSerial"});
    case WpdAgentV4Press::ApproveCaptureSettings:
        return HasExactKeys(payload, {"press", "pressId", "seenSettingsSerial"});
    case WpdAgentV4Press::RecalibrationShoot:
        return HasExactKeys(payload, {"press", "pressId", "shot", "seenFlowSerial"});
    case WpdAgentV4Press::RecalibrationAbort:
    case WpdAgentV4Press::RecalibrationLeave:
        return HasExactKeys(payload, {"press", "pressId", "seenFlowSerial"});
    case WpdAgentV4Press::RecalibrationDecide:
        return HasExactKeys(payload, {"press", "pressId", "decision", "seenFlowSerial", "seenOutcomeId"});
    }
    return false;
}

[[nodiscard]] inline WpdAgentV4RequestParse ParseRequestChecked(
    std::string_view json, const std::vector<std::string>& registered_aliases) {
    // 0. Too large: not parsed at all.
    if (json.size() > kWpdAgentMaxRequestBytes) return RefuseRequest(WpdAgentV4Rejection::RequestTooLarge);

    // 1. Not JSON, not an object, too deep.
    JsonValue root;
    try {
        root = Parser<kWpdAgentMaxRequestBytes>(json).Parse();
    } catch (const JsonReadFailure&) {
        return RefuseRequest(WpdAgentV4Rejection::MalformedEnvelope);
    }
    if (root.kind != JsonKind::object || JsonDepth(root) > kWpdAgentMaxJsonDepth) {
        return RefuseRequest(WpdAgentV4Rejection::MalformedEnvelope);
    }
    const std::string safe_id = SafeRequestIdOf(root);

    // 2. Envelope fields: exactly the six.
    if (!HasExactKeys(root, {"schemaVersion", "simulation", "marker", "requestId", "operation", "payload"})) {
        return RefuseRequest(WpdAgentV4Rejection::UnexpectedField, safe_id);
    }

    // 3. Envelope types.
    const JsonValue* schema = Member(root, "schemaVersion", JsonKind::string);
    const JsonValue* simulation = Member(root, "simulation", JsonKind::boolean);
    const JsonValue* marker = Member(root, "marker", JsonKind::string);
    const JsonValue* request_id = Member(root, "requestId", JsonKind::string);
    const JsonValue* operation = Member(root, "operation", JsonKind::string);
    const JsonValue* payload = Member(root, "payload", JsonKind::object);
    if (schema == nullptr || simulation == nullptr || marker == nullptr || request_id == nullptr ||
        operation == nullptr || payload == nullptr) {
        return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, safe_id);
    }

    // 4. Protocol identity (a v3 envelope is refused here, in the v4 envelope).
    if (schema->string != kWpdAgentV4SchemaVersion || simulation->boolean || marker->string != kWpdAgentMarker) {
        return RefuseRequest(WpdAgentV4Rejection::WpdDualProtocolRequired, safe_id);
    }

    // 5. Request id shape (the answer then carries "rejected").
    if (!IsWpdAgentRequestId(request_id->string)) return RefuseRequest(WpdAgentV4Rejection::InvalidRequestId);

    // 6. Operation (the payload is not looked at yet).
    const std::optional<WpdAgentV4Operation> known_operation = WpdAgentV2OperationFromName(operation->string);
    if (!known_operation.has_value()) {
        return RefuseRequest(WpdAgentV4Rejection::UnsupportedOperation, request_id->string);
    }

    WpdAgentV4Request request;
    request.request_id = request_id->string;
    request.operation = *known_operation;
    const std::string& id = request.request_id;

    // 7 to 10. Payload fields, then payload types, then payload values.
    switch (*known_operation) {
    case WpdAgentV4Operation::Hello:
    case WpdAgentV4Operation::State:
    case WpdAgentV4Operation::CompositeFrame:
        if (!payload->object.empty()) return RefuseRequest(WpdAgentV4Rejection::UnexpectedField, id);
        break;
    case WpdAgentV4Operation::Frame: {
        if (!HasExactKeys(*payload, {"cameraAlias"})) return RefuseRequest(WpdAgentV4Rejection::UnexpectedField, id);
        const JsonValue* alias = Member(*payload, "cameraAlias", JsonKind::string);
        if (alias == nullptr) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
        if (!wpd_agent_v3_detail::IsRegisteredAlias(alias->string, registered_aliases)) {
            return RefuseRequest(WpdAgentV4Rejection::UnknownCameraAlias, id);
        }
        request.camera_alias = alias->string;
        break;
    }
    case WpdAgentV4Operation::Press: {
        // 7. The press name is the one field every press has.
        if (!payload->object.contains("press")) return RefuseRequest(WpdAgentV4Rejection::UnexpectedField, id);
        const JsonValue* press = Member(*payload, "press", JsonKind::string);
        if (press == nullptr) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
        // 8. The press table.
        const std::optional<WpdAgentV4Press> known_press = WpdAgentV4PressFromName(press->string);
        if (!known_press.has_value()) return RefuseRequest(WpdAgentV4Rejection::UnknownPress, id);
        // 9. The fields of this press (a missing or an extra field), then their
        // types, ranges and the tables of their values (a serial of the wrong type,
        // 0 where 1 is the least, a shot or a decision that is not in its table).
        if (!PressFieldsMatch(*payload, *known_press)) return RefuseRequest(WpdAgentV4Rejection::UnexpectedField, id);
        const JsonValue* press_id = Member(*payload, "pressId", JsonKind::string);
        if (press_id == nullptr) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
        const bool step = *known_press == WpdAgentV4Press::StepPosition;
        const JsonValue* alias = nullptr;
        const JsonValue* direction = nullptr;
        const JsonValue* size = nullptr;
        if (step) {
            alias = Member(*payload, "cameraAlias", JsonKind::string);
            direction = Member(*payload, "direction", JsonKind::string);
            size = Member(*payload, "size", JsonKind::string);
            if (alias == nullptr || direction == nullptr || size == nullptr) {
                return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            }
        }
        if (PressHasSeenSerial(*known_press)) {
            const auto seen = ReadCount(payload->object.at("seenSerial"), 0U, kWpdAgentV4MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            request.seen_serial = *seen;
        }
        if (*known_press == WpdAgentV4Press::ReleaseCameraHold) {
            const auto seen = ReadCount(payload->object.at("seenHoldSerial"), 1U, kWpdAgentV4MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            request.seen_hold_serial = *seen;
        }
        if (*known_press == WpdAgentV4Press::ApproveCaptureSettings) {
            const auto seen = ReadCount(payload->object.at("seenSettingsSerial"), 1U, kWpdAgentV4MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            request.seen_settings_serial = *seen;
        }
        if (PressHasSeenFlowSerial(*known_press)) {
            const auto seen = ReadCount(payload->object.at("seenFlowSerial"), 1U, kWpdAgentV4MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            request.seen_flow_serial = *seen;
        }
        if (*known_press == WpdAgentV4Press::RecalibrationDecide) {
            const auto seen = ReadCount(payload->object.at("seenOutcomeId"), 1U, kWpdAgentV4MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            request.seen_outcome_id = *seen;
        }
        if (*known_press == WpdAgentV4Press::RecalibrationShoot) {
            const JsonValue* shot = Member(*payload, "shot", JsonKind::string);
            if (shot == nullptr) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            const auto known_shot = WpdAgentV4ShotFromName(shot->string);
            if (!known_shot.has_value()) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            request.shot = *known_shot;
        }
        if (*known_press == WpdAgentV4Press::RecalibrationDecide) {
            const JsonValue* decision = Member(*payload, "decision", JsonKind::string);
            if (decision == nullptr) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            const auto known_decision = WpdAgentV4DecisionFromName(decision->string);
            if (!known_decision.has_value()) return RefuseRequest(WpdAgentV4Rejection::InvalidFieldType, id);
            request.decision = *known_decision;
        }
        // 10. The values, in this order.
        if (!IsWpdAgentPressId(press_id->string)) return RefuseRequest(WpdAgentV4Rejection::InvalidPressId, id);
        request.press = *known_press;
        request.press_id = press_id->string;
        if (step) {
            if (!wpd_agent_v3_detail::IsRegisteredAlias(alias->string, registered_aliases)) {
                return RefuseRequest(WpdAgentV4Rejection::UnknownCameraAlias, id);
            }
            const auto known_direction = WpdAgentV2DirectionFromName(direction->string);
            if (!known_direction.has_value()) return RefuseRequest(WpdAgentV4Rejection::UnknownDirection, id);
            const auto known_size = WpdAgentV2StepSizeFromName(size->string);
            if (!known_size.has_value()) return RefuseRequest(WpdAgentV4Rejection::UnknownStepSize, id);
            request.camera_alias = alias->string;
            request.direction = *known_direction;
            request.size = *known_size;
        }
        break;
    }
    }
    WpdAgentV4RequestParse accepted;
    accepted.ok = true;
    accepted.request = std::move(request);
    return accepted;
}

} // namespace wpd_agent_v4_detail

// Reads one request. `registered_aliases` is what `hello` returned. Never throws:
// anything that was not foreseen becomes AgentFailure.
//
// What this does not decide (the caller does, after a true `ok`): for a press,
// PressAlreadySeen, PressIdTableFull, CameraNotMovable and PressNotAllowed with
// its code, and the unavailable and too large pictures.
[[nodiscard]] inline WpdAgentV4RequestParse ParseWpdAgentV4Request(
    std::string_view json, const std::vector<std::string>& registered_aliases) noexcept {
    try {
        return wpd_agent_v4_detail::ParseRequestChecked(json, registered_aliases);
    } catch (...) {
        return wpd_agent_v4_detail::RefuseRequest(WpdAgentV4Rejection::AgentFailure);
    }
}

// ---------------------------------------------------------------------------
// Payloads
// ---------------------------------------------------------------------------

struct WpdAgentV4PressStatus {
    WpdAgentV4Press press{WpdAgentV4Press::StartLive};
    bool allowed{false};
    // Non-empty exactly when allowed is false.
    std::string reason;
};

// Whether a CapturePair is allowed: the same as the CapturePair row of the
// press table, with the code of the refusal.
struct WpdAgentV4CaptureAllowed {
    bool allowed{false};
    // Empty exactly when allowed.
    std::optional<WpdAgentV4PressCode> code;
    std::string reason;
};

struct WpdAgentV4Capture {
    WpdAgentV3CaptureStatus status{WpdAgentV3CaptureStatus::None};
    // None exactly when the status is None.
    WpdAgentV4CapturePurpose purpose{WpdAgentV4CapturePurpose::None};
    std::vector<WpdAgentV4Row> rows;
    WpdAgentV4CaptureAllowed allowed;
    // There exactly when the status is Ended.
    std::optional<WpdAgentV4Result> result;
};

struct WpdAgentV4CalibrationChoice {
    WpdAgentV4CalibrationAction action{WpdAgentV4CalibrationAction::Open};
    std::string label;
    bool enabled{true};
    // Non-empty exactly when enabled is false.
    std::string reason;
    // Only the quit choice may be the safe one.
    bool safe{false};
};

struct WpdAgentV4CalibrationImage {
    WpdAgentV4ImagePart part{WpdAgentV4ImagePart::Sample};
    std::string sha256;
    std::uint32_t bytes{0};
};

struct WpdAgentV4SeamColumns {
    std::uint32_t new_px{0};
    // Empty when there is no earlier calibration.
    std::optional<std::uint32_t> previous_px;
};

struct WpdAgentV4CalibrationOutcome {
    std::uint32_t outcome_id{0};
    WpdAgentV4Verdict verdict{WpdAgentV4Verdict::Unusable};
    WpdAgentV4UnverifiedKind unverified_kind{WpdAgentV4UnverifiedKind::None};
    std::string run_id;
    std::vector<WpdAgentV4CalibrationImage> images;
    // There exactly when an image is the sample.
    std::optional<WpdAgentV4SeamColumns> seam_columns;
};

struct WpdAgentV4InForce {
    // Empty when no revision of the condition in force is known.
    std::optional<std::uint32_t> sequence;
    WpdAgentV4Mark mark{WpdAgentV4Mark::NotCalibrated};
    // Non-empty exactly when the mark is unchecked, lineNotMet or unknown.
    std::string chip;
    std::vector<WpdAgentV4Row> rows;
};

struct WpdAgentV4Calibration {
    WpdAgentV4CalibrationPhase phase{WpdAgentV4CalibrationPhase::Idle};
    std::uint32_t flow_serial{1};
    std::vector<WpdAgentV4Row> entry_rows;
    std::vector<WpdAgentV4Row> rows;
    bool busy{false};
    std::vector<WpdAgentV4CalibrationChoice> choices;
    // There exactly when the phase is Result or Committing.
    std::optional<WpdAgentV4CalibrationOutcome> outcome;
    WpdAgentV4InForce in_force;
    // The rows of a suggestion: only in the idle phase.
    std::optional<std::vector<WpdAgentV4Row>> suggest;
};

struct WpdAgentV4StatePayload {
    std::vector<WpdAgentCameraStatus> cameras;
    std::vector<WpdAgentV4PressStatus> presses;
    WpdAgentV2Composite composite;
    WpdAgentV4Placement placement;
    std::vector<WpdAgentV4LevelEntry> level;
    std::vector<WpdAgentV2StepCamera> step_cameras;
    WpdAgentV4Capture capture;
    std::vector<WpdAgentV4Hold> holds;
    bool holds_readable{true};
    WpdAgentV4Settings settings;
    WpdAgentV4Calibration calibration;
};

// One sentence for each code of PressNotAllowed, in the order of the codes.
struct WpdAgentV4PressRefusalText {
    WpdAgentV4PressCode code{WpdAgentV4PressCode::LiveNotRunning};
    std::string text;
};

// `hello` holds only what does not change while the Agent runs.
struct WpdAgentV4HelloPayload {
    std::uint32_t stage{kWpdAgentV4Stage};
    std::vector<std::string> cameras;
    std::vector<std::string> movable_cameras;
    std::vector<WpdAgentV2StepSizeText> sizes;
    std::vector<WpdAgentV4PressRefusalText> press_refusals;
};

// The payload of an accepted press: the request's payload, unchanged. The fields
// of other presses are meaningless.
struct WpdAgentV4PressPayload {
    WpdAgentV4Press press{WpdAgentV4Press::StartLive};
    std::string press_id;
    std::string camera_alias;
    WpdAgentV2Direction direction{WpdAgentV2Direction::Left};
    WpdAgentV2StepSize size{WpdAgentV2StepSize::Fine};
    std::uint32_t seen_serial{0};
    std::uint32_t seen_hold_serial{0};
    std::uint32_t seen_settings_serial{0};
    WpdAgentV4Shot shot{WpdAgentV4Shot::Mat};
    WpdAgentV4Decision decision{WpdAgentV4Decision::Quit};
    std::uint32_t seen_flow_serial{0};
    std::uint32_t seen_outcome_id{0};
};

[[nodiscard]] inline WpdAgentV4PressPayload WpdAgentV4PressPayloadOf(const WpdAgentV4Request& request) {
    WpdAgentV4PressPayload press;
    press.press = request.press;
    press.press_id = request.press_id;
    press.camera_alias = request.camera_alias;
    press.direction = request.direction;
    press.size = request.size;
    press.seen_serial = request.seen_serial;
    press.seen_hold_serial = request.seen_hold_serial;
    press.seen_settings_serial = request.seen_settings_serial;
    press.shot = request.shot;
    press.decision = request.decision;
    press.seen_flow_serial = request.seen_flow_serial;
    press.seen_outcome_id = request.seen_outcome_id;
    return press;
}

// A refusal as it is read. `code` is there exactly for PressNotAllowed.
struct WpdAgentV4RefusalPayload {
    std::string detail;
    std::optional<WpdAgentV4PressCode> code;
};

// The hello of an Agent, made from what is fixed while the Agent runs: the
// registered aliases (the first is the reference camera), the sentences for the
// sizes of a step and the sentence of each refusal code.
[[nodiscard]] inline WpdAgentV4HelloPayload MakeWpdAgentV4Hello(
    const std::vector<std::string>& registered_aliases, const std::vector<WpdAgentV2StepSizeText>& sizes,
    const std::vector<WpdAgentV4PressRefusalText>& press_refusals) {
    WpdAgentV4HelloPayload hello;
    hello.cameras = registered_aliases;
    if (!registered_aliases.empty()) {
        hello.movable_cameras.assign(registered_aliases.begin() + 1, registered_aliases.end());
    }
    hello.sizes = sizes;
    hello.press_refusals = press_refusals;
    return hello;
}

// ---------------------------------------------------------------------------
// The rules of a hello and of a state (the checks of the client, shared with
// the writers so that the Agent cannot send what the client refuses)
// ---------------------------------------------------------------------------

[[nodiscard]] inline const char* CheckWpdAgentV4Hello(const WpdAgentV4HelloPayload& hello) {
    if (hello.stage != kWpdAgentV4Stage) return "the stage is not the supported stage";
    if (!IsValidWpdAgentAliasList(hello.cameras)) return "the camera alias list is not allowed";
    if (hello.movable_cameras.size() + 1U != hello.cameras.size()) {
        return "the movable cameras are not the cameras without the first one";
    }
    for (std::size_t index = 0; index < hello.movable_cameras.size(); ++index) {
        if (hello.movable_cameras[index] != hello.cameras[index + 1U]) {
            return "the movable cameras are not the cameras without the first one";
        }
    }
    if (hello.sizes.size() != kWpdAgentV2StepSizes.size()) return "the size table is not the fixed table";
    for (std::size_t index = 0; index < hello.sizes.size(); ++index) {
        if (hello.sizes[index].size != kWpdAgentV2StepSizes[index]) return "the size table is not the fixed table";
        if (!IsWpdAgentV4DisplayText(hello.sizes[index].text)) return "an amount text is not allowed";
    }
    // Check 15: one sentence for every code, in the order of the codes, and no alias in them.
    if (hello.press_refusals.size() != kWpdAgentV4PressCodeNames.size()) {
        return "the refusal table does not hold every code once in the order of the codes";
    }
    for (std::size_t index = 0; index < hello.press_refusals.size(); ++index) {
        if (hello.press_refusals[index].code != static_cast<WpdAgentV4PressCode>(index)) {
            return "the refusal table does not hold every code once in the order of the codes";
        }
        if (!IsWpdAgentV4DisplayText(hello.press_refusals[index].text)) return "a refusal sentence is not allowed";
    }
    return nullptr;
}

namespace wpd_agent_v4_detail {

using wpd_agent_v3_detail::CheckRows;

[[nodiscard]] inline const WpdAgentV4PressStatus* PressRow(const WpdAgentV4StatePayload& state, WpdAgentV4Press press) {
    for (const auto& row : state.presses) {
        if (row.press == press) return &row;
    }
    return nullptr;
}

// True when the calibration offers the choice (and, when asked, it is enabled).
[[nodiscard]] inline bool HasChoice(const WpdAgentV4Calibration& calibration, WpdAgentV4CalibrationAction action,
                                    bool must_be_enabled) {
    for (const auto& choice : calibration.choices) {
        if (choice.action == action) return !must_be_enabled || choice.enabled;
    }
    return false;
}

[[nodiscard]] inline bool CamerasAllStopped(const std::vector<WpdAgentCameraStatus>& cameras) {
    return std::all_of(cameras.begin(), cameras.end(), [](const WpdAgentCameraStatus& camera) {
        return camera.state == WpdAgentCameraState::Stopped;
    });
}

// The state as the rules of v3 read it, so that the rules v4 does not change are
// applied by the v3 function and not written again. What v4 changes is not in the
// view and is checked by this header's own functions:
//   - the press table has the first seven presses (the order is checked before);
//   - capture.allowed carries a code that satisfies the rule of v3 for the same
//     facts (a code that only v4 has is replaced by the one that v3 expects);
//   - the result of a calibration shot that ended with no composite has the retake
//     choice that v3 requires, because v4 requires it to be empty (check 26).
[[nodiscard]] inline WpdAgentV3StatePayload V3ViewOf(const WpdAgentV4StatePayload& state) {
    WpdAgentV3StatePayload view;
    view.cameras = state.cameras;
    view.composite = state.composite;
    view.placement = state.placement;
    view.level = state.level;
    view.step_cameras = state.step_cameras;
    view.holds = state.holds;
    view.holds_readable = state.holds_readable;
    view.settings = state.settings;
    for (std::size_t index = 0; index < kWpdAgentV3Presses.size() && index < state.presses.size(); ++index) {
        const auto& press = state.presses[index];
        view.presses.push_back(WpdAgentV3PressStatus{kWpdAgentV3Presses[index], press.allowed, press.reason});
    }
    view.capture.status = state.capture.status;
    view.capture.rows = state.capture.rows;
    view.capture.allowed.allowed = state.capture.allowed.allowed;
    view.capture.allowed.reason = state.capture.allowed.reason;
    if (!state.capture.allowed.allowed) {
        view.capture.allowed.code =
            IsWpdAgentV3CaptureRunning(state.capture.status) ? WpdAgentV3PressCode::CaptureRunning
            : !state.holds.empty()                           ? WpdAgentV3PressCode::CameraHold
            : !state.holds_readable                          ? WpdAgentV3PressCode::HoldRecordUnreadable
                                                             : WpdAgentV3PressCode::LiveNotRunning;
    }
    view.capture.result = state.capture.result;
    if (view.capture.result.has_value() && IsWpdAgentV4CalibrationShot(state.capture.purpose) &&
        view.capture.result->kind == WpdAgentV3ResultKind::None && view.capture.result->choices.empty()) {
        view.capture.result->choices.push_back(WpdAgentV3Choice::Retake);
    }
    return view;
}

// Checks 3, 4, 10, 13, 20 and 26: what v4 changes in the capture.
[[nodiscard]] inline const char* CheckCapture(const WpdAgentV4StatePayload& state) {
    const WpdAgentV4Capture& capture = state.capture;
    const bool running = IsWpdAgentV3CaptureRunning(capture.status);
    const WpdAgentV4PressStatus* capture_row = PressRow(state, WpdAgentV4Press::CapturePair);
    if (capture_row == nullptr) return "the press table is not the fixed table";

    // Check 3.
    if (capture.allowed.allowed == capture.allowed.code.has_value()) {
        return "the code of capture.allowed is empty exactly when it is allowed";
    }
    if (capture.allowed.code.has_value() &&
        !IsWpdAgentV4PressCodeOf(WpdAgentV4Press::CapturePair, *capture.allowed.code)) {
        return "the code of capture.allowed is not a code of CapturePair";
    }

    // Check 4.
    if (running) {
        if (!state.holds.empty()) return "a hold is listed while a capture runs";
        if (capture.allowed.code != WpdAgentV4PressCode::CaptureRunning) {
            return "the code of capture.allowed is not captureRunning while a capture runs";
        }
    } else if (state.calibration.phase != WpdAgentV4CalibrationPhase::Idle) {
        if (capture.allowed.allowed || capture.allowed.code != WpdAgentV4PressCode::Calibrating) {
            return "the code of capture.allowed is not calibrating while the calibration is open";
        }
    } else if (!state.holds.empty() && capture.allowed.code != WpdAgentV4PressCode::CameraHold) {
        return "the code of capture.allowed is not cameraHold while a hold is up";
    }
    if (!state.holds_readable) {
        if (!state.holds.empty()) return "a hold is listed although the holds cannot be read";
        if (!running && state.calibration.phase == WpdAgentV4CalibrationPhase::Idle &&
            capture.allowed.code != WpdAgentV4PressCode::HoldRecordUnreadable) {
            return "the code of capture.allowed is not holdRecordUnreadable although the holds cannot be read";
        }
    }

    // Check 13: while a capture runs, only StopLive may be allowed (the five presses of the calibration too).
    if (running) {
        for (const auto& press : state.presses) {
            if (press.press != WpdAgentV4Press::StopLive && press.allowed) {
                return "a press other than StopLive is allowed while a capture runs";
            }
        }
    }

    // Check 10: ReturnToAutomatic is not allowed while the calibration is open (the rest is the rule of v3).
    const WpdAgentV4PressStatus* return_row = PressRow(state, WpdAgentV4Press::ReturnToAutomatic);
    if (return_row != nullptr && return_row->allowed && state.calibration.phase != WpdAgentV4CalibrationPhase::Idle) {
        return "ReturnToAutomatic is allowed while the calibration is open";
    }

    // Check 20: the purpose and the status.
    using Purpose = WpdAgentV4CapturePurpose;
    using Status = WpdAgentV3CaptureStatus;
    if ((capture.status == Status::None) != (capture.purpose == Purpose::None)) {
        return "the purpose is none exactly when the capture status is none";
    }
    switch (capture.status) {
    case Status::None:
        break;
    case Status::StoppingLive:
    case Status::Capturing:
        if (capture.purpose != Purpose::Pair && capture.purpose != Purpose::CalibrationMat &&
            capture.purpose != Purpose::CalibrationDrawing) {
            return "the purpose does not fit a capture that is taking the shots";
        }
        break;
    case Status::Composing:
        if (capture.purpose != Purpose::Pair && capture.purpose != Purpose::CalibrationDrawing &&
            capture.purpose != Purpose::CalibrationDecided) {
            return "the purpose does not fit a capture that is composing";
        }
        break;
    case Status::Ended:
        break;
    }

    // Check 26 (the part of the result): a calibration shot that ended with no composite has no choice.
    if (capture.result.has_value() && IsWpdAgentV4CalibrationShot(capture.purpose) &&
        capture.result->kind == WpdAgentV3ResultKind::None && !capture.result->choices.empty()) {
        return "the result of a calibration shot that made no composite has a choice";
    }
    return nullptr;
}

[[nodiscard]] inline std::vector<WpdAgentV4CalibrationAction> ExpectedChoices(const WpdAgentV4Calibration& calibration) {
    using Phase = WpdAgentV4CalibrationPhase;
    using Action = WpdAgentV4CalibrationAction;
    switch (calibration.phase) {
    case Phase::Idle: return {Action::Open};
    case Phase::Guide: return {Action::ShootMat, Action::Leave};
    case Phase::AwaitingDrawing: return {Action::ShootDrawing, Action::Leave};
    case Phase::Computing: return {Action::Abort};
    case Phase::Result:
        if (!calibration.outcome.has_value()) return {};
        switch (calibration.outcome->verdict) {
        case WpdAgentV4Verdict::Usable: return {Action::Use, Action::Retake, Action::Quit};
        case WpdAgentV4Verdict::UsableUnverified: return {Action::UseUnchecked, Action::Retake, Action::Quit};
        case WpdAgentV4Verdict::Unusable: return {Action::Retake, Action::Quit};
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

[[nodiscard]] inline bool IsDisablable(WpdAgentV4CalibrationAction action) noexcept {
    return action == WpdAgentV4CalibrationAction::Open || action == WpdAgentV4CalibrationAction::ShootMat ||
           action == WpdAgentV4CalibrationAction::ShootDrawing || action == WpdAgentV4CalibrationAction::Abort;
}

[[nodiscard]] inline const char* CheckOutcome(const WpdAgentV4CalibrationOutcome& outcome) {
    if (outcome.outcome_id < 1U || outcome.outcome_id > kWpdAgentV4MaxCounter) {
        return "an outcome id is out of range";
    }
    if (!IsWpdAgentV3RunId(outcome.run_id)) return "the run id of the outcome does not have the form run-<digits>-<digits>";
    // Both ways: usableUnverified exactly when the kind is unchecked or lineNotMet.
    if ((outcome.verdict == WpdAgentV4Verdict::UsableUnverified) !=
        (outcome.unverified_kind != WpdAgentV4UnverifiedKind::None)) {
        return "the unverified kind and the verdict disagree";
    }
    if (outcome.images.size() > kWpdAgentV4MaxOutcomeImages) return "there are more outcome images than the limit";
    bool sample = false;
    std::unordered_set<int> parts;
    for (const auto& image : outcome.images) {
        if (!parts.insert(static_cast<int>(image.part)).second) return "an outcome image part is given twice";
        if (image.part == WpdAgentV4ImagePart::Sample) sample = true;
        if (!IsWpdAgentV3Sha256(image.sha256)) return "an outcome image digest is not 64 hex characters";
        if (image.bytes < 1U || image.bytes > kWpdAgentV4MaxCounter) return "an outcome image size is out of range";
    }
    if (outcome.seam_columns.has_value() != sample) return "the seam columns are there exactly when the sample image is";
    if (outcome.verdict != WpdAgentV4Verdict::Unusable && !sample) return "a usable outcome has no sample image";
    if (outcome.seam_columns.has_value()) {
        if (outcome.seam_columns->new_px > kWpdAgentV4MaxCounter ||
            (outcome.seam_columns->previous_px.has_value() &&
             *outcome.seam_columns->previous_px > kWpdAgentV4MaxCounter)) {
            return "a seam column of the outcome is out of range";
        }
    }
    return nullptr;
}

// Checks 16 to 23 and the texts of the calibration (check 24), and the checks 17 and 18 that tie the press table to it.
[[nodiscard]] inline const char* CheckCalibration(const WpdAgentV4StatePayload& state) {
    using Phase = WpdAgentV4CalibrationPhase;
    using Action = WpdAgentV4CalibrationAction;
    using Status = WpdAgentV3CaptureStatus;
    using Purpose = WpdAgentV4CapturePurpose;
    const WpdAgentV4Calibration& calibration = state.calibration;
    const WpdAgentV4Capture& capture = state.capture;
    const Phase phase = calibration.phase;
    const bool idle = phase == Phase::Idle;

    // Check 23: the serial.
    if (calibration.flow_serial < 1U || calibration.flow_serial > kWpdAgentV4MaxCounter) {
        return "the flow serial is out of range";
    }

    // Check 16: the rows.
    if (calibration.entry_rows.empty()) return "the entry rows are empty";
    if (const char* reason = CheckRows(calibration.entry_rows, true)) return reason;
    if (const char* reason = CheckRows(calibration.rows, true)) return reason;
    if (!idle && calibration.rows.empty()) return "a calibration step that is not idle has no rows";
    const bool expected_busy = phase == Phase::CapturingMat || phase == Phase::CapturingDrawing ||
                               phase == Phase::Computing || phase == Phase::Committing || phase == Phase::Composing;
    if (calibration.busy != expected_busy) return "the busy mark does not fit the calibration step";

    // Check 19 (presence), then the choices (check 16).
    if (calibration.outcome.has_value() != (phase == Phase::Result || phase == Phase::Committing)) {
        return "the outcome is there exactly in the steps result and committing";
    }
    if (calibration.outcome.has_value()) {
        if (const char* reason = CheckOutcome(*calibration.outcome)) return reason;
    }
    if (calibration.choices.size() > kWpdAgentV4MaxCalibrationChoices) return "there are more choices than the limit";
    const std::vector<Action> expected = ExpectedChoices(calibration);
    if (calibration.choices.size() != expected.size()) return "the choices do not fit the calibration step";
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const WpdAgentV4CalibrationChoice& choice = calibration.choices[index];
        if (choice.action != expected[index]) return "the choices do not fit the calibration step";
        // Check 17: enabled exactly when there is no reason; only some choices may be disabled; only quit is safe.
        if (!IsWpdAgentV4DisplayText(choice.label)) return "a choice label is not allowed";
        if (!IsWpdAgentV4DisplayText(choice.reason, true)) return "a choice reason is not allowed";
        if (choice.enabled != choice.reason.empty()) return "the reason and the enabled flag of a choice disagree";
        if (!choice.enabled && !IsDisablable(choice.action)) return "a choice that cannot be disabled is disabled";
        if (choice.safe && choice.action != Action::Quit) return "a choice other than quit is the safe one";
    }

    // Check 16: the capture and the cameras in each step.
    switch (phase) {
    case Phase::Idle:
        break;
    case Phase::Guide:
        if (capture.status != Status::None && capture.status != Status::Ended) {
            return "the capture status does not fit the guide step";
        }
        break;
    case Phase::CapturingMat:
    case Phase::CapturingDrawing:
        if (capture.status != Status::StoppingLive && capture.status != Status::Capturing) {
            return "the capture status does not fit a calibration shot";
        }
        if (capture.purpose != (phase == Phase::CapturingMat ? Purpose::CalibrationMat : Purpose::CalibrationDrawing)) {
            return "the purpose does not fit the calibration step";
        }
        break;
    case Phase::Composing:
        if (capture.status != Status::Composing) return "the capture status does not fit the composing step";
        if (capture.purpose != Purpose::CalibrationDecided && capture.purpose != Purpose::CalibrationDrawing) {
            return "the purpose does not fit the calibration step";
        }
        break;
    case Phase::AwaitingDrawing:
    case Phase::Computing:
    case Phase::Result:
    case Phase::Committing:
        if (capture.status != Status::None) return "the capture status does not fit the calibration step";
        break;
    }
    if ((phase == Phase::Computing || phase == Phase::Result || phase == Phase::Committing ||
         phase == Phase::Composing) &&
        !CamerasAllStopped(state.cameras)) {
        return "a camera is not stopped in a step that stops the live";
    }

    // Check 17: the press table follows the choices.
    const auto row_allowed = [&state](WpdAgentV4Press press) {
        const WpdAgentV4PressStatus* row = PressRow(state, press);
        return row != nullptr && row->allowed;
    };
    if (row_allowed(WpdAgentV4Press::RecalibrationOpen) != HasChoice(calibration, Action::Open, true)) {
        return "the RecalibrationOpen row does not follow the open choice";
    }
    if (row_allowed(WpdAgentV4Press::RecalibrationShoot) !=
        (HasChoice(calibration, Action::ShootMat, true) || HasChoice(calibration, Action::ShootDrawing, true))) {
        return "the RecalibrationShoot row does not follow the shoot choices";
    }
    if (row_allowed(WpdAgentV4Press::RecalibrationAbort) != HasChoice(calibration, Action::Abort, true)) {
        return "the RecalibrationAbort row does not follow the abort choice";
    }
    if (row_allowed(WpdAgentV4Press::RecalibrationDecide) !=
        (HasChoice(calibration, Action::Use, false) || HasChoice(calibration, Action::UseUnchecked, false) ||
         HasChoice(calibration, Action::Retake, false) || HasChoice(calibration, Action::Quit, false))) {
        return "the RecalibrationDecide row does not follow the deciding choices";
    }
    if (row_allowed(WpdAgentV4Press::RecalibrationLeave) != HasChoice(calibration, Action::Leave, false)) {
        return "the RecalibrationLeave row does not follow the leave choice";
    }

    // Check 18: the presses of v3 while the calibration is open.
    if (!idle) {
        for (const WpdAgentV4Press press :
             {WpdAgentV4Press::StepPosition, WpdAgentV4Press::CapturePair, WpdAgentV4Press::ReturnToAutomatic,
              WpdAgentV4Press::ReleaseCameraHold, WpdAgentV4Press::ApproveCaptureSettings}) {
            if (row_allowed(press)) return "a press that the open calibration refuses is allowed";
        }
        if (row_allowed(WpdAgentV4Press::StartLive) && phase != Phase::Guide && phase != Phase::AwaitingDrawing) {
            return "StartLive is allowed in a calibration step that does not accept it";
        }
    }

    // Check 21: the condition in force.
    const WpdAgentV4InForce& in_force = calibration.in_force;
    if (in_force.sequence.has_value() && (*in_force.sequence < 1U || *in_force.sequence > kWpdAgentV4MaxSequence)) {
        return "the sequence of the condition in force is out of range";
    }
    if (!IsWpdAgentV4DisplayText(in_force.chip, true)) return "the chip of the condition in force is not allowed";
    const bool chip_mark = in_force.mark == WpdAgentV4Mark::Unchecked ||
                           in_force.mark == WpdAgentV4Mark::LineNotMet ||
                           in_force.mark == WpdAgentV4Mark::Unknown;
    if (in_force.chip.empty() == chip_mark) return "the chip is there exactly when the mark is unchecked, lineNotMet or unknown";
    if (const char* reason = CheckRows(in_force.rows, true)) return reason;
    if (in_force.rows.size() != (chip_mark ? 1U : 0U)) return "the rows of the condition in force do not fit the chip";
    if (!in_force.sequence.has_value() && in_force.mark != WpdAgentV4Mark::NotCalibrated) {
        return "a condition in force without a sequence is not marked notCalibrated";
    }
    if (state.placement.source == WpdAgentV3PlacementSource::None && in_force.sequence.has_value()) {
        return "a condition in force has a sequence although there is no condition";
    }

    // Check 22: the suggestion.
    if (calibration.suggest.has_value()) {
        if (!idle) return "a suggestion is given outside the idle step";
        if (calibration.suggest->empty()) return "a suggestion has no row";
        if (const char* reason = CheckRows(*calibration.suggest, true)) return reason;
    }
    return nullptr;
}

// Check 12, closed by v4: the figure that a state of the photo tilt may have. A parallel tilt is a dot, a tilted one
// and one beyond the limit are an arrow (one of the eight), and one that is not there or was refused has no figure.
// (The text and the old mark of a tilt are the rules of v3.)
[[nodiscard]] inline const char* CheckPhotoTilts(const WpdAgentV4StatePayload& state) {
    using State = WpdAgentV3PhotoTiltState;
    using Figure = WpdAgentV3PhotoTiltFigure;
    for (const auto& entry : state.level) {
        const Figure figure = entry.photo_tilt.figure;
        const bool arrow = figure != Figure::None && figure != Figure::Dot;
        bool fits = false;
        switch (entry.photo_tilt.state) {
        case State::Parallel: fits = figure == Figure::Dot; break;
        case State::Tilted:
        case State::Beyond: fits = arrow; break;
        case State::None:
        case State::Refused: fits = figure == Figure::None; break;
        }
        if (!fits) return "the figure of a photo tilt does not fit its state";
    }
    return nullptr;
}

} // namespace wpd_agent_v4_detail

// The rules of a state payload: the checks 3 to 14 of v3 with the changes of v4,
// and the checks 15 to 26 of the document. Returns nullptr when it is consistent,
// otherwise a fixed sentence naming the rule. `registered_aliases`, when given, is
// the list `hello` returned: the cameras and the level entries must be exactly
// that list in that order.
//
// The life of the live after a capture or a calibration is not checked here (the
// document keeps it out of the checks of the client).
[[nodiscard]] inline const char* CheckWpdAgentV4StateRule(
    const WpdAgentV4StatePayload& state, const std::vector<std::string>* registered_aliases) {
    using namespace wpd_agent_v4_detail;

    // Check 15 (the press table of a state): twelve presses, in the order of `hello`.
    if (state.presses.size() != kWpdAgentV4Presses.size()) return "the press table is not the fixed table";
    for (std::size_t index = 0; index < state.presses.size(); ++index) {
        const auto& press = state.presses[index];
        if (press.press != kWpdAgentV4Presses[index]) return "the press table is not the fixed table";
        if (press.allowed != press.reason.empty()) return "the reason and the allowed flag disagree";
        if (!IsWpdAgentV4DisplayText(press.reason, true)) return "a reason is not allowed";
    }
    if (const char* reason = CheckCapture(state)) return reason;
    if (const char* reason = CheckCalibration(state)) return reason;
    if (const char* reason = CheckPhotoTilts(state)) return reason;
    // The rules of v3 that v4 does not change, on the same facts.
    return CheckWpdAgentV3State(V3ViewOf(state), registered_aliases);
}

// The Agent's own check of a state before it is sent, the same rules as the reader of the client applies (v3's CheckWpdAgentV3State
// in its place): empty when the state keeps them, otherwise a fixed sentence that names the rule. The session answers AgentFailure
// for a state that breaks one. `registered_aliases` may be null.
[[nodiscard]] inline std::optional<std::string> CheckWpdAgentV4State(
    const WpdAgentV4StatePayload& state, const std::vector<std::string>* registered_aliases) {
    if (const char* reason = CheckWpdAgentV4StateRule(state, registered_aliases)) return std::string(reason);
    return std::nullopt;
}

// The order of the holds that the Agent writes (the document's order; the reader
// does not refuse another order): that of v3.
[[nodiscard]] inline bool WpdAgentV4HoldsInOrder(const WpdAgentV4StatePayload& state) {
    WpdAgentV3StatePayload view;
    view.cameras = state.cameras;
    view.holds = state.holds;
    return WpdAgentV3HoldsInOrder(view);
}

// ---------------------------------------------------------------------------
// Builders (the writing side of both directions)
// ---------------------------------------------------------------------------

[[nodiscard]] inline std::string BuildWpdAgentV4Request(const WpdAgentV4Request& request) {
    using namespace wpd_agent_v4_detail;
    RequireBuild(IsWpdAgentRequestId(request.request_id));
    std::string payload;
    switch (request.operation) {
    case WpdAgentV4Operation::Hello:
    case WpdAgentV4Operation::State:
    case WpdAgentV4Operation::CompositeFrame:
        payload = "{}";
        break;
    case WpdAgentV4Operation::Press:
        RequireBuild(IsWpdAgentPressId(request.press_id));
        payload = "{\"press\":" + Quote(WpdAgentV4PressName(request.press)) + ",\"pressId\":" + Quote(request.press_id);
        if (request.press == WpdAgentV4Press::StepPosition) {
            RequireBuild(IsWpdAgentCameraAlias(request.camera_alias));
            payload += ",\"cameraAlias\":" + Quote(request.camera_alias);
            payload += ",\"direction\":" + Quote(WpdAgentV2DirectionName(request.direction));
            payload += ",\"size\":" + Quote(WpdAgentV2StepSizeName(request.size));
        }
        if (PressHasSeenSerial(request.press)) {
            RequireBuild(request.seen_serial <= kWpdAgentV4MaxCounter);
            payload += ",\"seenSerial\":" + Number(request.seen_serial);
        }
        if (request.press == WpdAgentV4Press::ReleaseCameraHold) {
            RequireBuild(request.seen_hold_serial >= 1U && request.seen_hold_serial <= kWpdAgentV4MaxCounter);
            payload += ",\"seenHoldSerial\":" + Number(request.seen_hold_serial);
        }
        if (request.press == WpdAgentV4Press::ApproveCaptureSettings) {
            RequireBuild(request.seen_settings_serial >= 1U && request.seen_settings_serial <= kWpdAgentV4MaxCounter);
            payload += ",\"seenSettingsSerial\":" + Number(request.seen_settings_serial);
        }
        if (request.press == WpdAgentV4Press::RecalibrationShoot) {
            payload += ",\"shot\":" + Quote(WpdAgentV4ShotName(request.shot));
        }
        if (request.press == WpdAgentV4Press::RecalibrationDecide) {
            payload += ",\"decision\":" + Quote(WpdAgentV4DecisionName(request.decision));
        }
        if (PressHasSeenFlowSerial(request.press)) {
            RequireBuild(request.seen_flow_serial >= 1U && request.seen_flow_serial <= kWpdAgentV4MaxCounter);
            payload += ",\"seenFlowSerial\":" + Number(request.seen_flow_serial);
        }
        if (request.press == WpdAgentV4Press::RecalibrationDecide) {
            RequireBuild(request.seen_outcome_id >= 1U && request.seen_outcome_id <= kWpdAgentV4MaxCounter);
            payload += ",\"seenOutcomeId\":" + Number(request.seen_outcome_id);
        }
        payload += "}";
        break;
    case WpdAgentV4Operation::Frame:
        RequireBuild(IsWpdAgentCameraAlias(request.camera_alias));
        payload = "{\"cameraAlias\":" + Quote(request.camera_alias) + "}";
        break;
    }
    RequireBuild(!payload.empty());
    std::string output;
    output += "{\"schemaVersion\":" + Quote(kWpdAgentV4SchemaVersion);
    output += ",\"simulation\":false,\"marker\":" + Quote(kWpdAgentMarker);
    output += ",\"requestId\":" + Quote(request.request_id);
    output += ",\"operation\":" + Quote(WpdAgentV2OperationName(request.operation));
    output += ",\"payload\":" + payload + "}";
    RequireBuild(output.size() <= kWpdAgentMaxRequestBytes);
    return output;
}

// A refusal that carries only its sentence. Always succeeds: an id that has the
// wrong shape becomes "rejected", and the sentence is the fixed one for the code.
// PressNotAllowed needs the code of the press (BuildWpdAgentV4PressNotAllowed);
// asked for here without it, the answer is AgentFailure, so that a refusal
// without its code is never sent.
[[nodiscard]] inline std::string BuildWpdAgentV4Rejection(WpdAgentV4Rejection rejection, std::string_view request_id) {
    using namespace wpd_agent_v4_detail;
    if (rejection == WpdAgentV4Rejection::PressNotAllowed) rejection = WpdAgentV4Rejection::AgentFailure;
    const std::string_view safe_id = IsWpdAgentRequestId(request_id) ? request_id : kWpdAgentRejectedRequestId;
    std::string output = ResponsePrefix(safe_id, false, WpdAgentV4RejectionCode(rejection));
    output += "{\"detail\":" + Quote(WpdAgentV4RejectionDetail(rejection)) + "}}";
    return output;
}

// The refusal of a press that the session does not allow now, with its code.
// Throws WpdAgentBuildError when the code is not one of the codes of the press.
[[nodiscard]] inline std::string BuildWpdAgentV4PressNotAllowed(
    std::string_view request_id, WpdAgentV4Press press, WpdAgentV4PressCode code) {
    using namespace wpd_agent_v4_detail;
    RequireBuild(IsWpdAgentV4PressCodeOf(press, code));
    const std::string_view safe_id = IsWpdAgentRequestId(request_id) ? request_id : kWpdAgentRejectedRequestId;
    std::string output = ResponsePrefix(safe_id, false, WpdAgentV4RejectionCode(WpdAgentV4Rejection::PressNotAllowed));
    output += "{\"detail\":" + Quote(WpdAgentV4RejectionDetail(WpdAgentV4Rejection::PressNotAllowed));
    output += ",\"code\":" + Quote(WpdAgentV4PressCodeName(code)) + "}}";
    return output;
}

namespace wpd_agent_v4_detail {

using wpd_agent_v3_detail::AppendConfirm;
using wpd_agent_v3_detail::AppendResult;
using wpd_agent_v3_detail::AppendRows;

inline void AppendCalibration(std::string& output, const WpdAgentV4Calibration& calibration) {
    output += "{\"phase\":" + Quote(WpdAgentV4CalibrationPhaseName(calibration.phase));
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
        output += "{\"action\":" + Quote(WpdAgentV4CalibrationActionName(choice.action));
        output += ",\"label\":" + Quote(choice.label);
        output += choice.enabled ? ",\"enabled\":true" : ",\"enabled\":false";
        output += ",\"reason\":" + Quote(choice.reason);
        output += choice.safe ? ",\"safe\":true}" : ",\"safe\":false}";
    }
    output += "],\"outcome\":";
    if (calibration.outcome.has_value()) {
        const WpdAgentV4CalibrationOutcome& outcome = *calibration.outcome;
        output += "{\"outcomeId\":" + Number(outcome.outcome_id);
        output += ",\"verdict\":" + Quote(WpdAgentV4VerdictName(outcome.verdict));
        output += ",\"unverifiedKind\":" + Quote(WpdAgentV4UnverifiedKindName(outcome.unverified_kind));
        output += ",\"runId\":" + Quote(outcome.run_id);
        output += ",\"images\":[";
        for (std::size_t index = 0; index < outcome.images.size(); ++index) {
            const auto& image = outcome.images[index];
            if (index != 0) output += ',';
            output += "{\"part\":" + Quote(WpdAgentV4ImagePartName(image.part));
            output += ",\"sha256\":" + Quote(image.sha256);
            output += ",\"bytes\":" + Number(image.bytes) + "}";
        }
        output += "],\"seamColumns\":";
        if (outcome.seam_columns.has_value()) {
            output += "{\"newPx\":" + Number(outcome.seam_columns->new_px);
            output += ",\"previousPx\":" +
                      (outcome.seam_columns->previous_px.has_value() ? Number(*outcome.seam_columns->previous_px)
                                                                      : std::string("null")) + "}";
        } else {
            output += "null";
        }
        output += "}";
    } else {
        output += "null";
    }
    const WpdAgentV4InForce& in_force = calibration.in_force;
    output += ",\"inForce\":{\"sequence\":" +
              (in_force.sequence.has_value() ? Number(*in_force.sequence) : std::string("null"));
    output += ",\"mark\":" + Quote(WpdAgentV4MarkName(in_force.mark));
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
    output += "}";
}

} // namespace wpd_agent_v4_detail

[[nodiscard]] inline std::string BuildWpdAgentV4HelloResponse(
    std::string_view request_id, const WpdAgentV4HelloPayload& hello) {
    using namespace wpd_agent_v4_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV4Hello(hello) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultHello);
    output += "{\"stage\":" + Number(hello.stage) + ",\"cameras\":[";
    for (std::size_t index = 0; index < hello.cameras.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(hello.cameras[index]);
    }
    output += "],\"presses\":[";
    for (std::size_t index = 0; index < kWpdAgentV4Presses.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(WpdAgentV4PressName(kWpdAgentV4Presses[index]));
    }
    output += "],\"stepPosition\":{\"cameras\":[";
    for (std::size_t index = 0; index < hello.movable_cameras.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(hello.movable_cameras[index]);
    }
    output += "],\"directions\":[";
    for (std::size_t index = 0; index < kWpdAgentV2Directions.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(WpdAgentV2DirectionName(kWpdAgentV2Directions[index]));
    }
    output += "],\"sizes\":[";
    for (std::size_t index = 0; index < hello.sizes.size(); ++index) {
        if (index != 0) output += ',';
        output += "{\"size\":" + Quote(WpdAgentV2StepSizeName(hello.sizes[index].size));
        output += ",\"text\":" + Quote(hello.sizes[index].text) + "}";
    }
    output += "]},\"pressRefusals\":[";
    for (std::size_t index = 0; index < hello.press_refusals.size(); ++index) {
        if (index != 0) output += ',';
        output += "{\"code\":" + Quote(WpdAgentV4PressCodeName(hello.press_refusals[index].code));
        output += ",\"text\":" + Quote(hello.press_refusals[index].text) + "}";
    }
    output += "]}}";
    return output;
}

[[nodiscard]] inline std::string BuildWpdAgentV4StateResponse(
    std::string_view request_id, const WpdAgentV4StatePayload& state,
    const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v4_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsValidWpdAgentAliasList(registered_aliases));
    RequireBuild(CheckWpdAgentV4StateRule(state, &registered_aliases) == nullptr);
    RequireBuild(WpdAgentV4HoldsInOrder(state));
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultState);
    output += "{\"cameras\":[";
    for (std::size_t index = 0; index < state.cameras.size(); ++index) {
        const auto& camera = state.cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias);
        output += ",\"state\":" + Quote(WpdAgentCameraStateName(camera.state));
        output += ",\"frameCount\":" + Number(camera.frame_count);
        output += ",\"frameAgeMs\":" +
                  (camera.frame_age_ms.has_value() ? Number(*camera.frame_age_ms) : std::string("null"));
        output += ",\"failureText\":" + Quote(camera.failure_text) + "}";
    }
    output += "],\"presses\":[";
    for (std::size_t index = 0; index < state.presses.size(); ++index) {
        const auto& press = state.presses[index];
        if (index != 0) output += ',';
        output += "{\"press\":" + Quote(WpdAgentV4PressName(press.press));
        output += press.allowed ? ",\"allowed\":true" : ",\"allowed\":false";
        output += ",\"reason\":" + Quote(press.reason) + "}";
    }
    output += "],\"composite\":{\"status\":" + Quote(WpdAgentV2CompositeStatusName(state.composite.status));
    output += ",\"unconfirmed\":true";
    output += ",\"frameNumber\":" + Number(state.composite.frame_number);
    output += ",\"rows\":";
    AppendRows(output, state.composite.rows);
    output += "},\"placement\":{\"source\":" + Quote(WpdAgentV3PlacementSourceName(state.placement.source));
    output += ",\"serial\":" + Number(state.placement.serial) + "},\"level\":[";
    for (std::size_t index = 0; index < state.level.size(); ++index) {
        const auto& entry = state.level[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(entry.alias);
        output += ",\"position\":" + Quote(entry.position);
        output += ",\"mark\":" + Quote(WpdAgentV2LevelMarkName(entry.mark));
        output += ",\"text\":" + Quote(entry.text);
        output += ",\"photoTilt\":{\"state\":" + Quote(WpdAgentV3PhotoTiltStateName(entry.photo_tilt.state));
        output += ",\"figure\":" + Quote(WpdAgentV3PhotoTiltFigureName(entry.photo_tilt.figure));
        output += entry.photo_tilt.old ? ",\"old\":true" : ",\"old\":false";
        output += ",\"text\":[";
        for (std::size_t line = 0; line < entry.photo_tilt.text.size(); ++line) {
            if (line != 0) output += ',';
            output += Quote(entry.photo_tilt.text[line]);
        }
        output += "]}}";
    }
    output += "],\"stepPosition\":{\"cameras\":[";
    for (std::size_t index = 0; index < state.step_cameras.size(); ++index) {
        const auto& camera = state.step_cameras[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(camera.alias) + ",\"text\":" + Quote(camera.text) + "}";
    }
    const WpdAgentV4Capture& capture = state.capture;
    output += "]},\"capture\":{\"status\":" + Quote(WpdAgentV3CaptureStatusName(capture.status));
    output += ",\"purpose\":" + Quote(WpdAgentV4CapturePurposeName(capture.purpose));
    output += ",\"rows\":";
    AppendRows(output, capture.rows);
    output += ",\"allowed\":{\"allowed\":";
    output += capture.allowed.allowed ? "true" : "false";
    output += ",\"code\":" +
              Quote(capture.allowed.code.has_value() ? WpdAgentV4PressCodeName(*capture.allowed.code) : std::string_view{});
    output += ",\"reason\":" + Quote(capture.allowed.reason) + "},\"result\":";
    if (capture.result.has_value()) {
        AppendResult(output, *capture.result);
    } else {
        output += "null";
    }
    output += "},\"holds\":[";
    for (std::size_t index = 0; index < state.holds.size(); ++index) {
        const auto& hold = state.holds[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + (hold.alias.has_value() ? Quote(*hold.alias) : std::string("null"));
        output += ",\"kind\":" + Quote(WpdAgentV3HoldKindName(hold.kind));
        output += ",\"cause\":" +
                  (hold.cause.has_value() ? Quote(WpdAgentV3HoldCauseName(*hold.cause)) : std::string("null"));
        output += ",\"holdSerial\":" + Number(hold.hold_serial);
        output += ",\"rows\":";
        AppendRows(output, hold.rows);
        output += ",\"resultRows\":";
        AppendRows(output, hold.result_rows);
        output += ",\"action\":" + Quote(hold.action);
        output += ",\"confirm\":";
        AppendConfirm(output, hold.confirm);
        output += "}";
    }
    output += state.holds_readable ? "],\"holdsReadable\":true" : "],\"holdsReadable\":false";
    output += ",\"settings\":{\"status\":" + Quote(WpdAgentV3SettingsStatusName(state.settings.status));
    output += ",\"settingsSerial\":" + Number(state.settings.settings_serial);
    output += ",\"rows\":";
    AppendRows(output, state.settings.rows);
    output += ",\"action\":" + Quote(state.settings.action);
    output += ",\"confirm\":";
    AppendConfirm(output, state.settings.confirm);
    output += "},\"calibration\":";
    AppendCalibration(output, state.calibration);
    output += "}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

// The answer to an accepted press: the request's fields, unchanged.
[[nodiscard]] inline std::string BuildWpdAgentV4PressResponse(
    std::string_view request_id, const WpdAgentV4PressPayload& press) {
    using namespace wpd_agent_v4_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsWpdAgentPressId(press.press_id));
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultPress);
    output += "{\"press\":" + Quote(WpdAgentV4PressName(press.press)) + ",\"pressId\":" + Quote(press.press_id);
    if (press.press == WpdAgentV4Press::StepPosition) {
        RequireBuild(IsWpdAgentCameraAlias(press.camera_alias));
        output += ",\"cameraAlias\":" + Quote(press.camera_alias);
        output += ",\"direction\":" + Quote(WpdAgentV2DirectionName(press.direction));
        output += ",\"size\":" + Quote(WpdAgentV2StepSizeName(press.size));
    }
    if (PressHasSeenSerial(press.press)) {
        RequireBuild(press.seen_serial <= kWpdAgentV4MaxCounter);
        output += ",\"seenSerial\":" + Number(press.seen_serial);
    }
    if (press.press == WpdAgentV4Press::ReleaseCameraHold) {
        RequireBuild(press.seen_hold_serial >= 1U && press.seen_hold_serial <= kWpdAgentV4MaxCounter);
        output += ",\"seenHoldSerial\":" + Number(press.seen_hold_serial);
    }
    if (press.press == WpdAgentV4Press::ApproveCaptureSettings) {
        RequireBuild(press.seen_settings_serial >= 1U && press.seen_settings_serial <= kWpdAgentV4MaxCounter);
        output += ",\"seenSettingsSerial\":" + Number(press.seen_settings_serial);
    }
    if (press.press == WpdAgentV4Press::RecalibrationShoot) {
        output += ",\"shot\":" + Quote(WpdAgentV4ShotName(press.shot));
    }
    if (press.press == WpdAgentV4Press::RecalibrationDecide) {
        output += ",\"decision\":" + Quote(WpdAgentV4DecisionName(press.decision));
    }
    if (PressHasSeenFlowSerial(press.press)) {
        RequireBuild(press.seen_flow_serial >= 1U && press.seen_flow_serial <= kWpdAgentV4MaxCounter);
        output += ",\"seenFlowSerial\":" + Number(press.seen_flow_serial);
    }
    if (press.press == WpdAgentV4Press::RecalibrationDecide) {
        RequireBuild(press.seen_outcome_id >= 1U && press.seen_outcome_id <= kWpdAgentV4MaxCounter);
        output += ",\"seenOutcomeId\":" + Number(press.seen_outcome_id);
    }
    output += "}}";
    return output;
}

// The same rules as v3: `jpeg` is a decoded-and-accepted frame, never truncated.
[[nodiscard]] inline std::string BuildWpdAgentV4FrameResponse(
    std::string_view request_id, std::string_view camera_alias, std::uint32_t frame_number, std::uint32_t width,
    std::uint32_t height, std::span<const std::uint8_t> jpeg) {
    using namespace wpd_agent_v4_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsWpdAgentCameraAlias(camera_alias));
    RequireBuild(frame_number >= 1U && frame_number <= kWpdAgentV4MaxCounter);
    wpd_agent_v3_detail::RequirePicture(width, height, jpeg, kWpdAgentMaxFrameDimension, kWpdAgentMaxFrameBytes);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultFrame);
    output += "{\"cameraAlias\":" + Quote(camera_alias);
    output += ",\"frameNumber\":" + Number(frame_number);
    output += ",\"width\":" + Number(width);
    output += ",\"height\":" + Number(height);
    output += ",\"frameBytes\":" + std::to_string(jpeg.size());
    output += ",\"frameBase64\":" + Quote(EncodeWpdAgentBase64(jpeg)) + "}}";
    return output;
}

[[nodiscard]] inline std::string BuildWpdAgentV4CompositeFrameResponse(
    std::string_view request_id, std::uint32_t frame_number, std::uint32_t placement_serial, std::uint32_t width,
    std::uint32_t height, std::span<const std::uint8_t> jpeg) {
    using namespace wpd_agent_v4_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(frame_number >= 1U && frame_number <= kWpdAgentV4MaxCounter);
    RequireBuild(placement_serial <= kWpdAgentV4MaxCounter);
    wpd_agent_v3_detail::RequirePicture(width, height, jpeg, kWpdAgentV2MaxCompositeFrameDimension,
                                        kWpdAgentV2MaxCompositeFrameBytes);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultCompositeFrame);
    output += "{\"frameNumber\":" + Number(frame_number);
    output += ",\"placementSerial\":" + Number(placement_serial);
    output += ",\"width\":" + Number(width);
    output += ",\"height\":" + Number(height);
    output += ",\"frameBytes\":" + std::to_string(jpeg.size());
    output += ",\"frameBase64\":" + Quote(EncodeWpdAgentBase64(jpeg)) + "}}";
    return output;
}

} // namespace a0::phase0::experimental
