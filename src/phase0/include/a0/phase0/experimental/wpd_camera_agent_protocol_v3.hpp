#pragma once

// Codec for the WPD dual Camera Agent protocol `a0.camera-agent.wpd-dual.v3`
// (Issue #351, stage 3: the capture of a pair, the holds of the capture, the
// approval of the capture settings and the photo tilt of the levels). The wire
// format, limits, evaluation order and samples are specified in
// docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md and tests/fixtures/wpd-camera-agent-v3/.
//
// This header builds on the v1 and v2 headers, which it does not change: it uses
// the v1 value shapes, the strict JSON helpers and the base64 coding, and the v2
// types that v3 keeps as they are (the composite display, the hand step, the
// picture of a frame). It writes its own envelope, so a v2 reader and a v3 reader
// refuse each other's bytes at the protocol identity check.
//
// Like v1 and v2, this header only reads and writes bytes. It does not open a
// camera, a pipe, a file or a process, and it does not know the state of a
// session: whether a press is allowed (and with which code it is refused) is
// decided by the caller, which then asks this header to word the answer. It is
// not read by the Agent yet: the change that opens stage 3 is the one that
// includes it.
//
// This header holds the types, the limits, the request reader and the writers of
// the answers (what the Agent uses). Three more headers hold the rest:
//   - wpd_camera_agent_v3_text.hpp: the rules for the sentences that are shown.
//   - wpd_camera_agent_v3_press_judge.hpp: the press id ledger and the one
//     function that judges a press, and the order of the refusals of a capture.
//   - wpd_camera_agent_v3_response_reader.hpp: the strict reader of the answers
//     (the checks of the client), which the client side of the pipe mirrors.
//
// Rules held here, besides those of v2:
//   - A PressNotAllowed answer carries a code beside its fixed sentence, and the
//     code is one of the codes of the press that was refused. No other refusal
//     carries a code. `reason` stays a sentence.
//   - The sentences are made by the caller and checked here; a value that breaks
//     a rule is not sent: the builders throw instead.
//   - The run id and the SHA-256 of the images are the only identifiers, and
//     they are in their own fields only: a sentence that holds the run id of the
//     result is refused like any other identifier.

#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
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

inline constexpr std::string_view kWpdAgentV3SchemaVersion = "a0.camera-agent.wpd-dual.v3";

// The stage that a v3 hello answers with. It is not the Agent's stage constant
// (kWpdAgentStage of the v1 header), which this header does not touch.
inline constexpr std::uint32_t kWpdAgentV3Stage = 3;
inline constexpr std::uint32_t kWpdAgentV3MaxCounter = kWpdAgentV2MaxCounter;
// The joined AF area (optional, #442). The serial of the composite picture that was on the screen and answered is a whole number that a
// JSON number carries exactly in every reader, so it is at most 2^53 - 1 (the placement serial of the Agent counts further than the
// 2,147,483,647 that `compositeFrame` carries). The picture that is clicked is a composite picture, so its size is at most the
// largest composite picture the Agent sends (BuildWpdAgentV3CompositeFrameResponse checks the same limit).
inline constexpr std::uint64_t kWpdAgentV3MaxJoinedSerial = 9'007'199'254'740'991ULL;
inline constexpr std::uint32_t kWpdAgentV3MaxJoinedFrameDimension = kWpdAgentV2MaxCompositeFrameDimension;
// At most 16 rows in each list of rows (the limit of the composite rows of v2).
inline constexpr std::size_t kWpdAgentV3MaxRows = kWpdAgentV2MaxCompositeRows;
// A hold for each kind of hold of each camera, and one for all of them.
inline constexpr std::size_t kWpdAgentV3MaxHolds = 2U * kWpdAgentMaxCameras + 1U;
// The composite and one original for each camera.
inline constexpr std::size_t kWpdAgentV3MaxImages = kWpdAgentMaxCameras + 1U;
// The number of warning codes: a code is not given twice in one result.
inline constexpr std::size_t kWpdAgentV3MaxWarnings = 26;
inline constexpr std::size_t kWpdAgentV3MaxPhotoTiltLines = 2;
inline constexpr std::uint32_t kWpdAgentV3HoldSerialBits = 31;
// Provisional values (see the document), as in v2. The new presses are in the
// table of the control presses, but the three focus presses, which have a
// table of their own: a press of focus that is refused keeps its id, and many
// of them must not fill the table that a capture and a start need.
inline constexpr std::size_t kWpdAgentV3ControlLedgerCapacity = 65'536;
inline constexpr std::size_t kWpdAgentV3StepLedgerCapacity = 65'536;
inline constexpr std::size_t kWpdAgentV3FocusLedgerCapacity = 65'536;
// The optional camera settings press has a table of its own as well (provisional): the picks of the panel are many.
inline constexpr std::size_t kWpdAgentV3SettingsLedgerCapacity = 65'536;

// The base operations follow v2. Recording destination preparation, the camera settings, the seam view, the AF area, the
// calibration and the one-camera capture are optional: an Agent that does not offer them refuses them as an operation it does not
// know. The AF area has its fields here and its answer in wpd_camera_agent_v3_af_area.hpp; the one-camera capture has its press fields
// and the `oneCamera` field of a result here and its answer in wpd_camera_agent_v3_one_camera.hpp. The joined AF area (#442: one point
// on the merged picture moves the AF area of both cameras) has its operation `afAreaJoined` and its two presses here and its answer in
// wpd_camera_agent_v3_af_area_joined.hpp; the per-camera `afArea` and `MoveAfArea` above are not changed by it. The operation
// `afAreaMarks` (#442: the focus mark of each camera's own frame, for the colour of that frame on the picture of the camera) has its answer
// in wpd_camera_agent_v3_af_area_marks.hpp; it takes no field and changes no answer of the others. The operation `resultAdjust` (#445: the
// hand adjustment of the result screen, which makes the composite again from the saved photos) takes no field either; its answer is in
// wpd_camera_agent_v3_result_adjust.hpp and its press `AdjustResult` and the `revision` of a result are here. The operation
// `resultPreview` (#446: the three crops of the seam drawn again for the hand amount entered on the result screen, shown before the
// composite is made again) is the last of the table; it has its own part and its own answer in wpd_camera_agent_v3_result_preview.hpp,
// and it changes no field, no press and no answer of the others. The operation `readSendsEnded` (#451: whether the Agent sends nothing
// more to any camera, so that the operator app may close although StartLive is refused for good) is the last of the table; it takes no
// field, has no press and no refusal of its own, and its answer is `{"ended": bool}` (WpdAgentV3SendsEnded, below). It changes no field,
// no press, no answer and no refusal code of the others. The operation `compositeOverlap` (#454: the columns of the joined live picture that
// both cameras cover, row by row, for the band that a screen paints over that picture) is the last of the table; it takes no field, has no
// press and no refusal code of its own (it refuses with CompositeFrameUnavailable and CompositeFrameTooLarge, the codes of compositeFrame),
// and its answer is written by wpd_camera_agent_v3_composite_overlap.hpp. It changes no field, no press, no answer and no refusal code of
// the others. The operation `resultOriginals` (#458: whether the saved originals of the result on the screen may be output, and which they
// are, for a result that has no composite) is the last of the table; it takes no field, has no press and no refusal code of its own, and its
// answer is written by wpd_camera_agent_v3_result_originals.hpp. It is not a choice of the result: it changes no field, no press, no answer
// and no refusal code of the others, and an old screen that does not read it is not told of it. The operation `rigLayout` (#463: which
// body is on the left and which on the right, with the quarter turns of each, and whether that placement was calibrated) is the last of
// the table; it takes no field and has no refusal code of its own, and its answer is written by wpd_camera_agent_v3_rig_layout.hpp. The
// presses SwapSides, TurnCamera and TurnBoth follow DismissResult; they carry the serial of that answer, and they change no field, no
// answer and no refusal code of the others (the 17 codes are not added to).
enum class WpdAgentV3Operation {
    Hello, State, Press, Frame, CompositeFrame, RecordingDestinationPreparation, CameraSettings, SeamView, AfArea, Calibration,
    OneCameraCapture, AfAreaJoined, AfAreaMarks, ResultAdjust, ResultPreview, ReadSendsEnded, CompositeOverlap, ResultOriginals,
    RigLayout };
// The 21 refusal codes are the ones of v2, in the same order; only the sentence
// of WpdDualProtocolRequired is the one of v3.
using WpdAgentV3Rejection = WpdAgentV2Rejection;

enum class WpdAgentV3Press {
    StartLive,
    StopLive,
    StepPosition,
    CapturePair,
    ReturnToAutomatic,
    ReleaseCameraHold,
    ApproveCaptureSettings,
    AutoFocus,
    FocusNear,
    FocusFar,
    // The estimate button: one estimate of the position from the Live View
    // frames, the same as the development preview's button. It
    // carries no value: only the press id and the seen serial.
    AutoAdjust,
    // Outside the fixed press table of hello and state: optional, see
    // kWpdAgentV3PrepareRecordingDestinationPressName. It stays after the
    // presses of the table, so its number follows the last of them; on the
    // wire it is its name only.
    PrepareRecordingDestination,
    // Outside the fixed press table as well, and optional: see
    // kWpdAgentV3CameraSettingsPressName. One press for every control of the
    // camera settings panel; its `action` says which. It names a camera, an
    // item and the place of an entry in a list the Agent made, never a value.
    CameraSettings,
    // Outside the fixed press table as well, and optional, each with its own part of the document: the AF area move (one press; it
    // names a camera, the frame that was clicked, the size of that frame and the clicked pixel, never a value of the camera), the
    // one-button recalibration (one press; its `action` says which, see WpdAgentV3RecalibrationAction) and the capture of one
    // camera (one press; it names the camera and the serial of the picture on the screen, as the pair capture names the serial).
    MoveAfArea,
    Recalibration,
    CaptureOne,
    // Optional (#442), after the presses above so that their numbers stay: the click on the merged picture (the pixel of the
    // composite picture that was on the screen; the Agent works out the place in each camera). It names no camera. The second click
    // of a double click has no press (the AF after the move was withdrawn in #444 and removed in #456).
    MoveAfAreaJoined,
    // Optional (#445), not in the hello table either: the hand adjustment of the result screen (one step, back to no hand amount, or the
    // composite again from the saved photos). Its `action` says which, see WpdAgentV3ResultAdjustAction.
    AdjustResult,
    // Optional (#449), not in the hello table either: the result on the screen was put away with the retake button. It carries the run
    // of that result and nothing else; the Agent alone decides whether Live View starts after it. It is never refused with
    // PressNotAllowed.
    DismissResult,
    // Optional (#463), not in the hello table either: the placement of the two bodies on the screen. SwapSides puts the left body on the
    // right and the right on the left; TurnCamera turns one body by a quarter turn; TurnBoth turns both. Each names the rigLayoutSerial of
    // the rigLayout answer that the operator saw; none carries a value of a setting, a path or a count of turns (the Agent works the new
    // placement out). TurnCamera and TurnBoth are offered only when the Agent offers turning (rig_layout_turn).
    SwapSides,
    TurnCamera,
    TurnBoth,
};

// The direction of a turn of TurnCamera and TurnBoth (#463): a quarter turn clockwise or counterclockwise as seen on the screen.
enum class WpdAgentV3TurnDirection { Clockwise, Counterclockwise };

// The codes of PressNotAllowed, in the order of the refusal table of `hello`.
enum class WpdAgentV3PressCode {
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
    FocusUnavailable,
    // AutoAdjust only: no estimate can be asked for (no condition is read,
    // the condition has no live estimate, or the Agent has no estimate).
    AutoAdjustUnavailable,
};

enum class WpdAgentV3FocusStatus { Idle, Running, Completed, Refused, Uncertain };

// AutoStart and AutoButton (a position estimated from the Live View when the
// live started, or when the button was pressed) follow the four of the first
// table, in the spelling of the report's ConfirmedPositionSource.
enum class WpdAgentV3PlacementSource { None, FixedCondition, Manual, AfterCapture, AutoStart, AutoButton };
enum class WpdAgentV3RecordingDestinationPreparationStatus { Idle, Running, Finished };
// The camera settings (optional, #416). The operator app sends which control was pressed and, for a pick, the camera, the item
// and the place of the entry in the list the Agent sent; the Agent takes the value back from its own read of the camera. Neither
// direction carries a value of a setting, a property code or a number to write.
// The actions of the CameraSettings press: one per control of the development preview's settings panel.
enum class WpdAgentV3CameraSettingsAction {
    OpenPanel,
    ClosePanel,
    Pick,
    PickSameAsA,
    CancelPicks,
    PlanPicks,
    CopyAToB,
    ConfirmWrite,
    DiscardPlan,
    Reread,
};
// The five items whose value may be picked, in the order of the panel (and of D810ChoiceItem).
enum class WpdAgentV3CameraSettingsItem { Iso, ShutterSpeed, Aperture, WhiteBalance, Metering };
// The rows of the panel, top to bottom: the two that are only read, then the five that may be picked.
enum class WpdAgentV3CameraSettingsRowItem { ExposureMode, IsoAuto, Iso, ShutterSpeed, Aperture, WhiteBalance, Metering };
// The step of the settings screen, in the order of D810WriteScreenStep.
enum class WpdAgentV3CameraSettingsStep { Idle, ReadingForPlan, Confirming, Writing, Rereading, ReadingForPanel, ReadingForChosen };
// The eight buttons of the settings screen, in the order the state lists them. Each is named after the action its press sends.
enum class WpdAgentV3CameraSettingsControl { OpenPanel, ClosePanel, CancelPicks, PlanPicks, CopyAToB, Reread, ConfirmWrite, DiscardPlan };
// The slot of a crop of the seam view: the rows of the saved picture it is cut from.
enum class WpdAgentV3SeamCropSlot { Top, Middle, Bottom };
// The one-button recalibration (optional, #351, #439): the actions of its press, in the order and the spelling of the choices of the
// answer to `calibration` (wpd_camera_agent_v3_calibration.hpp), so that a choice's action is sent back as it is.
enum class WpdAgentV3RecalibrationAction { Open, ShootMat, ShootDrawing, Abort, Use, UseUnchecked, Retake, Quit, Leave };
// The action of an AdjustResult press (#445): one hand step, back to no hand amount, or make the composite again from the saved photos.
// Keep (#471): keep the position that the hand amount gives as the calibration (the next revision of the condition); it carries the
// fields of Reset and Remake (no direction, no size) and sends nothing to a camera.
enum class WpdAgentV3ResultAdjustAction { Step, Reset, Remake, Keep };
enum class WpdAgentV3CaptureStatus { None, StoppingLive, Capturing, Composing, Ended };
enum class WpdAgentV3ResultKind { Composite, OriginalsOnly, None };
enum class WpdAgentV3CameraSide { NotSent, Complete, Deadline, Failed, Uncertain };
enum class WpdAgentV3Choice { Retake, Output, Calibrate };
// The spelling of the warning codes of the record and the report: every code of
// the record has one here. The first ten are the ones this agreement had first
// (capture-deadline, the tenth, is the one code of this agreement and not of the
// record); the other fifteen follow in the order of the record's own list.
enum class WpdAgentV3WarningCode {
    SeamDisplacement,
    SeamDxUnmeasured,
    SeamUnmeasurable,
    PlacementUnverified,
    PlacementMismatch,
    GateConfiguration,
    GateNotRun,
    GeometryLevel,
    TimeBudget,
    CaptureDeadline,
    CameraPosition,
    CameraRotation,
    CameraTilt,
    CameraHeight,
    SurfaceHeight,
    SurfaceTilt,
    OutputEdgeUncovered,
    SeamLift,
    SeamLiftLimit,
    FoldNearSeam,
    GutterInBand,
    SeamWideSearch,
    PositionByHand,
    PositionFromLive,
    EstimateBeyondEnvelope,
    SeamUnusedRowsBeyond,
};
// The codes of the decision on the correction from the photos, in the spelling
// of the record. NotGiven is also what a result without a composite carries.
enum class WpdAgentV3PhotoCorrection {
    NotGiven,
    KeptNotEnabled,
    KeptByHand,
    KeptEstimateNotVerified,
    KeptBeyondRange,
    KeptDifferenceWithinBand,
    KeptGateUnmeasured,
    KeptGateWithinLine,
    KeptTimeBudget,
    KeptRemadeUnmeasured,
    KeptNoImprovement,
    Corrected,
};
// The values on the pipe; they are not sentences and are not shown as they are.
enum class WpdAgentV3RecordDecision { None, Accepted, AcceptedWithWarnings };
enum class WpdAgentV3ImageRole { Composite, Original };
enum class WpdAgentV3HoldKind { PowerCycle, CardCheck, RecordsMissing, RegistrationChanged, UnknownRecord };
enum class WpdAgentV3HoldCause {
    InFlight,
    ImportIncomplete,
    ShutterUncertain,
    ObjectAfterFailure,
    ObjectAtPreflight,
    CardImage,
    RecordUnreadable,
};
enum class WpdAgentV3SettingsStatus { Unread, NotApproved, Approved, Mismatch };
enum class WpdAgentV3PhotoTiltState { Parallel, Tilted, Beyond, None, Refused };
// The arrows point to the side the lens leans to, in the up, down, left and
// right of the video of that camera. The C++ side chooses the arrow; the screen
// only draws it.
enum class WpdAgentV3PhotoTiltFigure {
    None,
    Dot,
    ArrowUp,
    ArrowUpRight,
    ArrowRight,
    ArrowDownRight,
    ArrowDown,
    ArrowDownLeft,
    ArrowLeft,
    ArrowUpLeft,
};

// ---------------------------------------------------------------------------
// Names (the order of each table is the order of its enum)
// ---------------------------------------------------------------------------

inline constexpr std::array<std::string_view, 19> kWpdAgentV3OperationNames{
    "hello", "state", "press", "frame", "compositeFrame", "recordingDestinationPreparation", "cameraSettings", "seamView",
    "afArea", "calibration", "oneCameraCapture", "afAreaJoined", "afAreaMarks", "resultAdjust", "resultPreview", "readSendsEnded",
    "compositeOverlap", "resultOriginals", "rigLayout"};
// The one-button recalibration (optional, #351, #439): the name of the answer to `calibration`, written by
// wpd_camera_agent_v3_calibration.hpp. It is here because the success code of every operation is.
inline constexpr std::string_view kWpdAgentV3ResultCalibration = "Calibration";
// The AF area (optional, #351, #426): the name of the answer to `afArea`, written by wpd_camera_agent_v3_af_area.hpp. It is here for the
// same reason. The press `MoveAfArea` is answered with the ordinary answer of a press.
inline constexpr std::string_view kWpdAgentV3ResultAfArea = "AfArea";
// The capture of one camera (optional, #351): the name of the answer to `oneCameraCapture`, written by
// wpd_camera_agent_v3_one_camera.hpp. The press `CaptureOne` is answered with the ordinary answer of a press.
inline constexpr std::string_view kWpdAgentV3ResultOneCameraCapture = "OneCameraCapture";
// The joined AF area (optional, #442): the name of the answer to `afAreaJoined`, written by wpd_camera_agent_v3_af_area_joined.hpp. The
// press `MoveAfAreaJoined` is answered with the ordinary answer of a press.
inline constexpr std::string_view kWpdAgentV3ResultAfAreaJoined = "AfAreaJoined";
// The marks of the AF frames (optional, #442): the name of the answer to `afAreaMarks`, written by wpd_camera_agent_v3_af_area_marks.hpp.
inline constexpr std::string_view kWpdAgentV3ResultAfAreaMarks = "AfAreaMarks";
// The hand adjustment of the result screen (optional, #445): the name of the answer to `resultAdjust`, written by
// wpd_camera_agent_v3_result_adjust.hpp. The press `AdjustResult` is answered with the ordinary answer of a press.
inline constexpr std::string_view kWpdAgentV3ResultResultAdjust = "ResultAdjust";
// The seam crops drawn for the hand amount entered on the result screen (optional, #446): the name of the answer to `resultPreview`,
// written by wpd_camera_agent_v3_result_preview.hpp. The operation has no press.
inline constexpr std::string_view kWpdAgentV3ResultResultPreview = "ResultPreview";
// Whether the Agent sends nothing more to any camera (optional, #451): the name of the answer to `readSendsEnded`, written by
// BuildWpdAgentV3SendsEndedResponse in this header. The operation has no press.
inline constexpr std::string_view kWpdAgentV3ResultSendsEnded = "SendsEnded";
// The overlap of the joined live picture (optional, #454): the name of the answer to `compositeOverlap`, written by
// wpd_camera_agent_v3_composite_overlap.hpp. The operation has no press.
inline constexpr std::string_view kWpdAgentV3ResultCompositeOverlap = "CompositeOverlap";
// The saved originals of the result on the screen (optional, #458): the name of the answer to `resultOriginals`, written by
// wpd_camera_agent_v3_result_originals.hpp. The operation has no press.
inline constexpr std::string_view kWpdAgentV3ResultResultOriginals = "ResultOriginals";
// The placement of the two bodies (optional, #463): the name of the answer to `rigLayout`, written by
// wpd_camera_agent_v3_rig_layout.hpp. The presses SwapSides, TurnCamera and TurnBoth are answered with the ordinary answer of a press.
inline constexpr std::string_view kWpdAgentV3ResultRigLayout = "RigLayout";
// The press names of the optional AF area move, recalibration and one-camera capture (outside the fixed press table).
inline constexpr std::string_view kWpdAgentV3MoveAfAreaPressName = "MoveAfArea";
inline constexpr std::string_view kWpdAgentV3RecalibrationPressName = "Recalibration";
inline constexpr std::string_view kWpdAgentV3CaptureOnePressName = "CaptureOne";
inline constexpr std::string_view kWpdAgentV3MoveAfAreaJoinedPressName = "MoveAfAreaJoined";
inline constexpr std::string_view kWpdAgentV3AdjustResultPressName = "AdjustResult";
inline constexpr std::string_view kWpdAgentV3DismissResultPressName = "DismissResult";
inline constexpr std::string_view kWpdAgentV3SwapSidesPressName = "SwapSides";
inline constexpr std::string_view kWpdAgentV3TurnCameraPressName = "TurnCamera";
inline constexpr std::string_view kWpdAgentV3TurnBothPressName = "TurnBoth";
inline constexpr std::array<std::string_view, 2> kWpdAgentV3TurnDirectionNames{"clockwise", "counterclockwise"};
// The seam view (optional, #351, #418): the saved composite looked at in whole, at native size, with its seam and its three crops.
inline constexpr std::string_view kWpdAgentV3ResultSeamView = "SeamView";
// The slots of the three crops, in the order of the crops of the answer (the order of the shared SeamCropSlot).
inline constexpr std::array<std::string_view, 3> kWpdAgentV3SeamCropSlotNames{"top", "middle", "bottom"};
inline constexpr std::size_t kWpdAgentV3SeamViewCropCount = 3;
// The largest side of a saved picture, a crop or a cell: the limit of a JPEG's own size field (provisional: the saved composite is
// the full-resolution one, so the limit of the live composite frame does not apply).
inline constexpr std::uint32_t kWpdAgentV3SeamViewMaxDimension = 65'535;
inline constexpr std::string_view kWpdAgentV3ResultCameraSettings = "CameraSettings";
inline constexpr std::string_view kWpdAgentV3CameraSettingsPressName = "CameraSettings";
inline constexpr std::array<std::string_view, 10> kWpdAgentV3CameraSettingsActionNames{
    "openPanel", "closePanel", "pick", "pickSameAsA", "cancelPicks", "planPicks", "copyAToB", "confirmWrite", "discardPlan",
    "reread"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV3CameraSettingsItemNames{
    "iso", "shutterSpeed", "aperture", "whiteBalance", "metering"};
inline constexpr std::array<std::string_view, 7> kWpdAgentV3CameraSettingsRowItemNames{
    "exposureMode", "isoAuto", "iso", "shutterSpeed", "aperture", "whiteBalance", "metering"};
inline constexpr std::array<std::string_view, 7> kWpdAgentV3CameraSettingsStepNames{
    "idle", "readingForPlan", "confirming", "writing", "rereading", "readingForPanel", "readingForChosen"};
inline constexpr std::array<std::string_view, 8> kWpdAgentV3CameraSettingsControlNames{
    "openPanel", "closePanel", "cancelPicks", "planPicks", "copyAToB", "reread", "confirmWrite", "discardPlan"};
// The marks of the difference column of the panel, as the development preview draws them: the same, not the same, not readable.
inline constexpr std::array<std::string_view, 3> kWpdAgentV3CameraSettingsDifferences{"=", "\xE2\x89\xA0", "?"};
// The place of an entry in the list of one cell: the most values a camera lists (kD810EnumMaxValues, 1,024) and the entry of the
// value it reads now when that value cannot be picked, so 0 to 1,024.
inline constexpr std::uint32_t kWpdAgentV3CameraSettingsMaxEntry = 1024;
inline constexpr std::size_t kWpdAgentV3CameraSettingsMaxEntries = kWpdAgentV3CameraSettingsMaxEntry + 1U;
// The lines of a confirmation or a result of the settings screen (provisional: a reread that names every item of both cameras with
// the lines of the panel and of the hold is about 20).
inline constexpr std::size_t kWpdAgentV3CameraSettingsMaxViewLines = 32;
inline constexpr std::array<std::string_view, 3> kWpdAgentV3RecordingDestinationPreparationStatusNames{
    "idle", "running", "finished"};
inline constexpr std::string_view kWpdAgentV3ResultRecordingDestinationPreparation =
    "RecordingDestinationPreparation";
inline constexpr std::string_view kWpdAgentV3PrepareRecordingDestinationPressName =
    "PrepareRecordingDestination";
inline constexpr std::array<std::string_view, 9> kWpdAgentV3RecalibrationActionNames{
    "open", "shootMat", "shootDrawing", "abort", "use", "useUnchecked", "retake", "quit", "leave"};
inline constexpr std::array<std::string_view, 4> kWpdAgentV3ResultAdjustActionNames{"step", "reset", "remake", "keep"};
// The fixed press table: the seven presses of v2, the three focus presses and
// the estimate button, added at the end so that the presses before it keep
// their places. PrepareRecordingDestination is not in it.
inline constexpr std::array<std::string_view, 11> kWpdAgentV3PressNames{
    "StartLive", "StopLive", "StepPosition", "CapturePair", "ReturnToAutomatic", "ReleaseCameraHold",
    "ApproveCaptureSettings", "AutoFocus", "FocusNear", "FocusFar", "AutoAdjust"};
inline constexpr std::array<std::string_view, 17> kWpdAgentV3PressCodeNames{
    "liveNotRunning", "liveRunning", "captureRunning", "seenSerialChanged", "compositeNotReady",
    "cameraHold", "holdRecordUnreadable", "settingsWriteHold", "settingsMismatch",
    "settingsSerialChanged", "noSettingsToApprove", "holdChanged", "holdNotFound", "holdMoveFailed",
    "noManualPosition", "focusUnavailable", "autoAdjustUnavailable"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV3FocusStatusNames{"idle", "running", "completed", "refused", "uncertain"};
inline constexpr std::array<std::string_view, 6> kWpdAgentV3PlacementSourceNames{
    "none", "fixed-condition", "manual", "after-capture", "auto-start", "auto-button"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV3CaptureStatusNames{
    "none", "stoppingLive", "capturing", "composing", "ended"};
inline constexpr std::array<std::string_view, 3> kWpdAgentV3ResultKindNames{
    "composite", "originalsOnly", "none"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV3CameraSideNames{
    "notSent", "complete", "deadline", "failed", "uncertain"};
inline constexpr std::array<std::string_view, 3> kWpdAgentV3ChoiceNames{"retake", "output", "calibrate"};
inline constexpr std::array<std::string_view, 26> kWpdAgentV3WarningCodeNames{
    "seam-displacement", "seam-dx-unmeasured", "seam-unmeasurable", "placement-unverified",
    "placement-mismatch", "gate-configuration", "gate-not-run", "geometry-level", "time-budget",
    "capture-deadline", "camera-position", "camera-rotation", "camera-tilt", "camera-height",
    "surface-height", "surface-tilt", "output-edge-uncovered", "seam-lift", "seam-lift-limit",
    "fold-near-seam", "gutter-in-band", "seam-wide-search", "position-by-hand", "position-from-live",
    "estimate-beyond-envelope", "seam-unused-rows-beyond"};
inline constexpr std::array<std::string_view, 12> kWpdAgentV3PhotoCorrectionNames{
    "not-given", "kept-not-enabled", "kept-by-hand", "kept-estimate-not-verified", "kept-beyond-range",
    "kept-difference-within-band", "kept-gate-unmeasured", "kept-gate-within-line", "kept-time-budget",
    "kept-remade-unmeasured", "kept-no-improvement", "corrected"};
inline constexpr std::array<std::string_view, 3> kWpdAgentV3RecordDecisionNames{
    "none", "accepted", "acceptedWithWarnings"};
inline constexpr std::array<std::string_view, 2> kWpdAgentV3ImageRoleNames{"composite", "original"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV3HoldKindNames{
    "powerCycle", "cardCheck", "recordsMissing", "registrationChanged", "unknownRecord"};
inline constexpr std::array<std::string_view, 7> kWpdAgentV3HoldCauseNames{
    "inFlight", "importIncomplete", "shutterUncertain", "objectAfterFailure", "objectAtPreflight",
    "cardImage", "recordUnreadable"};
inline constexpr std::array<std::string_view, 4> kWpdAgentV3SettingsStatusNames{
    "unread", "notApproved", "approved", "mismatch"};
inline constexpr std::array<std::string_view, 5> kWpdAgentV3PhotoTiltStateNames{
    "parallel", "tilted", "beyond", "none", "refused"};
inline constexpr std::array<std::string_view, 10> kWpdAgentV3PhotoTiltFigureNames{
    "none", "dot", "arrowUp", "arrowUpRight", "arrowRight", "arrowDownRight", "arrowDown",
    "arrowDownLeft", "arrowLeft", "arrowUpLeft"};

namespace wpd_agent_v3_detail {

template <typename Enum, std::size_t Count>
[[nodiscard]] constexpr std::string_view NameIn(
    const std::array<std::string_view, Count>& names, Enum value) noexcept {
    const auto index = static_cast<std::size_t>(value);
    return index < Count ? names[index] : std::string_view{};
}

// Case sensitive and exact: "Composite" is not "composite".
template <typename Enum, std::size_t Count>
[[nodiscard]] constexpr std::optional<Enum> FromNameIn(
    const std::array<std::string_view, Count>& names, std::string_view name) noexcept {
    for (std::size_t index = 0; index < Count; ++index) {
        if (names[index] == name) return static_cast<Enum>(index);
    }
    return std::nullopt;
}

} // namespace wpd_agent_v3_detail

#define A0_WPD_AGENT_V3_NAMES(Type, Table)                                                              \
    [[nodiscard]] constexpr std::string_view Type##Name(Type value) noexcept {                         \
        return wpd_agent_v3_detail::NameIn(Table, value);                                                \
    }                                                                                                    \
    [[nodiscard]] constexpr std::optional<Type> Type##FromName(std::string_view name) noexcept {      \
        return wpd_agent_v3_detail::FromNameIn<Type>(Table, name);                                       \
    }

A0_WPD_AGENT_V3_NAMES(WpdAgentV3FocusStatus, kWpdAgentV3FocusStatusNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3Operation, kWpdAgentV3OperationNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3RecordingDestinationPreparationStatus, kWpdAgentV3RecordingDestinationPreparationStatusNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3PressCode, kWpdAgentV3PressCodeNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3PlacementSource, kWpdAgentV3PlacementSourceNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3CaptureStatus, kWpdAgentV3CaptureStatusNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3ResultKind, kWpdAgentV3ResultKindNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3CameraSide, kWpdAgentV3CameraSideNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3Choice, kWpdAgentV3ChoiceNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3WarningCode, kWpdAgentV3WarningCodeNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3PhotoCorrection, kWpdAgentV3PhotoCorrectionNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3RecordDecision, kWpdAgentV3RecordDecisionNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3ImageRole, kWpdAgentV3ImageRoleNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3HoldKind, kWpdAgentV3HoldKindNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3HoldCause, kWpdAgentV3HoldCauseNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3SettingsStatus, kWpdAgentV3SettingsStatusNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3PhotoTiltState, kWpdAgentV3PhotoTiltStateNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3PhotoTiltFigure, kWpdAgentV3PhotoTiltFigureNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3CameraSettingsAction, kWpdAgentV3CameraSettingsActionNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3CameraSettingsItem, kWpdAgentV3CameraSettingsItemNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3CameraSettingsRowItem, kWpdAgentV3CameraSettingsRowItemNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3CameraSettingsStep, kWpdAgentV3CameraSettingsStepNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3CameraSettingsControl, kWpdAgentV3CameraSettingsControlNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3SeamCropSlot, kWpdAgentV3SeamCropSlotNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3RecalibrationAction, kWpdAgentV3RecalibrationActionNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3ResultAdjustAction, kWpdAgentV3ResultAdjustActionNames)
A0_WPD_AGENT_V3_NAMES(WpdAgentV3TurnDirection, kWpdAgentV3TurnDirectionNames)

#undef A0_WPD_AGENT_V3_NAMES

[[nodiscard]] constexpr std::string_view WpdAgentV3PressName(WpdAgentV3Press press) noexcept {
    if (press == WpdAgentV3Press::PrepareRecordingDestination) return kWpdAgentV3PrepareRecordingDestinationPressName;
    if (press == WpdAgentV3Press::CameraSettings) return kWpdAgentV3CameraSettingsPressName;
    if (press == WpdAgentV3Press::MoveAfArea) return kWpdAgentV3MoveAfAreaPressName;
    if (press == WpdAgentV3Press::Recalibration) return kWpdAgentV3RecalibrationPressName;
    if (press == WpdAgentV3Press::CaptureOne) return kWpdAgentV3CaptureOnePressName;
    if (press == WpdAgentV3Press::MoveAfAreaJoined) return kWpdAgentV3MoveAfAreaJoinedPressName;
    if (press == WpdAgentV3Press::AdjustResult) return kWpdAgentV3AdjustResultPressName;
    if (press == WpdAgentV3Press::DismissResult) return kWpdAgentV3DismissResultPressName;
    if (press == WpdAgentV3Press::SwapSides) return kWpdAgentV3SwapSidesPressName;
    if (press == WpdAgentV3Press::TurnCamera) return kWpdAgentV3TurnCameraPressName;
    if (press == WpdAgentV3Press::TurnBoth) return kWpdAgentV3TurnBothPressName;
    return wpd_agent_v3_detail::NameIn(kWpdAgentV3PressNames, press);
}

[[nodiscard]] constexpr std::optional<WpdAgentV3Press> WpdAgentV3PressFromName(std::string_view name) noexcept {
    if (name == kWpdAgentV3PrepareRecordingDestinationPressName) return WpdAgentV3Press::PrepareRecordingDestination;
    if (name == kWpdAgentV3CameraSettingsPressName) return WpdAgentV3Press::CameraSettings;
    if (name == kWpdAgentV3MoveAfAreaPressName) return WpdAgentV3Press::MoveAfArea;
    if (name == kWpdAgentV3RecalibrationPressName) return WpdAgentV3Press::Recalibration;
    if (name == kWpdAgentV3CaptureOnePressName) return WpdAgentV3Press::CaptureOne;
    if (name == kWpdAgentV3MoveAfAreaJoinedPressName) return WpdAgentV3Press::MoveAfAreaJoined;
    if (name == kWpdAgentV3AdjustResultPressName) return WpdAgentV3Press::AdjustResult;
    if (name == kWpdAgentV3DismissResultPressName) return WpdAgentV3Press::DismissResult;
    if (name == kWpdAgentV3SwapSidesPressName) return WpdAgentV3Press::SwapSides;
    if (name == kWpdAgentV3TurnCameraPressName) return WpdAgentV3Press::TurnCamera;
    if (name == kWpdAgentV3TurnBothPressName) return WpdAgentV3Press::TurnBoth;
    return wpd_agent_v3_detail::FromNameIn<WpdAgentV3Press>(kWpdAgentV3PressNames, name);
}

// The fields of each action of a CameraSettings press, besides `press`, `pressId` and `action`. Nothing else may be sent: a
// value, a property code or a number to write has no field, and a request that carries one is refused (UnexpectedField).
[[nodiscard]] constexpr bool WpdAgentV3CameraSettingsActionNamesCamera(WpdAgentV3CameraSettingsAction action) noexcept {
    return action == WpdAgentV3CameraSettingsAction::Pick;
}
[[nodiscard]] constexpr bool WpdAgentV3CameraSettingsActionNamesItem(WpdAgentV3CameraSettingsAction action) noexcept {
    return action == WpdAgentV3CameraSettingsAction::Pick || action == WpdAgentV3CameraSettingsAction::PickSameAsA;
}
[[nodiscard]] constexpr bool WpdAgentV3CameraSettingsActionNamesEntry(WpdAgentV3CameraSettingsAction action) noexcept {
    return action == WpdAgentV3CameraSettingsAction::Pick;
}
// The serial of the panel the operator saw: the place of an entry and the draft mean something only for that panel.
[[nodiscard]] constexpr bool WpdAgentV3CameraSettingsActionNamesPanel(WpdAgentV3CameraSettingsAction action) noexcept {
    return action == WpdAgentV3CameraSettingsAction::Pick || action == WpdAgentV3CameraSettingsAction::PickSameAsA ||
           action == WpdAgentV3CameraSettingsAction::CancelPicks || action == WpdAgentV3CameraSettingsAction::PlanPicks;
}
// The serial of the confirmation the operator saw: the confirm and the discard act on that confirmation only.
[[nodiscard]] constexpr bool WpdAgentV3CameraSettingsActionNamesView(WpdAgentV3CameraSettingsAction action) noexcept {
    return action == WpdAgentV3CameraSettingsAction::ConfirmWrite || action == WpdAgentV3CameraSettingsAction::DiscardPlan;
}

// The fields of each action of a Recalibration press, besides `press`, `pressId` and `action`. The numbers are only compared with
// the ones the Agent holds now; they are not a place, a command argument or a value to write. `open` names no flow (none is open
// yet); every other action names the flow the operator saw; the four that decide on a result name that result as well.
[[nodiscard]] constexpr bool WpdAgentV3RecalibrationActionNamesFlow(WpdAgentV3RecalibrationAction action) noexcept {
    return action != WpdAgentV3RecalibrationAction::Open;
}
[[nodiscard]] constexpr bool WpdAgentV3RecalibrationActionNamesOutcome(WpdAgentV3RecalibrationAction action) noexcept {
    return action == WpdAgentV3RecalibrationAction::Use || action == WpdAgentV3RecalibrationAction::UseUnchecked ||
           action == WpdAgentV3RecalibrationAction::Retake || action == WpdAgentV3RecalibrationAction::Quit;
}

[[nodiscard]] constexpr std::string_view WpdAgentV3SuccessCode(WpdAgentV3Operation operation) noexcept {
    switch (operation) {
    case WpdAgentV3Operation::Hello: return kWpdAgentV2ResultHello;
    case WpdAgentV3Operation::State: return kWpdAgentV2ResultState;
    case WpdAgentV3Operation::Press: return kWpdAgentV2ResultPress;
    case WpdAgentV3Operation::Frame: return kWpdAgentV2ResultFrame;
    case WpdAgentV3Operation::CompositeFrame: return kWpdAgentV2ResultCompositeFrame;
    case WpdAgentV3Operation::RecordingDestinationPreparation: return kWpdAgentV3ResultRecordingDestinationPreparation;
    case WpdAgentV3Operation::CameraSettings: return kWpdAgentV3ResultCameraSettings;
    case WpdAgentV3Operation::SeamView: return kWpdAgentV3ResultSeamView;
    case WpdAgentV3Operation::Calibration: return kWpdAgentV3ResultCalibration;
    case WpdAgentV3Operation::AfArea: return kWpdAgentV3ResultAfArea;
    case WpdAgentV3Operation::OneCameraCapture: return kWpdAgentV3ResultOneCameraCapture;
    case WpdAgentV3Operation::AfAreaJoined: return kWpdAgentV3ResultAfAreaJoined;
    case WpdAgentV3Operation::AfAreaMarks: return kWpdAgentV3ResultAfAreaMarks;
    case WpdAgentV3Operation::ResultAdjust: return kWpdAgentV3ResultResultAdjust;
    case WpdAgentV3Operation::ResultPreview: return kWpdAgentV3ResultResultPreview;
    case WpdAgentV3Operation::ReadSendsEnded: return kWpdAgentV3ResultSendsEnded;
    case WpdAgentV3Operation::CompositeOverlap: return kWpdAgentV3ResultCompositeOverlap;
    case WpdAgentV3Operation::ResultOriginals: return kWpdAgentV3ResultResultOriginals;
    case WpdAgentV3Operation::RigLayout: return kWpdAgentV3ResultRigLayout;
    }
    return {};
}

inline constexpr std::array<WpdAgentV3Press, 11> kWpdAgentV3Presses{
    WpdAgentV3Press::StartLive,        WpdAgentV3Press::StopLive,
    WpdAgentV3Press::StepPosition,     WpdAgentV3Press::CapturePair,
    WpdAgentV3Press::ReturnToAutomatic, WpdAgentV3Press::ReleaseCameraHold,
    WpdAgentV3Press::ApproveCaptureSettings, WpdAgentV3Press::AutoFocus, WpdAgentV3Press::FocusNear, WpdAgentV3Press::FocusFar,
    WpdAgentV3Press::AutoAdjust};
// The name table and the press table are the same list in the same order, and
// the press outside the table follows them (its name is looked up apart).
static_assert(kWpdAgentV3Presses.size() == kWpdAgentV3PressNames.size());
static_assert(static_cast<std::size_t>(WpdAgentV3Press::AutoAdjust) + 1U == kWpdAgentV3Presses.size());
static_assert(static_cast<std::size_t>(WpdAgentV3Press::PrepareRecordingDestination) == kWpdAgentV3Presses.size());
static_assert(static_cast<std::size_t>(WpdAgentV3Press::CameraSettings) == kWpdAgentV3Presses.size() + 1U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::MoveAfArea) == kWpdAgentV3Presses.size() + 2U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::Recalibration) == kWpdAgentV3Presses.size() + 3U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::CaptureOne) == kWpdAgentV3Presses.size() + 4U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::MoveAfAreaJoined) == kWpdAgentV3Presses.size() + 5U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::AdjustResult) == kWpdAgentV3Presses.size() + 6U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::DismissResult) == kWpdAgentV3Presses.size() + 7U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::SwapSides) == kWpdAgentV3Presses.size() + 8U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::TurnCamera) == kWpdAgentV3Presses.size() + 9U);
static_assert(static_cast<std::size_t>(WpdAgentV3Press::TurnBoth) == kWpdAgentV3Presses.size() + 10U);
// The operation names are the operations of the enum, in its order, and the last of them is the last name.
static_assert(static_cast<std::size_t>(WpdAgentV3Operation::ResultAdjust) + 6U == kWpdAgentV3OperationNames.size());
static_assert(static_cast<std::size_t>(WpdAgentV3Operation::ResultPreview) + 5U == kWpdAgentV3OperationNames.size());
static_assert(static_cast<std::size_t>(WpdAgentV3Operation::ReadSendsEnded) + 4U == kWpdAgentV3OperationNames.size());
static_assert(static_cast<std::size_t>(WpdAgentV3Operation::CompositeOverlap) + 3U == kWpdAgentV3OperationNames.size());
static_assert(static_cast<std::size_t>(WpdAgentV3Operation::ResultOriginals) + 2U == kWpdAgentV3OperationNames.size());
static_assert(static_cast<std::size_t>(WpdAgentV3Operation::RigLayout) + 1U == kWpdAgentV3OperationNames.size());
// A control of the settings screen sends the action of its own name.
static_assert(kWpdAgentV3CameraSettingsControlNames[0] == kWpdAgentV3CameraSettingsActionNames[0] &&
              kWpdAgentV3CameraSettingsControlNames[1] == kWpdAgentV3CameraSettingsActionNames[1] &&
              kWpdAgentV3CameraSettingsControlNames[2] == kWpdAgentV3CameraSettingsActionNames[4] &&
              kWpdAgentV3CameraSettingsControlNames[3] == kWpdAgentV3CameraSettingsActionNames[5] &&
              kWpdAgentV3CameraSettingsControlNames[4] == kWpdAgentV3CameraSettingsActionNames[6] &&
              kWpdAgentV3CameraSettingsControlNames[5] == kWpdAgentV3CameraSettingsActionNames[9] &&
              kWpdAgentV3CameraSettingsControlNames[6] == kWpdAgentV3CameraSettingsActionNames[7] &&
              kWpdAgentV3CameraSettingsControlNames[7] == kWpdAgentV3CameraSettingsActionNames[8]);

// The hold kinds that stand for every camera (alias null, one at most).
[[nodiscard]] constexpr bool IsWpdAgentV3GroupHoldKind(WpdAgentV3HoldKind kind) noexcept {
    return kind == WpdAgentV3HoldKind::RecordsMissing || kind == WpdAgentV3HoldKind::RegistrationChanged ||
           kind == WpdAgentV3HoldKind::UnknownRecord;
}

// stoppingLive, capturing and composing: a capture is running.
[[nodiscard]] constexpr bool IsWpdAgentV3CaptureRunning(WpdAgentV3CaptureStatus status) noexcept {
    return status == WpdAgentV3CaptureStatus::StoppingLive || status == WpdAgentV3CaptureStatus::Capturing ||
           status == WpdAgentV3CaptureStatus::Composing;
}

// ---------------------------------------------------------------------------
// The codes of PressNotAllowed, per press
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_detail {

using C = WpdAgentV3PressCode;
inline constexpr std::array<C, 2> kStartLiveCodes{C::LiveRunning, C::CaptureRunning};
inline constexpr std::array<C, 1> kStopLiveCodes{C::LiveNotRunning};
inline constexpr std::array<C, 2> kStepCodes{C::LiveNotRunning, C::CaptureRunning};
inline constexpr std::array<C, 7> kCapturePairCodes{
    C::LiveNotRunning, C::CaptureRunning,       C::SeenSerialChanged, C::CompositeNotReady,
    C::CameraHold,     C::HoldRecordUnreadable, C::SettingsWriteHold};
inline constexpr std::array<C, 4> kFocusCodes{C::LiveNotRunning, C::CaptureRunning, C::SettingsWriteHold, C::FocusUnavailable};
inline constexpr std::array<C, 3> kReturnCodes{C::LiveNotRunning, C::CaptureRunning, C::NoManualPosition};
inline constexpr std::array<C, 3> kAutoAdjustCodes{C::LiveNotRunning, C::CaptureRunning, C::AutoAdjustUnavailable};
inline constexpr std::array<C, 6> kReleaseCodes{C::LiveRunning,  C::CaptureRunning, C::HoldRecordUnreadable,
                                                C::HoldChanged,  C::HoldNotFound,   C::HoldMoveFailed};
inline constexpr std::array<C, 4> kApproveCodes{C::CaptureRunning, C::SettingsMismatch, C::SettingsSerialChanged,
                                                C::NoSettingsToApprove};
inline constexpr std::array<C, 5> kPrepareRecordingDestinationCodes{
    C::LiveRunning, C::CaptureRunning, C::CameraHold, C::HoldRecordUnreadable, C::SettingsWriteHold};
// No code of its own: a capture runs, the panel or the confirmation the operator saw is not the one now, Live runs where it must
// be stopped, or the record of an earlier write holds what is asked for.
inline constexpr std::array<C, 4> kCameraSettingsCodes{
    C::LiveRunning, C::CaptureRunning, C::SeenSerialChanged, C::SettingsWriteHold};
// The hand adjustment of the result screen (#445): a capture or a remake runs (or a step is being checked), the answer the operator saw
// is not the one now, or the result cannot be adjusted (no composite on the screen, a different run, not offered, or no version number
// is left). No code of its own is added.
inline constexpr std::array<C, 3> kAdjustResultCodes{C::CaptureRunning, C::SeenSerialChanged, C::CompositeNotReady};
// The placement presses (#463): a capture runs, the rigLayout answer the operator saw is not the one now, or the settings are being read
// or written. No code of its own is added: the screen shows the reason of the rigLayout answer.
inline constexpr std::array<C, 3> kRigLayoutCodes{C::CaptureRunning, C::SeenSerialChanged, C::SettingsWriteHold};

} // namespace wpd_agent_v3_detail

// The codes a press may be refused with, in the order of the document's table.
[[nodiscard]] constexpr std::span<const WpdAgentV3PressCode> WpdAgentV3PressCodesOf(
    WpdAgentV3Press press) noexcept {
    using namespace wpd_agent_v3_detail;
    switch (press) {
    case WpdAgentV3Press::StartLive: return kStartLiveCodes;
    case WpdAgentV3Press::StopLive: return kStopLiveCodes;
    case WpdAgentV3Press::StepPosition: return kStepCodes;
    case WpdAgentV3Press::CapturePair: return kCapturePairCodes;
    case WpdAgentV3Press::AutoFocus:
    case WpdAgentV3Press::FocusNear:
    case WpdAgentV3Press::FocusFar: return kFocusCodes;
    case WpdAgentV3Press::ReturnToAutomatic: return kReturnCodes;
    case WpdAgentV3Press::AutoAdjust: return kAutoAdjustCodes;
    case WpdAgentV3Press::ReleaseCameraHold: return kReleaseCodes;
    case WpdAgentV3Press::ApproveCaptureSettings: return kApproveCodes;
    case WpdAgentV3Press::PrepareRecordingDestination: return kPrepareRecordingDestinationCodes;
    case WpdAgentV3Press::CameraSettings: return kCameraSettingsCodes;
    // The one-button recalibration is refused with the codes of the capture of a pair: the reason lies in the rows of the answer to
    // `calibration`, not in a code of its own (the 17 codes are not added to).
    case WpdAgentV3Press::Recalibration: return kCapturePairCodes;
    case WpdAgentV3Press::MoveAfArea: return kFocusCodes;
    case WpdAgentV3Press::CaptureOne: return kCapturePairCodes;
    // The joined AF area press is refused with the codes of the focus presses, as MoveAfArea is (#442).
    case WpdAgentV3Press::MoveAfAreaJoined: return kFocusCodes;
    case WpdAgentV3Press::AdjustResult: return kAdjustResultCodes;
    // The put-away of the result (#449) is never refused with PressNotAllowed: the Agent takes it and does nothing when it has no use
    // for it. No code of its own either.
    case WpdAgentV3Press::DismissResult: return {};
    case WpdAgentV3Press::SwapSides:
    case WpdAgentV3Press::TurnCamera:
    case WpdAgentV3Press::TurnBoth: return kRigLayoutCodes;
    }
    return {};
}

[[nodiscard]] constexpr bool IsWpdAgentV3PressCodeOf(WpdAgentV3Press press, WpdAgentV3PressCode code) noexcept {
    for (const WpdAgentV3PressCode candidate : WpdAgentV3PressCodesOf(press)) {
        if (candidate == code) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Refusals
// ---------------------------------------------------------------------------

inline constexpr std::string_view kWpdAgentV3ProtocolRequiredDetail =
    "the request is not the WPD dual v3 protocol for this host";

// The fixed sentence of a refusal code: the one of v2, except WpdDualProtocolRequired.
[[nodiscard]] inline std::string_view WpdAgentV3RejectionDetail(WpdAgentV3Rejection rejection) noexcept {
    if (rejection == WpdAgentV3Rejection::WpdDualProtocolRequired) return kWpdAgentV3ProtocolRequiredDetail;
    return WpdAgentV2RejectionDetail(rejection);
}

[[nodiscard]] inline std::string_view WpdAgentV3RejectionCode(WpdAgentV3Rejection rejection) noexcept {
    return WpdAgentV2RejectionCode(rejection);
}

[[nodiscard]] inline std::optional<WpdAgentV3Rejection> WpdAgentV3RejectionFromCode(
    std::string_view code) noexcept {
    return WpdAgentV2RejectionFromCode(code);
}

// ---------------------------------------------------------------------------
// Value shapes
// ---------------------------------------------------------------------------

// The record store's run id: 1 to 13 digits before the separator and 1 to 10 after it.
[[nodiscard]] inline bool IsWpdAgentV3RunId(std::string_view value) noexcept {
    if (value.substr(0, 4) != "run-") return false;
    const std::string_view rest = value.substr(4);
    const std::size_t dash = rest.find('-');
    if (dash == std::string_view::npos) return false;
    const auto digits = [](std::string_view part, std::size_t limit) {
        return !part.empty() && part.size() <= limit &&
               std::all_of(part.begin(), part.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    return digits(rest.substr(0, dash), 13U) && digits(rest.substr(dash + 1U), 10U);
}

// The wire format accepts either case. The record store supplies lowercase digests.
[[nodiscard]] inline bool IsWpdAgentV3Sha256(std::string_view value) noexcept {
    return value.size() == 64U && std::all_of(value.begin(), value.end(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
           });
}

// The source of a tolerance, including the capture record's seam-line source.
[[nodiscard]] inline bool IsWpdAgentV3ToleranceSource(std::string_view value) noexcept {
    return !value.empty() && value.size() <= kWpdAgentV2MaxRowKindChars &&
        std::all_of(value.begin(), value.end(), [](char c) { return wpd_agent_detail::IsAsciiLetter(c) || c == '-'; });
}

// The last-resort code of a record: empty, or 1 to 64 of [a-z0-9-] (the form of
// the codes of the record).
[[nodiscard]] inline bool IsWpdAgentV3LastResort(std::string_view value) noexcept {
    if (value.size() > 64U) return false;
    return std::all_of(value.begin(), value.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

// A measure in pixels (the gate's maximum and line, the tolerance). It is kept as
// the JSON number that is written, so that what is read is written back to the
// same bytes, and two measures are compared as decimals, not as doubles.
struct WpdAgentV3Measure {
    std::string lexeme;
    friend bool operator==(const WpdAgentV3Measure&, const WpdAgentV3Measure&) = default;
};

// `0` or a whole number without a leading zero of at most 9 digits, then
// optionally a point and 1 to 6 digits. No sign and no exponent.
[[nodiscard]] inline bool IsWpdAgentV3MeasureLexeme(std::string_view text) noexcept {
    const std::size_t point = text.find('.');
    const std::string_view whole = text.substr(0, point);
    const std::string_view fraction = point == std::string_view::npos ? std::string_view{} : text.substr(point + 1U);
    const auto all_digits = [](std::string_view part) {
        return std::all_of(part.begin(), part.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    if (whole.empty() || whole.size() > 9U || !all_digits(whole)) return false;
    if (whole.size() > 1U && whole.front() == '0') return false;
    if (point == std::string_view::npos) return true;
    return !fraction.empty() && fraction.size() <= 6U && all_digits(fraction);
}

// -1, 0 or 1 as `left` is smaller than, equal to or larger than `right`. Both
// must have the form above (a form that does not compares as equal).
[[nodiscard]] inline int CompareWpdAgentV3Measures(std::string_view left, std::string_view right) noexcept {
    if (!IsWpdAgentV3MeasureLexeme(left) || !IsWpdAgentV3MeasureLexeme(right)) return 0;
    const auto split = [](std::string_view text) {
        const std::size_t point = text.find('.');
        return std::pair<std::string_view, std::string_view>{
            text.substr(0, point), point == std::string_view::npos ? std::string_view{} : text.substr(point + 1U)};
    };
    const auto [left_whole, left_fraction] = split(left);
    const auto [right_whole, right_fraction] = split(right);
    if (left_whole.size() != right_whole.size()) return left_whole.size() < right_whole.size() ? -1 : 1;
    if (const int order = left_whole.compare(right_whole); order != 0) return order < 0 ? -1 : 1;
    const std::size_t length = std::max(left_fraction.size(), right_fraction.size());
    for (std::size_t index = 0; index < length; ++index) {
        const char l = index < left_fraction.size() ? left_fraction[index] : '0';
        const char r = index < right_fraction.size() ? right_fraction[index] : '0';
        if (l != r) return l < r ? -1 : 1;
    }
    return 0;
}

// A measure from a number, rounded to `fraction_digits` digits after the point
// (1 to 6), written without the locale. Throws WpdAgentBuildError for a number
// that is negative, not finite, or too large for the form.
[[nodiscard]] inline WpdAgentV3Measure MakeWpdAgentV3Measure(double value, int fraction_digits = 1) {
    if (fraction_digits < 1 || fraction_digits > 6 || !std::isfinite(value) || value < 0.0 || value >= 1.0e9) {
        throw WpdAgentBuildError();
    }
    std::uint64_t scale = 1;
    for (int index = 0; index < fraction_digits; ++index) scale *= 10U;
    const double scaled = std::round(value * static_cast<double>(scale));
    if (scaled >= 1.0e9 * static_cast<double>(scale)) throw WpdAgentBuildError();
    const auto units = static_cast<std::uint64_t>(scaled);
    std::string fraction = std::to_string(units % scale);
    fraction.insert(0, static_cast<std::size_t>(fraction_digits) - fraction.size(), '0');
    return WpdAgentV3Measure{std::to_string(units / scale) + "." + fraction};
}

namespace wpd_agent_v3_detail {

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

[[nodiscard]] inline std::string ResponsePrefix(
    std::string_view request_id, bool success, std::string_view result_code) {
    std::string output;
    output += "{\"schemaVersion\":";
    output += Quote(kWpdAgentV3SchemaVersion);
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

inline void RequireBuild(bool allowed) {
    if (!allowed) throw WpdAgentBuildError();
}

[[nodiscard]] inline std::string Number(std::uint32_t value) { return std::to_string(value); }

// A whole number of up to 2^53 - 1, written as it is read back by every reader of JSON numbers.
[[nodiscard]] inline std::string Number64(std::uint64_t value) { return std::to_string(value); }

// A whole number lexeme only (digits, no sign, no fraction, no exponent, no leading zero, at most 16 digits) in minimum to maximum.
[[nodiscard]] inline std::optional<std::uint64_t> ReadCount64(
    const JsonValue& value, std::uint64_t minimum, std::uint64_t maximum) {
    if (value.kind != JsonKind::number) return std::nullopt;
    const std::string& text = value.string;
    if (text.empty() || text.size() > 16U) return std::nullopt;
    if (text.size() > 1U && text[0] == '0') return std::nullopt;
    std::uint64_t number = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return std::nullopt;
        number = number * 10U + static_cast<std::uint64_t>(c - '0');
    }
    if (number < minimum || number > maximum) return std::nullopt;
    return number;
}

[[nodiscard]] constexpr bool IsFocusPress(WpdAgentV3Press press) noexcept {
    return press == WpdAgentV3Press::AutoFocus || press == WpdAgentV3Press::FocusNear || press == WpdAgentV3Press::FocusFar;
}

// The presses that carry the serial of the picture on the screen. The capture of one camera is the capture of a pair that is
// asked for one camera, so it carries the serial as the pair capture does.
[[nodiscard]] constexpr bool PressHasSeenSerial(WpdAgentV3Press press) noexcept {
    return press == WpdAgentV3Press::StepPosition || press == WpdAgentV3Press::CapturePair ||
           press == WpdAgentV3Press::ReturnToAutomatic || press == WpdAgentV3Press::AutoAdjust ||
           press == WpdAgentV3Press::CaptureOne;
}

// The presses that carry the rigLayoutSerial of the answer on the screen (1 to kWpdAgentV3MaxCounter).
[[nodiscard]] constexpr bool PressHasRigLayoutSerial(WpdAgentV3Press press) noexcept {
    return press == WpdAgentV3Press::SwapSides || press == WpdAgentV3Press::TurnCamera || press == WpdAgentV3Press::TurnBoth;
}

} // namespace wpd_agent_v3_detail

// ---------------------------------------------------------------------------
// Requests (WPF to Agent)
// ---------------------------------------------------------------------------

struct WpdAgentV3Request {
    std::string request_id;
    WpdAgentV3Operation operation{WpdAgentV3Operation::Hello};
    // press only
    WpdAgentV3Press press{WpdAgentV3Press::StartLive};
    std::string press_id;
    // frame, StepPosition, the focus presses, MoveAfArea (the camera that was clicked) and CaptureOne (the camera to shoot)
    std::string camera_alias;
    // StepPosition only
    WpdAgentV2Direction direction{WpdAgentV2Direction::Left};
    WpdAgentV2StepSize size{WpdAgentV2StepSize::Fine};
    // StepPosition, CapturePair, ReturnToAutomatic, AutoAdjust and CaptureOne: the serial of
    // the picture on the screen (0 to 2,147,483,647). Whether it is stale is for
    // the session.
    std::uint32_t seen_serial{0};
    // ReleaseCameraHold: the holdSerial of the row whose button was pressed (1 to 2,147,483,647).
    std::uint32_t seen_hold_serial{0};
    // ApproveCaptureSettings: the settingsSerial on the screen (1 to 2,147,483,647).
    std::uint32_t seen_settings_serial{0};
    // CameraSettings only. `camera_alias` (above) is the camera of a pick. None of these is a value of a setting: the entry is
    // the place in the list of the cell that the Agent sent (0 to kWpdAgentV3CameraSettingsMaxEntry), and the Agent takes the
    // value back from its own read. The two serials are those of the panel and of the confirmation the operator saw (1 to
    // 2,147,483,647). A field the action does not have is meaningless.
    WpdAgentV3CameraSettingsAction settings_action{WpdAgentV3CameraSettingsAction::OpenPanel};
    WpdAgentV3CameraSettingsItem settings_item{WpdAgentV3CameraSettingsItem::Iso};
    std::uint32_t settings_entry{0};
    std::uint32_t seen_panel_serial{0};
    std::uint32_t seen_view_serial{0};
    // Recalibration only (#351, #439). `seen_flow_serial` is the flowSerial of the answer to `calibration` that the operator saw
    // (1 to 2,147,483,647; every action but `open`), and `seen_outcome_id` the outcomeId of its outcome (1 to 2,147,483,647; the
    // four actions that decide on a result). A field the action does not have is meaningless.
    WpdAgentV3RecalibrationAction recalibration_action{WpdAgentV3RecalibrationAction::Open};
    std::uint32_t seen_flow_serial{0};
    std::uint32_t seen_outcome_id{0};
    // MoveAfArea only (#351, #426). `camera_alias` (above) is the camera whose picture was clicked. `af_seen_frame` is the frame
    // number of that picture (1 to 2,147,483,647, as the frameNumber of a frame answer), `af_frame_width` and `af_frame_height` its
    // size (1 to kWpdAgentMaxFrameDimension) and `af_x`, `af_y` the clicked pixel of it (0 to width - 1, 0 to height - 1). They are
    // pixels of the JPEG, not a place in the camera: the Agent works out the place from its own record of that frame. A field the
    // press does not have is meaningless.
    std::uint32_t af_seen_frame{0};
    std::uint32_t af_frame_width{0};
    std::uint32_t af_frame_height{0};
    std::uint32_t af_x{0};
    std::uint32_t af_y{0};
    // MoveAfAreaJoined only (#442): the same fields as MoveAfArea have (`af_seen_frame`, `af_frame_width`, `af_frame_height`, `af_x` and
    // `af_y`; the picture is the composite picture, so its size is at most kWpdAgentV3MaxJoinedFrameDimension), no camera, and the
    // placement serial of that picture (0 to kWpdAgentV3MaxJoinedSerial).
    std::uint64_t af_joined_seen_serial{0};
    // AdjustResult only (#445): the action, the run of the result on the screen and the adjustSerial of the resultAdjust answer on
    // the screen. A step also has `direction` and `size` (the fields of StepPosition).
    WpdAgentV3ResultAdjustAction adjust_action{WpdAgentV3ResultAdjustAction::Step};
    std::string adjust_run_id;
    std::uint32_t seen_adjust_serial{0};
    // ResultPreview only (#446): the crop that is asked for (empty: no crop, the state of the preview only) and the number of the
    // preview the screen is waiting for (0 to kWpdAgentV3MaxCounter). A crop is returned for that number only.
    std::optional<WpdAgentV3SeamCropSlot> preview_slot;
    std::uint32_t preview_serial{0};
    // DismissResult only (#449): the run of the result that was on the screen when it was put away.
    std::string dismiss_run_id;
    // SwapSides, TurnCamera and TurnBoth only (#463): the rigLayoutSerial of the answer on the screen (1 to 2,147,483,647). TurnCamera
    // names its body in `camera_alias` (above); TurnCamera and TurnBoth give the direction of the quarter turn.
    std::uint32_t seen_rig_layout_serial{0};
    WpdAgentV3TurnDirection turn_direction{WpdAgentV3TurnDirection::Clockwise};
};

// The fields of a MoveAfAreaJoined press, as the Agent's session takes them (#442). Made from the request by
// WpdAgentV3MoveAfAreaJoinedPressOf; the range of every field is the one the reader of the request checks.
struct WpdAgentV3MoveAfAreaJoinedPress {
    std::uint32_t seen_frame{0};
    std::uint64_t seen_serial{0};
    std::uint32_t frame_width{0};
    std::uint32_t frame_height{0};
    std::uint32_t x{0};
    std::uint32_t y{0};
    friend bool operator==(const WpdAgentV3MoveAfAreaJoinedPress&, const WpdAgentV3MoveAfAreaJoinedPress&) = default;
};

[[nodiscard]] inline WpdAgentV3MoveAfAreaJoinedPress WpdAgentV3MoveAfAreaJoinedPressOf(const WpdAgentV3Request& request) noexcept {
    return WpdAgentV3MoveAfAreaJoinedPress{request.af_seen_frame, request.af_joined_seen_serial, request.af_frame_width,
        request.af_frame_height, request.af_x, request.af_y};
}

// The fields of an AdjustResult press, as the Agent's session takes them (#445). `direction` and `size` mean something for Step only.
struct WpdAgentV3AdjustResultPress {
    WpdAgentV3ResultAdjustAction action{WpdAgentV3ResultAdjustAction::Step};
    std::string run_id;
    std::uint32_t seen_adjust_serial{0};
    WpdAgentV2Direction direction{WpdAgentV2Direction::Left};
    WpdAgentV2StepSize size{WpdAgentV2StepSize::Fine};
    friend bool operator==(const WpdAgentV3AdjustResultPress&, const WpdAgentV3AdjustResultPress&) = default;
};

[[nodiscard]] inline WpdAgentV3AdjustResultPress WpdAgentV3AdjustResultPressOf(const WpdAgentV3Request& request) {
    return WpdAgentV3AdjustResultPress{request.adjust_action, request.adjust_run_id, request.seen_adjust_serial, request.direction,
        request.size};
}

// The optional parts that the Agent offers beyond the three that have their own flags of the reader (recording destination
// preparation, camera settings, seam view): the AF area, the one-button recalibration, the capture of one camera and the joined
// AF area part (#442). A part that is not offered is refused as an operation that is not known (UnsupportedOperation) and as a press
// that is not known (UnknownPress), as an Agent built without it answers. All are off unless the caller says so. `af_area_joined`
// offers the operation `afAreaJoined` and the press MoveAfAreaJoined. `af_area_marks`
// offers the operation `afAreaMarks` (#442); it has no press, and an Agent offers it with the AF area (the caller's rule again).
// `result_adjust` offers the operation `resultAdjust` and the press AdjustResult (#445). `result_preview` offers the operation
// `resultPreview` (#446); it has no press, and an Agent offers it with `result_adjust` (the caller's rule again). `result_dismiss`
// offers the press DismissResult (#449); it has no operation. `sends_ended` offers the operation `readSendsEnded` (#451); it has no press
// and takes no field. `composite_overlap` offers the operation `compositeOverlap` (#454); it has no press and takes no field, and an Agent
// offers it with the composite frame of its stage 2 (the caller's rule). `result_originals` offers the operation `resultOriginals` (#458); it
// has no press and takes no field, and an Agent offers it when it can capture (the caller's rule).
struct WpdAgentV3OptionalParts {
    bool af_area{false};
    bool calibration{false};
    bool one_camera_capture{false};
    bool af_area_joined{false};
    bool af_area_marks{false};
    bool result_adjust{false};
    bool result_preview{false};
    bool result_dismiss{false};
    bool sends_ended{false};
    bool composite_overlap{false};
    bool result_originals{false};
    // (#463) `rig_layout` offers the operation `rigLayout` and the press SwapSides. `rig_layout_turn` offers the presses TurnCamera and
    // TurnBoth; it has no operation, and an Agent offers it with `rig_layout` (the caller's rule). The Agent offers the turns from stage 2
    // of #463; when `rig_layout_turn` is off, those presses are refused as a press that is not known, as an older Agent answers.
    bool rig_layout{false};
    bool rig_layout_turn{false};
};

struct WpdAgentV3RequestParse {
    bool ok{false};
    // Valid when ok.
    WpdAgentV3Request request;
    // Valid when !ok.
    WpdAgentV3Rejection rejection{WpdAgentV3Rejection::AgentFailure};
    // The request id to answer with when !ok: the request's own id when it was
    // read and has the right shape, otherwise "rejected".
    std::string request_id = std::string(kWpdAgentRejectedRequestId);
};

namespace wpd_agent_v3_detail {

[[nodiscard]] inline WpdAgentV3RequestParse RefuseRequest(WpdAgentV3Rejection rejection, std::string request_id) {
    WpdAgentV3RequestParse result;
    result.ok = false;
    result.rejection = rejection;
    result.request_id = std::move(request_id);
    return result;
}

[[nodiscard]] inline WpdAgentV3RequestParse RefuseRequest(WpdAgentV3Rejection rejection) {
    return RefuseRequest(rejection, std::string(kWpdAgentRejectedRequestId));
}

[[nodiscard]] inline bool IsRegisteredAlias(std::string_view alias, const std::vector<std::string>& registered_aliases) {
    // Exact comparison only: "cam-a" is not "CAM-A".
    return IsWpdAgentCameraAlias(alias) &&
           std::find(registered_aliases.begin(), registered_aliases.end(), alias) != registered_aliases.end();
}

// The fields of each press, the press name and id first.
[[nodiscard]] inline bool PressFieldsMatch(const JsonValue& payload, WpdAgentV3Press press) {
    switch (press) {
    case WpdAgentV3Press::StartLive:
    case WpdAgentV3Press::StopLive:
    case WpdAgentV3Press::PrepareRecordingDestination:
        return HasExactKeys(payload, {"press", "pressId"});
    case WpdAgentV3Press::AutoFocus:
    case WpdAgentV3Press::FocusNear:
    case WpdAgentV3Press::FocusFar:
        return HasExactKeys(payload, {"press", "pressId", "cameraAlias"});
    case WpdAgentV3Press::StepPosition:
        return HasExactKeys(payload, {"press", "pressId", "cameraAlias", "direction", "size", "seenSerial"});
    case WpdAgentV3Press::CapturePair:
    case WpdAgentV3Press::ReturnToAutomatic:
    case WpdAgentV3Press::AutoAdjust:
        return HasExactKeys(payload, {"press", "pressId", "seenSerial"});
    case WpdAgentV3Press::ReleaseCameraHold:
        return HasExactKeys(payload, {"press", "pressId", "seenHoldSerial"});
    case WpdAgentV3Press::ApproveCaptureSettings:
        return HasExactKeys(payload, {"press", "pressId", "seenSettingsSerial"});
    case WpdAgentV3Press::CameraSettings:
        // The fields depend on the action: CameraSettingsFieldsMatch.
        return false;
    case WpdAgentV3Press::Recalibration:
        // The fields depend on the action: RecalibrationFieldsMatch.
        return false;
    case WpdAgentV3Press::MoveAfArea:
        // The clicked pixel of a frame of a camera, and nothing else: no place of the camera, no opcode, no value.
        return HasExactKeys(payload, {"press", "pressId", "cameraAlias", "seenFrame", "frameWidth", "frameHeight", "x", "y"});
    case WpdAgentV3Press::CaptureOne:
        // The camera to shoot and the serial of the picture on the screen, and nothing else: no value, no number of shots.
        return HasExactKeys(payload, {"press", "pressId", "cameraAlias", "seenSerial"});
    case WpdAgentV3Press::MoveAfAreaJoined:
        // The clicked pixel of the composite picture that was on the screen and which picture it was, and nothing else: no camera,
        // no place of a camera, no opcode, no value.
        return HasExactKeys(payload, {"press", "pressId", "seenFrame", "seenSerial", "frameWidth", "frameHeight", "x", "y"});
    case WpdAgentV3Press::AdjustResult:
        // The fields depend on the action: AdjustResultFieldsMatch.
        return false;
    case WpdAgentV3Press::DismissResult:
        // The run of the result that was put away, and nothing else: no camera, no serial, no value.
        return HasExactKeys(payload, {"press", "pressId", "runId"});
    case WpdAgentV3Press::SwapSides:
        // The serial of the placement answer the operator saw, and nothing else: no body, no count of turns, no path.
        return HasExactKeys(payload, {"press", "pressId", "rigLayoutSerial"});
    case WpdAgentV3Press::TurnCamera:
        return HasExactKeys(payload, {"press", "pressId", "rigLayoutSerial", "cameraAlias", "direction"});
    case WpdAgentV3Press::TurnBoth:
        return HasExactKeys(payload, {"press", "pressId", "rigLayoutSerial", "direction"});
    }
    return false;
}

// The fields of a CameraSettings press of `action`: press, pressId and action, then the fields of the action in this order.
[[nodiscard]] inline std::vector<std::string_view> CameraSettingsFieldNames(WpdAgentV3CameraSettingsAction action) {
    std::vector<std::string_view> names{"press", "pressId", "action"};
    if (WpdAgentV3CameraSettingsActionNamesCamera(action)) names.push_back("cameraAlias");
    if (WpdAgentV3CameraSettingsActionNamesItem(action)) names.push_back("item");
    if (WpdAgentV3CameraSettingsActionNamesEntry(action)) names.push_back("entry");
    if (WpdAgentV3CameraSettingsActionNamesPanel(action)) names.push_back("seenPanelSerial");
    if (WpdAgentV3CameraSettingsActionNamesView(action)) names.push_back("seenViewSerial");
    return names;
}

[[nodiscard]] inline bool CameraSettingsFieldsMatch(const JsonValue& payload, WpdAgentV3CameraSettingsAction action) {
    const auto names = CameraSettingsFieldNames(action);
    if (payload.kind != JsonKind::object || payload.object.size() != names.size()) return false;
    return std::all_of(names.begin(), names.end(), [&payload](std::string_view name) {
        return payload.object.contains(std::string(name));
    });
}

// Steps 8 to 10 of a CameraSettings press (the press name was read and the press is offered): the action, then the fields of
// the action (a missing or an extra field, among them any value), their types and ranges, then the press id, the camera and
// the item. The order of the refusals is the one of the other presses.
[[nodiscard]] inline WpdAgentV3RequestParse ParseCameraSettingsPress(
    const JsonValue& payload, const std::vector<std::string>& registered_aliases, WpdAgentV3Request request) {
    const std::string id = request.request_id;
    // 8. The action is part of the name of the press: a missing action is a missing field, an unknown one an unknown press.
    if (!payload.object.contains("action")) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
    const JsonValue* action = Member(payload, "action", JsonKind::string);
    if (action == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    const auto known_action = WpdAgentV3CameraSettingsActionFromName(action->string);
    if (!known_action.has_value()) return RefuseRequest(WpdAgentV3Rejection::UnknownPress, id);
    // 9. The fields of this action, then their types and ranges.
    if (!CameraSettingsFieldsMatch(payload, *known_action)) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
    const JsonValue* press_id = Member(payload, "pressId", JsonKind::string);
    if (press_id == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    const JsonValue* alias = nullptr;
    const JsonValue* item = nullptr;
    if (WpdAgentV3CameraSettingsActionNamesCamera(*known_action)) {
        alias = Member(payload, "cameraAlias", JsonKind::string);
        if (alias == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    }
    if (WpdAgentV3CameraSettingsActionNamesItem(*known_action)) {
        item = Member(payload, "item", JsonKind::string);
        if (item == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    }
    if (WpdAgentV3CameraSettingsActionNamesEntry(*known_action)) {
        const auto entry = ReadCount(payload.object.at("entry"), 0U, kWpdAgentV3CameraSettingsMaxEntry);
        if (!entry.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        request.settings_entry = *entry;
    }
    if (WpdAgentV3CameraSettingsActionNamesPanel(*known_action)) {
        const auto seen = ReadCount(payload.object.at("seenPanelSerial"), 1U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        request.seen_panel_serial = *seen;
    }
    if (WpdAgentV3CameraSettingsActionNamesView(*known_action)) {
        const auto seen = ReadCount(payload.object.at("seenViewSerial"), 1U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        request.seen_view_serial = *seen;
    }
    // 10. The values, in this order. An item outside the five has no refusal of its own: it is a value of the wrong kind.
    if (!IsWpdAgentPressId(press_id->string)) return RefuseRequest(WpdAgentV3Rejection::InvalidPressId, id);
    request.press = WpdAgentV3Press::CameraSettings;
    request.press_id = press_id->string;
    request.settings_action = *known_action;
    if (alias != nullptr) {
        if (!IsRegisteredAlias(alias->string, registered_aliases)) {
            return RefuseRequest(WpdAgentV3Rejection::UnknownCameraAlias, id);
        }
        request.camera_alias = alias->string;
    }
    if (item != nullptr) {
        const auto known_item = WpdAgentV3CameraSettingsItemFromName(item->string);
        if (!known_item.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        request.settings_item = *known_item;
    }
    WpdAgentV3RequestParse accepted;
    accepted.ok = true;
    accepted.request = std::move(request);
    return accepted;
}

// The fields of a Recalibration press of `action`: press, pressId and action, then the fields of the action in this order.
[[nodiscard]] inline std::vector<std::string_view> RecalibrationFieldNames(WpdAgentV3RecalibrationAction action) {
    std::vector<std::string_view> names{"press", "pressId", "action"};
    if (WpdAgentV3RecalibrationActionNamesFlow(action)) names.push_back("seenFlowSerial");
    if (WpdAgentV3RecalibrationActionNamesOutcome(action)) names.push_back("seenOutcomeId");
    return names;
}

[[nodiscard]] inline bool RecalibrationFieldsMatch(const JsonValue& payload, WpdAgentV3RecalibrationAction action) {
    const auto names = RecalibrationFieldNames(action);
    if (payload.kind != JsonKind::object || payload.object.size() != names.size()) return false;
    return std::all_of(names.begin(), names.end(), [&payload](std::string_view name) {
        return payload.object.contains(std::string(name));
    });
}

// Steps 8 to 10 of a Recalibration press (the press name was read and the press is offered), in the order of the camera settings
// press: the action, then the fields of the action (a missing or an extra field), their types and ranges, then the press id.
[[nodiscard]] inline WpdAgentV3RequestParse ParseRecalibrationPress(const JsonValue& payload, WpdAgentV3Request request) {
    const std::string id = request.request_id;
    // 8. The action is part of the name of the press: a missing action is a missing field, an unknown one an unknown press.
    if (!payload.object.contains("action")) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
    const JsonValue* action = Member(payload, "action", JsonKind::string);
    if (action == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    const auto known_action = WpdAgentV3RecalibrationActionFromName(action->string);
    if (!known_action.has_value()) return RefuseRequest(WpdAgentV3Rejection::UnknownPress, id);
    // 9. The fields of this action, then their types and ranges (0, a number out of range and a number that is not whole are
    // the wrong type).
    if (!RecalibrationFieldsMatch(payload, *known_action)) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
    const JsonValue* press_id = Member(payload, "pressId", JsonKind::string);
    if (press_id == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    if (WpdAgentV3RecalibrationActionNamesFlow(*known_action)) {
        const auto seen = ReadCount(payload.object.at("seenFlowSerial"), 1U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        request.seen_flow_serial = *seen;
    }
    if (WpdAgentV3RecalibrationActionNamesOutcome(*known_action)) {
        const auto seen = ReadCount(payload.object.at("seenOutcomeId"), 1U, kWpdAgentV3MaxCounter);
        if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        request.seen_outcome_id = *seen;
    }
    // 10. The press id.
    if (!IsWpdAgentPressId(press_id->string)) return RefuseRequest(WpdAgentV3Rejection::InvalidPressId, id);
    request.press = WpdAgentV3Press::Recalibration;
    request.press_id = press_id->string;
    request.recalibration_action = *known_action;
    WpdAgentV3RequestParse accepted;
    accepted.ok = true;
    accepted.request = std::move(request);
    return accepted;
}

// The fields of an AdjustResult press of `action`: press, pressId, action, runId and seenAdjustSerial, then direction and size for a
// step only (#445). A step names a direction and a size, never an amount of pixels or degrees.
[[nodiscard]] inline std::vector<std::string_view> AdjustResultFieldNames(WpdAgentV3ResultAdjustAction action) {
    std::vector<std::string_view> names{"press", "pressId", "action", "runId", "seenAdjustSerial"};
    if (action == WpdAgentV3ResultAdjustAction::Step) {
        names.push_back("direction");
        names.push_back("size");
    }
    return names;
}

[[nodiscard]] inline bool AdjustResultFieldsMatch(const JsonValue& payload, WpdAgentV3ResultAdjustAction action) {
    const auto names = AdjustResultFieldNames(action);
    if (payload.kind != JsonKind::object || payload.object.size() != names.size()) return false;
    return std::all_of(names.begin(), names.end(), [&payload](std::string_view name) {
        return payload.object.contains(std::string(name));
    });
}

// Steps 8 to 10 of an AdjustResult press (the press name was read and the press is offered), in the order of the recalibration press:
// the action, then the fields of the action (a missing or an extra field), their types and ranges, then the values.
[[nodiscard]] inline WpdAgentV3RequestParse ParseAdjustResultPress(const JsonValue& payload, WpdAgentV3Request request) {
    const std::string id = request.request_id;
    // 8. The action is part of the name of the press: a missing action is a missing field, an unknown one an unknown press.
    if (!payload.object.contains("action")) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
    const JsonValue* action = Member(payload, "action", JsonKind::string);
    if (action == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    const auto known_action = WpdAgentV3ResultAdjustActionFromName(action->string);
    if (!known_action.has_value()) return RefuseRequest(WpdAgentV3Rejection::UnknownPress, id);
    // 9. The fields of this action, then their types and ranges (a number out of range and a number that is not whole are the wrong
    // type).
    if (!AdjustResultFieldsMatch(payload, *known_action)) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
    const JsonValue* press_id = Member(payload, "pressId", JsonKind::string);
    if (press_id == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    const JsonValue* run_id = Member(payload, "runId", JsonKind::string);
    if (run_id == nullptr || !IsWpdAgentV3RunId(run_id->string)) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    const auto seen = ReadCount(payload.object.at("seenAdjustSerial"), 0U, kWpdAgentV3MaxCounter);
    if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    const JsonValue* direction = nullptr;
    const JsonValue* size = nullptr;
    if (*known_action == WpdAgentV3ResultAdjustAction::Step) {
        direction = Member(payload, "direction", JsonKind::string);
        size = Member(payload, "size", JsonKind::string);
        if (direction == nullptr || size == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
    }
    // 10. The values, in this order: the press id, then the direction and the size of a step.
    if (!IsWpdAgentPressId(press_id->string)) return RefuseRequest(WpdAgentV3Rejection::InvalidPressId, id);
    if (direction != nullptr) {
        const auto known_direction = WpdAgentV2DirectionFromName(direction->string);
        if (!known_direction.has_value()) return RefuseRequest(WpdAgentV3Rejection::UnknownDirection, id);
        const auto known_size = WpdAgentV2StepSizeFromName(size->string);
        if (!known_size.has_value()) return RefuseRequest(WpdAgentV3Rejection::UnknownStepSize, id);
        request.direction = *known_direction;
        request.size = *known_size;
    }
    request.press = WpdAgentV3Press::AdjustResult;
    request.press_id = press_id->string;
    request.adjust_action = *known_action;
    request.adjust_run_id = run_id->string;
    request.seen_adjust_serial = *seen;
    WpdAgentV3RequestParse accepted;
    accepted.ok = true;
    accepted.request = std::move(request);
    return accepted;
}

[[nodiscard]] inline WpdAgentV3RequestParse ParseRequestChecked(
    std::string_view json, const std::vector<std::string>& registered_aliases,
    bool allow_recording_destination_preparation, bool allow_camera_settings, bool allow_seam_view,
    const WpdAgentV3OptionalParts& optional_parts) {
    // 0. Too large: not parsed at all.
    if (json.size() > kWpdAgentMaxRequestBytes) return RefuseRequest(WpdAgentV3Rejection::RequestTooLarge);

    // 1. Not JSON, not an object, too deep.
    JsonValue root;
    try {
        root = Parser<kWpdAgentMaxRequestBytes>(json).Parse();
    } catch (const JsonReadFailure&) {
        return RefuseRequest(WpdAgentV3Rejection::MalformedEnvelope);
    }
    if (root.kind != JsonKind::object || JsonDepth(root) > kWpdAgentMaxJsonDepth) {
        return RefuseRequest(WpdAgentV3Rejection::MalformedEnvelope);
    }
    const std::string safe_id = SafeRequestIdOf(root);

    // 2. Envelope fields: exactly the six.
    if (!HasExactKeys(root, {"schemaVersion", "simulation", "marker", "requestId", "operation", "payload"})) {
        return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, safe_id);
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
        return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, safe_id);
    }

    // 4. Protocol identity (a v2 envelope is refused here, in the v3 envelope).
    if (schema->string != kWpdAgentV3SchemaVersion || simulation->boolean || marker->string != kWpdAgentMarker) {
        return RefuseRequest(WpdAgentV3Rejection::WpdDualProtocolRequired, safe_id);
    }

    // 5. Request id shape (the answer then carries "rejected").
    if (!IsWpdAgentRequestId(request_id->string)) return RefuseRequest(WpdAgentV3Rejection::InvalidRequestId);

    // 6. Operation (the payload is not looked at yet).
    const auto known_operation = WpdAgentV3OperationFromName(operation->string);
    if (!known_operation.has_value() ||
        (*known_operation == WpdAgentV3Operation::RecordingDestinationPreparation && !allow_recording_destination_preparation) ||
        (*known_operation == WpdAgentV3Operation::CameraSettings && !allow_camera_settings) ||
        (*known_operation == WpdAgentV3Operation::SeamView && !allow_seam_view) ||
        (*known_operation == WpdAgentV3Operation::AfArea && !optional_parts.af_area) ||
        (*known_operation == WpdAgentV3Operation::Calibration && !optional_parts.calibration) ||
        (*known_operation == WpdAgentV3Operation::OneCameraCapture && !optional_parts.one_camera_capture) ||
        (*known_operation == WpdAgentV3Operation::AfAreaJoined && !optional_parts.af_area_joined) ||
        (*known_operation == WpdAgentV3Operation::AfAreaMarks && !optional_parts.af_area_marks) ||
        (*known_operation == WpdAgentV3Operation::ResultAdjust && !optional_parts.result_adjust) ||
        (*known_operation == WpdAgentV3Operation::ResultPreview && !optional_parts.result_preview) ||
        (*known_operation == WpdAgentV3Operation::ReadSendsEnded && !optional_parts.sends_ended) ||
        (*known_operation == WpdAgentV3Operation::CompositeOverlap && !optional_parts.composite_overlap) ||
        (*known_operation == WpdAgentV3Operation::ResultOriginals && !optional_parts.result_originals) ||
        (*known_operation == WpdAgentV3Operation::RigLayout && !optional_parts.rig_layout)) {
        return RefuseRequest(WpdAgentV3Rejection::UnsupportedOperation, request_id->string);
    }

    WpdAgentV3Request request;
    request.request_id = request_id->string;
    request.operation = *known_operation;
    const std::string& id = request.request_id;

    // 7 to 10. Payload fields, then payload types, then payload values.
    switch (*known_operation) {
    case WpdAgentV3Operation::Hello:
    case WpdAgentV3Operation::State:
    case WpdAgentV3Operation::CompositeFrame:
    case WpdAgentV3Operation::RecordingDestinationPreparation:
    case WpdAgentV3Operation::CameraSettings:
    case WpdAgentV3Operation::SeamView:
    // The AF area, the calibration, the one-camera capture, the joined AF area and the AF area marks are read without a field, as the
    // seam view is.
    case WpdAgentV3Operation::AfArea:
    case WpdAgentV3Operation::Calibration:
    case WpdAgentV3Operation::OneCameraCapture:
    case WpdAgentV3Operation::AfAreaJoined:
    case WpdAgentV3Operation::AfAreaMarks:
    // The hand adjustment of the result screen (#445) is read without a field as well: the run it speaks of is in its answer.
    case WpdAgentV3Operation::ResultAdjust:
    // Whether the Agent sends nothing more to a camera (#451) is read without a field too.
    case WpdAgentV3Operation::ReadSendsEnded:
    // The overlap of the joined live picture (#454) is read without a field as well: the picture it speaks of is in its answer.
    case WpdAgentV3Operation::CompositeOverlap:
    // The saved originals of the result on the screen (#458) are read without a field too: the run they speak of is in its answer.
    case WpdAgentV3Operation::ResultOriginals:
    // The placement of the two bodies (#463) is read without a field too: the serial it carries is in its answer.
    case WpdAgentV3Operation::RigLayout:
        if (!payload->object.empty()) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
        break;
    case WpdAgentV3Operation::Frame: {
        if (!HasExactKeys(*payload, {"cameraAlias"})) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
        const JsonValue* alias = Member(*payload, "cameraAlias", JsonKind::string);
        if (alias == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        if (!IsRegisteredAlias(alias->string, registered_aliases)) {
            return RefuseRequest(WpdAgentV3Rejection::UnknownCameraAlias, id);
        }
        request.camera_alias = alias->string;
        break;
    }
    case WpdAgentV3Operation::ResultPreview: {
        // The two fields (#446): the crop that is asked for (a slot of the seam view's table, or null for the state only) and the
        // number of the preview the screen waits for. A slot that is not in the table and a number out of range are the wrong type.
        if (!HasExactKeys(*payload, {"slot", "previewSerial"})) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
        const JsonValue& slot = payload->object.at("slot");
        if (slot.kind == JsonKind::string) {
            const auto known_slot = WpdAgentV3SeamCropSlotFromName(slot.string);
            if (!known_slot.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            request.preview_slot = *known_slot;
        } else if (slot.kind != JsonKind::null_value) {
            return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        }
        const auto serial = ReadCount(payload->object.at("previewSerial"), 0U, kWpdAgentV3MaxCounter);
        if (!serial.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        request.preview_serial = *serial;
        break;
    }
    case WpdAgentV3Operation::Press: {
        // 7. The press name is the one field every press has.
        if (!payload->object.contains("press")) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
        const JsonValue* press = Member(*payload, "press", JsonKind::string);
        if (press == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        // 8. The press table.
        const std::optional<WpdAgentV3Press> known_press = WpdAgentV3PressFromName(press->string);
        if (!known_press.has_value() ||
            (*known_press == WpdAgentV3Press::PrepareRecordingDestination && !allow_recording_destination_preparation) ||
            (*known_press == WpdAgentV3Press::CameraSettings && !allow_camera_settings) ||
            (*known_press == WpdAgentV3Press::MoveAfArea && !optional_parts.af_area) ||
            (*known_press == WpdAgentV3Press::Recalibration && !optional_parts.calibration) ||
            (*known_press == WpdAgentV3Press::CaptureOne && !optional_parts.one_camera_capture) ||
            (*known_press == WpdAgentV3Press::MoveAfAreaJoined && !optional_parts.af_area_joined) ||
            (*known_press == WpdAgentV3Press::AdjustResult && !optional_parts.result_adjust) ||
            (*known_press == WpdAgentV3Press::DismissResult && !optional_parts.result_dismiss) ||
            (*known_press == WpdAgentV3Press::SwapSides && !optional_parts.rig_layout) ||
            (*known_press == WpdAgentV3Press::TurnCamera && !(optional_parts.rig_layout && optional_parts.rig_layout_turn)) ||
            (*known_press == WpdAgentV3Press::TurnBoth && !(optional_parts.rig_layout && optional_parts.rig_layout_turn))) {
            return RefuseRequest(WpdAgentV3Rejection::UnknownPress, id);
        }
        if (*known_press == WpdAgentV3Press::CameraSettings) {
            return ParseCameraSettingsPress(*payload, registered_aliases, std::move(request));
        }
        if (*known_press == WpdAgentV3Press::Recalibration) {
            return ParseRecalibrationPress(*payload, std::move(request));
        }
        if (*known_press == WpdAgentV3Press::AdjustResult) {
            return ParseAdjustResultPress(*payload, std::move(request));
        }
        // 9. The fields of this press (a missing or an extra field), then their
        // types and ranges (a serial of the wrong type, or 0 where 1 is the least).
        if (!PressFieldsMatch(*payload, *known_press)) return RefuseRequest(WpdAgentV3Rejection::UnexpectedField, id);
        const JsonValue* press_id = Member(*payload, "pressId", JsonKind::string);
        if (press_id == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        if (*known_press == WpdAgentV3Press::DismissResult) {
            // The run has the form of a run id (a string of another form is the wrong type, as in an AdjustResult press).
            const JsonValue* run_id = Member(*payload, "runId", JsonKind::string);
            if (run_id == nullptr || !IsWpdAgentV3RunId(run_id->string)) {
                return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            }
            request.dismiss_run_id = run_id->string;
        }
        const JsonValue* turn_direction = nullptr;
        if (PressHasRigLayoutSerial(*known_press)) {
            // The serial is counted from 1 as the answer's is (a number out of range or that is not whole is the wrong type).
            const auto seen = ReadCount(payload->object.at("rigLayoutSerial"), 1U, kWpdAgentV3MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            request.seen_rig_layout_serial = *seen;
            if (*known_press != WpdAgentV3Press::SwapSides) {
                turn_direction = Member(*payload, "direction", JsonKind::string);
                if (turn_direction == nullptr) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            }
        }
        const bool step = *known_press == WpdAgentV3Press::StepPosition;
        const JsonValue* alias = nullptr;
        const JsonValue* direction = nullptr;
        const JsonValue* size = nullptr;
        if (step || IsFocusPress(*known_press) || *known_press == WpdAgentV3Press::MoveAfArea ||
            *known_press == WpdAgentV3Press::CaptureOne || *known_press == WpdAgentV3Press::TurnCamera) {
            alias = Member(*payload, "cameraAlias", JsonKind::string);
            if (!alias) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
        }
        if (*known_press == WpdAgentV3Press::MoveAfArea) {
            // The frame number is counted from 1, as the one of a frame answer; the size is the largest picture the Agent
            // sends; the pixel is inside the frame (a number out of range or that is not whole is the wrong type).
            const auto seen_frame = ReadCount(payload->object.at("seenFrame"), 1U, kWpdAgentV3MaxCounter);
            const auto frame_width = ReadCount(payload->object.at("frameWidth"), 1U, kWpdAgentMaxFrameDimension);
            const auto frame_height = ReadCount(payload->object.at("frameHeight"), 1U, kWpdAgentMaxFrameDimension);
            if (!seen_frame.has_value() || !frame_width.has_value() || !frame_height.has_value()) {
                return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            }
            const auto pixel_x = ReadCount(payload->object.at("x"), 0U, *frame_width - 1U);
            const auto pixel_y = ReadCount(payload->object.at("y"), 0U, *frame_height - 1U);
            if (!pixel_x.has_value() || !pixel_y.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            request.af_seen_frame = *seen_frame;
            request.af_frame_width = *frame_width;
            request.af_frame_height = *frame_height;
            request.af_x = *pixel_x;
            request.af_y = *pixel_y;
        }
        if (*known_press == WpdAgentV3Press::MoveAfAreaJoined) {
            // The picture is the composite picture: numbered from 1 as a composite frame answer is, its serial is whole and at most
            // kWpdAgentV3MaxJoinedSerial, its size is at most the largest composite picture; the pixel is inside it (a number out of
            // range or that is not whole is the wrong type).
            const auto seen_frame = ReadCount(payload->object.at("seenFrame"), 1U, kWpdAgentV3MaxCounter);
            const auto seen_serial = ReadCount64(payload->object.at("seenSerial"), 0U, kWpdAgentV3MaxJoinedSerial);
            const auto frame_width = ReadCount(payload->object.at("frameWidth"), 1U, kWpdAgentV3MaxJoinedFrameDimension);
            const auto frame_height = ReadCount(payload->object.at("frameHeight"), 1U, kWpdAgentV3MaxJoinedFrameDimension);
            if (!seen_frame.has_value() || !seen_serial.has_value() || !frame_width.has_value() || !frame_height.has_value()) {
                return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            }
            const auto pixel_x = ReadCount(payload->object.at("x"), 0U, *frame_width - 1U);
            const auto pixel_y = ReadCount(payload->object.at("y"), 0U, *frame_height - 1U);
            if (!pixel_x.has_value() || !pixel_y.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            request.af_seen_frame = *seen_frame;
            request.af_joined_seen_serial = *seen_serial;
            request.af_frame_width = *frame_width;
            request.af_frame_height = *frame_height;
            request.af_x = *pixel_x;
            request.af_y = *pixel_y;
        }
        if (step) {
            direction = Member(*payload, "direction", JsonKind::string);
            size = Member(*payload, "size", JsonKind::string);
            if (alias == nullptr || direction == nullptr || size == nullptr) {
                return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            }
        }
        if (PressHasSeenSerial(*known_press)) {
            const auto seen = ReadCount(payload->object.at("seenSerial"), 0U, kWpdAgentV3MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            request.seen_serial = *seen;
        }
        if (*known_press == WpdAgentV3Press::ReleaseCameraHold) {
            const auto seen = ReadCount(payload->object.at("seenHoldSerial"), 1U, kWpdAgentV3MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            request.seen_hold_serial = *seen;
        }
        if (*known_press == WpdAgentV3Press::ApproveCaptureSettings) {
            const auto seen = ReadCount(payload->object.at("seenSettingsSerial"), 1U, kWpdAgentV3MaxCounter);
            if (!seen.has_value()) return RefuseRequest(WpdAgentV3Rejection::InvalidFieldType, id);
            request.seen_settings_serial = *seen;
        }
        // 10. The values, in this order.
        if (!IsWpdAgentPressId(press_id->string)) return RefuseRequest(WpdAgentV3Rejection::InvalidPressId, id);
        request.press = *known_press;
        request.press_id = press_id->string;
        if (alias) {
            if (!IsRegisteredAlias(alias->string, registered_aliases)) {
                return RefuseRequest(WpdAgentV3Rejection::UnknownCameraAlias, id);
            }
            request.camera_alias = alias->string;
        }
        if (step) {
            const auto known_direction = WpdAgentV2DirectionFromName(direction->string);
            if (!known_direction.has_value()) return RefuseRequest(WpdAgentV3Rejection::UnknownDirection, id);
            const auto known_size = WpdAgentV2StepSizeFromName(size->string);
            if (!known_size.has_value()) return RefuseRequest(WpdAgentV3Rejection::UnknownStepSize, id);
            request.direction = *known_direction;
            request.size = *known_size;
        }
        if (turn_direction != nullptr) {
            // A name that is not a direction of a turn is refused with UnknownDirection, the refusal of an unknown direction of a step.
            const auto known_turn = WpdAgentV3TurnDirectionFromName(turn_direction->string);
            if (!known_turn.has_value()) return RefuseRequest(WpdAgentV3Rejection::UnknownDirection, id);
            request.turn_direction = *known_turn;
        }
        break;
    }
    }
    WpdAgentV3RequestParse accepted;
    accepted.ok = true;
    accepted.request = std::move(request);
    return accepted;
}

} // namespace wpd_agent_v3_detail

// Reads one request. `registered_aliases` is what `hello` returned. Never throws:
// anything that was not foreseen becomes AgentFailure.
//
// What this does not decide (the caller does, after a true `ok`): for a press,
// PressAlreadySeen, PressIdTableFull, CameraNotMovable and PressNotAllowed with
// its code, which WpdAgentV3JudgePress (wpd_camera_agent_v3_press_judge.hpp)
// decides in that order; and the unavailable and too large pictures.
// `allow_recording_destination_preparation`, `allow_camera_settings` and `allow_seam_view`: the Agent offers that optional part;
// otherwise its operation is refused with UnsupportedOperation and its press (the settings have one) with UnknownPress, as an
// Agent without it answers. `optional_parts` is the same for the AF area, the recalibration and the capture of one camera (each off
// unless set); the three flags before it keep their places.
[[nodiscard]] inline WpdAgentV3RequestParse ParseWpdAgentV3Request(
    std::string_view json, const std::vector<std::string>& registered_aliases,
    bool allow_recording_destination_preparation = false, bool allow_camera_settings = false,
    bool allow_seam_view = false, WpdAgentV3OptionalParts optional_parts = {}) noexcept {
    try {
        return wpd_agent_v3_detail::ParseRequestChecked(json, registered_aliases, allow_recording_destination_preparation,
            allow_camera_settings, allow_seam_view, optional_parts);
    } catch (...) {
        return wpd_agent_v3_detail::RefuseRequest(WpdAgentV3Rejection::AgentFailure);
    }
}

// ---------------------------------------------------------------------------
// Payloads
// ---------------------------------------------------------------------------

struct WpdAgentV3PressStatus {
    WpdAgentV3Press press{WpdAgentV3Press::StartLive};
    bool allowed{false};
    // Non-empty exactly when allowed is false.
    std::string reason;
};

struct WpdAgentV3RecordingDestinationPreparationRow {
    std::string alias;
    std::string text;
};

struct WpdAgentV3RecordingDestinationPreparation {
    WpdAgentV3RecordingDestinationPreparationStatus status{WpdAgentV3RecordingDestinationPreparationStatus::Idle};
    bool allowed{false};
    std::string reason;
    std::vector<WpdAgentV3RecordingDestinationPreparationRow> rows;
};

[[nodiscard]] inline const char* CheckWpdAgentV3RecordingDestinationPreparation(
    const WpdAgentV3RecordingDestinationPreparation& preparation, const std::vector<std::string>& registered_aliases) {
    if (WpdAgentV3RecordingDestinationPreparationStatusName(preparation.status).empty()) {
        return "the preparation status is unknown";
    }
    if (!IsWpdAgentV3DisplayText(preparation.reason, true) || preparation.allowed != preparation.reason.empty() ||
        (preparation.allowed && preparation.status == WpdAgentV3RecordingDestinationPreparationStatus::Running)) {
        return "the preparation status, allowance and reason disagree";
    }
    if (registered_aliases.size() != 2U || registered_aliases[0] != "CAM-A" || registered_aliases[1] != "CAM-B" ||
        preparation.rows.size() != registered_aliases.size()) {
        return "the preparation must report the registered pair CAM-A and CAM-B";
    }
    for (std::size_t index = 0; index < preparation.rows.size(); ++index) {
        const auto& row = preparation.rows[index];
        if (row.alias != registered_aliases[index]) return "the preparation cameras are not in registration order";
        if (!IsWpdAgentV3DisplayText(row.text)) return "a preparation sentence is not allowed";
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The camera settings (optional, #416)
// ---------------------------------------------------------------------------
//
// What the Agent's settings screen shows, made by the shared parts of the development preview (D810SettingsWriteScreen,
// D810SettingsPanelLiveHold, D810SettingsControls and the lines around them) and carried here as they are: this header makes no
// sentence and decides nothing. The sentences name the cameras (CAM-A, CAM-B), so they follow the rules of a sentence that may
// name a camera alias (IsWpdAgentV3Text), 512 bytes at most each.

// One control's state: whether it stands on the screen and whether it may be pressed (it is pressable when both hold).
struct WpdAgentV3CameraSettingsControlState {
    bool shown{false};
    bool enabled{false};
    friend bool operator==(const WpdAgentV3CameraSettingsControlState&, const WpdAgentV3CameraSettingsControlState&) = default;
};

// A button of the settings screen, with the name the screen gives it now.
struct WpdAgentV3CameraSettingsButton {
    WpdAgentV3CameraSettingsControl control{WpdAgentV3CameraSettingsControl::OpenPanel};
    std::string label;
    WpdAgentV3CameraSettingsControlState state;
};

// One entry of the drop-down of a cell. An entry that cannot be picked stands for "読めません" or for the value the camera reads now
// when the application cannot set it again; a pick of it is refused.
struct WpdAgentV3CameraSettingsEntry {
    std::string label;
    bool pickable{false};
};

// One camera's cell of a row. A row that is only read has `value` (with the words the preview puts after it) and no list; a row
// that may be picked has the list, the entry the drop-down shows (none when no entry stands for what is shown) and the state of
// the drop-down, and an empty `value`.
struct WpdAgentV3CameraSettingsCell {
    std::string alias;
    std::string value;
    // Why the cell cannot be picked, or that a change is planned. May be empty.
    std::string note;
    std::vector<WpdAgentV3CameraSettingsEntry> entries;
    std::optional<std::uint32_t> selected;
    std::optional<WpdAgentV3CameraSettingsControlState> pick;
};

// "B を A に揃える" of a row that may be picked.
struct WpdAgentV3CameraSettingsSameAsA {
    std::string label;
    WpdAgentV3CameraSettingsControlState state;
};

struct WpdAgentV3CameraSettingsRow {
    WpdAgentV3CameraSettingsRowItem item{WpdAgentV3CameraSettingsRowItem::ExposureMode};
    std::string label;
    // One of kWpdAgentV3CameraSettingsDifferences.
    std::string difference;
    // One per registered camera, in the order of hello.
    std::vector<WpdAgentV3CameraSettingsCell> cameras;
    std::optional<WpdAgentV3CameraSettingsSameAsA> same_as_a;
};

// The panel, while it is open.
struct WpdAgentV3CameraSettingsPanel {
    // Changes when the panel's values are read again; a pick or a draft press names the panel it was made on.
    std::uint32_t serial{0};
    // The cameras were written after the values were read: they are old until "設定を読み直す".
    bool stale{false};
    std::string title;
    // The heads of the five columns.
    std::vector<std::string> headers;
    // The seven rows, in the order of kWpdAgentV3CameraSettingsRowItemNames.
    std::vector<WpdAgentV3CameraSettingsRow> rows;
    // The line under the panel.
    std::string summary;
};

// The confirmation before a write, or the last result.
struct WpdAgentV3CameraSettingsView {
    // Changes whenever the view is replaced; the confirm and the discard name the confirmation they were pressed on.
    std::uint32_t serial{0};
    std::string title;
    std::vector<std::string> lines;
    bool confirmation{false};
};

struct WpdAgentV3CameraSettings {
    WpdAgentV3CameraSettingsStep step{WpdAgentV3CameraSettingsStep::Idle};
    // A read or a write of the cameras runs (the screen's worker).
    bool busy{false};
    // The record of the settings write holds the capture (what the preview draws in amber).
    bool capture_held{false};
    // The line above the buttons: what the copy offers or why it cannot be pressed.
    std::string offer;
    // The line said after the last press or the last end of a read or a write. May be empty.
    std::string notice;
    // The stop sentence that follows the line of `notice` when the line is the one said as the panel opens with the capture held (the
    // sentence of the record that holds it, with the advice on a damaged record). A line of its own, so that no sentence is cut or
    // left out for the length of the other. Empty when the line said has no stop sentence (the usual case).
    std::string stop_notice;
    // The eight buttons, in the order of kWpdAgentV3CameraSettingsControlNames.
    std::vector<WpdAgentV3CameraSettingsButton> controls;
    std::optional<WpdAgentV3CameraSettingsPanel> panel;
    std::optional<WpdAgentV3CameraSettingsView> view;
};

[[nodiscard]] constexpr bool IsWpdAgentV3CameraSettingsBusyStep(WpdAgentV3CameraSettingsStep step) noexcept {
    return step == WpdAgentV3CameraSettingsStep::ReadingForPlan || step == WpdAgentV3CameraSettingsStep::Writing ||
           step == WpdAgentV3CameraSettingsStep::Rereading || step == WpdAgentV3CameraSettingsStep::ReadingForPanel ||
           step == WpdAgentV3CameraSettingsStep::ReadingForChosen;
}

// The rows that are only read (the exposure mode and the ISO auto control).
[[nodiscard]] constexpr bool IsWpdAgentV3CameraSettingsReadOnlyRow(WpdAgentV3CameraSettingsRowItem item) noexcept {
    return item == WpdAgentV3CameraSettingsRowItem::ExposureMode || item == WpdAgentV3CameraSettingsRowItem::IsoAuto;
}

// The rules of the answer to cameraSettings (the writer and the reader both hold the Agent to them).
[[nodiscard]] inline const char* CheckWpdAgentV3CameraSettings(
    const WpdAgentV3CameraSettings& settings, const std::vector<std::string>& registered_aliases) {
    const auto text = [](const std::string& value, bool allow_empty) { return IsWpdAgentV3Text(value, allow_empty); };
    if (WpdAgentV3CameraSettingsStepName(settings.step).empty()) return "the settings step is unknown";
    if (settings.busy != IsWpdAgentV3CameraSettingsBusyStep(settings.step)) {
        return "the settings screen is busy exactly while it reads or writes";
    }
    if (settings.step == WpdAgentV3CameraSettingsStep::Confirming && !(settings.view && settings.view->confirmation)) {
        return "a confirming settings screen shows its confirmation";
    }
    if (!text(settings.offer, false)) return "the settings offer is not allowed";
    if (!text(settings.notice, true)) return "the settings notice is not allowed";
    if (!text(settings.stop_notice, true)) return "the settings stop notice is not allowed";
    if (settings.controls.size() != kWpdAgentV3CameraSettingsControlNames.size()) {
        return "the settings controls are not the eight controls";
    }
    for (std::size_t index = 0; index < settings.controls.size(); ++index) {
        const auto& button = settings.controls[index];
        if (button.control != static_cast<WpdAgentV3CameraSettingsControl>(index)) {
            return "the settings controls are not in the agreed order";
        }
        if (!text(button.label, false)) return "a settings control label is not allowed";
    }
    if (registered_aliases.empty()) return "the settings need the registered cameras";
    if (settings.panel.has_value()) {
        const auto& panel = *settings.panel;
        if (panel.serial < 1U || panel.serial > kWpdAgentV3MaxCounter) return "the panel serial is out of range";
        if (!text(panel.title, false) || !text(panel.summary, false)) return "a panel sentence is not allowed";
        if (panel.headers.size() != 5U) return "the panel does not have five column heads";
        for (const auto& header : panel.headers) {
            if (!text(header, false)) return "a panel column head is not allowed";
        }
        if (panel.rows.size() != kWpdAgentV3CameraSettingsRowItemNames.size()) return "the panel does not have its seven rows";
        for (std::size_t index = 0; index < panel.rows.size(); ++index) {
            const auto& row = panel.rows[index];
            if (row.item != static_cast<WpdAgentV3CameraSettingsRowItem>(index)) return "the panel rows are not in the agreed order";
            if (!text(row.label, false)) return "a panel row label is not allowed";
            if (std::find(kWpdAgentV3CameraSettingsDifferences.begin(), kWpdAgentV3CameraSettingsDifferences.end(),
                    row.difference) == kWpdAgentV3CameraSettingsDifferences.end()) {
                return "a panel difference is not one of the agreed marks";
            }
            const bool read_only = IsWpdAgentV3CameraSettingsReadOnlyRow(row.item);
            if (read_only == row.same_as_a.has_value()) return "only a row that may be picked has the same-as-A control";
            if (row.same_as_a && !text(row.same_as_a->label, false)) return "the same-as-A label is not allowed";
            if (row.cameras.size() != registered_aliases.size()) return "a panel row does not have one cell per registered camera";
            for (std::size_t camera = 0; camera < row.cameras.size(); ++camera) {
                const auto& cell = row.cameras[camera];
                if (cell.alias != registered_aliases[camera]) return "the panel cells are not in registration order";
                if (!text(cell.note, true)) return "a panel cell note is not allowed";
                if (read_only) {
                    if (!text(cell.value, false) || !cell.entries.empty() || cell.selected.has_value() || cell.pick.has_value()) {
                        return "a row that is only read has a value and no drop-down";
                    }
                    continue;
                }
                if (!cell.value.empty() || !cell.pick.has_value()) return "a row that may be picked has a drop-down and no value";
                if (cell.entries.empty() || cell.entries.size() > kWpdAgentV3CameraSettingsMaxEntries) {
                    return "a drop-down has no entry or more entries than a camera lists";
                }
                for (const auto& entry : cell.entries) {
                    if (!text(entry.label, false)) return "a drop-down entry is not allowed";
                }
                if (cell.selected && *cell.selected >= cell.entries.size()) return "the shown entry is outside the drop-down";
            }
        }
    }
    if (settings.view.has_value()) {
        const auto& view = *settings.view;
        if (view.serial < 1U || view.serial > kWpdAgentV3MaxCounter) return "the view serial is out of range";
        if (!text(view.title, false)) return "the view title is not allowed";
        if (view.lines.size() > kWpdAgentV3CameraSettingsMaxViewLines) return "the view has more lines than the limit";
        for (const auto& line : view.lines) {
            if (!text(line, true)) return "a view line is not allowed";
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The seam view (optional, #351, #418)
// ---------------------------------------------------------------------------
//
// What the operator app's seam window shows of the last saved composite: its size, where its seam is, the three native-size crops
// around the seam, and every sentence. The numbers and sentences are made once by the shared SeamView (seam_view.hpp) and carried
// here as they are, field for field; this header makes no sentence and cuts no crop. The one sentence it holds is the unconfirmed sentence
// that CheckWpdAgentV3SeamView asks for as the first line of `summary` (ADR-0050 (b)); it is the function of the live composite band and of
// the capture result, not a copy. The window itself is the client's. The picture
// is not carried: the client opens the saved JPEG by `runId`, as it does for a capture result, and checks it against `jpegSha256`,
// `width` and `height`.

// A crop: the rectangle of the saved picture it is cut from and where the seam column is inside it.
struct WpdAgentV3SeamViewCrop {
    WpdAgentV3SeamCropSlot slot{WpdAgentV3SeamCropSlot::Top};
    std::uint32_t left{0};
    std::uint32_t top{0};
    std::uint32_t width{0};
    std::uint32_t height{0};
    // The seam column inside the crop (0 to width - 1).
    std::uint32_t seam_index{0};
    std::string label;
};

// The point that the "go to the seam" command centres the view on, in pixels of the saved picture. A decimal that is kept as it is
// written (a half pixel is usual), in the form of every measure of v3.
struct WpdAgentV3SeamViewPoint {
    WpdAgentV3Measure x;
    WpdAgentV3Measure y;
};

struct WpdAgentV3SeamViewSeam {
    // False for a composite whose seam is not one column (a linear feather) or whose crops cannot be cut. The picture can still be
    // looked at and moved, but there is no seam line, no "go to the seam" and no crops.
    bool available{false};
    // The sentence that says why not: not empty exactly when `available` is false.
    std::string reason;
    // The next three are read only when `available` is true.
    std::uint32_t column{0};
    WpdAgentV3SeamViewPoint point;
    // Three crops, top, middle and bottom, in this order.
    std::vector<WpdAgentV3SeamViewCrop> crops;
};

// The cell of a crop and the gap between cells, in pixels of the saved picture.
struct WpdAgentV3SeamViewCell {
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::uint32_t gap{0};
};

// The words of the buttons.
struct WpdAgentV3SeamViewLabels {
    std::string open;
    std::string fit;
    std::string actual;
    std::string twice;
    std::string to_seam;
    std::string seam_show;
    std::string seam_hide;
    std::string crops;
    std::string crops_back;
};

// The words of the notices under the picture.
struct WpdAgentV3SeamViewNotices {
    std::string initial;
    std::string seam_shown;
    std::string seam_hidden;
    std::string crops_shown;
    std::string crops_back;
    std::string crops_unavailable;
};

struct WpdAgentV3SeamView {
    // False while there is no saved composite to look at. Then nothing else is carried and nothing else is read.
    bool present{false};
    // The capture result's run id and the SHA-256 of the saved JPEG: they say which picture this is, so that the client can show the
    // window only for the result it is showing. Structure fields, never shown (the rules of the capture result's own).
    std::string run_id;
    std::string jpeg_sha256;
    // The saved JPEG's size.
    std::uint32_t width{0};
    std::uint32_t height{0};
    WpdAgentV3SeamViewSeam seam;
    WpdAgentV3SeamViewCell cell;
    // The title (it carries no pair number), the two help lines, the lines above the picture and the numbers panel (an empty line is
    // an empty string). At most kWpdAgentV3MaxRows lines in each list. The first line of `summary` is always the unconfirmed sentence
    // (capture_stage_text::AgentUnconfirmedRowText), the one the live composite band and the capture result say: a window that shows a
    // composite drawn from the conditions of the calibration says that it is unconfirmed (ADR-0050 (b)).
    std::string title;
    std::vector<std::string> help;
    std::vector<std::string> summary;
    std::vector<std::string> lines;
    WpdAgentV3SeamViewLabels labels;
    WpdAgentV3SeamViewNotices notices;
};

// The rules of the answer to seamView (the writer and the reader both hold the Agent to them). A picture that is not present has
// nothing else to check.
[[nodiscard]] inline const char* CheckWpdAgentV3SeamView(const WpdAgentV3SeamView& view) {
    if (!view.present) return nullptr;
    const auto text = [](const std::string& value, bool allow_empty) { return IsWpdAgentV3DisplayText(value, allow_empty); };
    constexpr auto limit = kWpdAgentV3SeamViewMaxDimension;
    if (!IsWpdAgentV3RunId(view.run_id)) return "the seam view run id does not have the form run-<digits>-<digits>";
    if (!IsWpdAgentV3Sha256(view.jpeg_sha256)) return "the seam view digest is not 64 hex characters";
    if (view.width < 1U || view.width > limit || view.height < 1U || view.height > limit) {
        return "the seam view picture size is out of range";
    }
    if (view.cell.width < 1U || view.cell.width > limit || view.cell.height < 1U || view.cell.height > limit ||
        view.cell.gap > limit) {
        return "the seam view cell is out of range";
    }
    const auto& seam = view.seam;
    if (seam.available) {
        if (!seam.reason.empty()) return "an available seam has no reason";
        if (seam.column >= view.width) return "the seam column is outside the picture";
        if (!IsWpdAgentV3MeasureLexeme(seam.point.x.lexeme) || !IsWpdAgentV3MeasureLexeme(seam.point.y.lexeme)) {
            return "the seam point is not a measure";
        }
        if (seam.crops.size() != kWpdAgentV3SeamViewCropCount) return "the seam view does not have its three crops";
        for (std::size_t index = 0; index < seam.crops.size(); ++index) {
            const auto& crop = seam.crops[index];
            if (crop.slot != static_cast<WpdAgentV3SeamCropSlot>(index)) return "the seam crops are not in the agreed order";
            if (crop.width < 1U || crop.height < 1U ||
                static_cast<std::uint64_t>(crop.left) + crop.width > view.width ||
                static_cast<std::uint64_t>(crop.top) + crop.height > view.height) {
                return "a seam crop is outside the picture";
            }
            if (crop.seam_index >= crop.width) return "the seam column of a crop is outside the crop";
            if (!text(crop.label, false)) return "a seam crop label is not allowed";
        }
    } else {
        if (!text(seam.reason, false)) return "an unavailable seam says why in a sentence that is allowed";
        if (seam.column != 0U || !seam.crops.empty() || !seam.point.x.lexeme.empty() || !seam.point.y.lexeme.empty()) {
            return "an unavailable seam has no column, point or crop";
        }
    }
    if (!text(view.title, false)) return "the seam view title is not allowed";
    for (const auto* list : {&view.help, &view.summary}) {
        if (list->size() > kWpdAgentV3MaxRows) return "a seam view list is longer than the limit";
        for (const auto& line : *list) {
            if (!text(line, false)) return "a seam view sentence is not allowed";
        }
    }
    if (view.summary.empty() || view.summary.front() != capture_stage_text::AgentUnconfirmedRowText()) {
        return "the first line of the seam view summary is not the unconfirmed sentence";
    }
    if (view.lines.size() > kWpdAgentV3MaxRows) return "the seam view numbers are longer than the limit";
    for (const auto& line : view.lines) {
        if (!text(line, true)) return "a seam view numbers line is not allowed";
    }
    const auto& labels = view.labels;
    for (const auto* word : {&labels.open, &labels.fit, &labels.actual, &labels.twice, &labels.to_seam, &labels.seam_show,
                             &labels.seam_hide, &labels.crops, &labels.crops_back}) {
        if (!text(*word, false)) return "a seam view button word is not allowed";
    }
    const auto& notices = view.notices;
    for (const auto* word : {&notices.initial, &notices.seam_shown, &notices.seam_hidden, &notices.crops_shown, &notices.crops_back,
                             &notices.crops_unavailable}) {
        if (!text(*word, false)) return "a seam view notice is not allowed";
    }
    return nullptr;
}

// A row of a list of rows: a kind (1 to 32 ASCII letters) and a sentence.
using WpdAgentV3Row = WpdAgentV2CompositeRow;

// The words of a small window that asks before a button takes effect.
struct WpdAgentV3Confirm {
    std::string text;
    std::string accept;
    std::string cancel;
};

struct WpdAgentV3PhotoTilt {
    WpdAgentV3PhotoTiltState state{WpdAgentV3PhotoTiltState::None};
    WpdAgentV3PhotoTiltFigure figure{WpdAgentV3PhotoTiltFigure::None};
    // Set when the body said it is near horizontal after the photo was taken;
    // it stays until the next measurement.
    bool old{false};
    // Up to two lines; none while the state is None.
    std::vector<std::string> text;
};

struct WpdAgentV3LevelEntry {
    std::string alias;
    std::string position;
    WpdAgentV2LevelMark mark{WpdAgentV2LevelMark::None};
    std::string text;
    WpdAgentV3PhotoTilt photo_tilt;
};

struct WpdAgentV3Placement {
    WpdAgentV3PlacementSource source{WpdAgentV3PlacementSource::None};
    // 0 while the source is None.
    std::uint32_t serial{0};
};

// Whether a CapturePair is allowed: the same as the CapturePair row of the
// press table, with the code of the refusal.
struct WpdAgentV3CaptureAllowed {
    bool allowed{false};
    // Empty exactly when allowed.
    std::optional<WpdAgentV3PressCode> code;
    std::string reason;
};

struct WpdAgentV3Warning {
    WpdAgentV3WarningCode code{WpdAgentV3WarningCode::SeamDisplacement};
    std::string text;
};

struct WpdAgentV3Gate {
    // Empty when the gate could not measure the maximum.
    std::optional<WpdAgentV3Measure> max_px;
    WpdAgentV3Measure line_px;
};

struct WpdAgentV3Tolerance {
    WpdAgentV3Measure px;
    std::string source;
};

// The source of the record of the check: codes and numbers only.
struct WpdAgentV3Record {
    WpdAgentV3RecordDecision decision{WpdAgentV3RecordDecision::None};
    // Both there exactly when a composite was made.
    std::optional<WpdAgentV3Gate> gate;
    std::optional<WpdAgentV3Tolerance> tolerance;
    // A code, or empty.
    std::string last_resort;
    WpdAgentV3PhotoCorrection photo_correction{WpdAgentV3PhotoCorrection::NotGiven};
    bool past_deadline{false};
    bool over_line{false};
};

struct WpdAgentV3Image {
    WpdAgentV3ImageRole role{WpdAgentV3ImageRole::Original};
    // Empty for the composite.
    std::optional<std::string> camera_alias;
    std::string sha256;
    std::uint32_t bytes{0};
};

struct WpdAgentV3Result {
    std::string run_id;
    WpdAgentV3ResultKind kind{WpdAgentV3ResultKind::None};
    WpdAgentV3CameraSide camera_side{WpdAgentV3CameraSide::NotSent};
    std::vector<WpdAgentV3Row> rows;
    std::vector<WpdAgentV3Choice> choices;
    std::vector<WpdAgentV3Warning> warnings;
    WpdAgentV3Record record;
    std::vector<WpdAgentV3Image> images;
    // There exactly when the kind is Composite.
    std::optional<std::uint32_t> seam_column;
    // The camera of a capture of one camera (optional, #351): there only for that result, as the last field of the result on the
    // wire; a result of a pair has no such field and is written and read as it always was. The result then has no composite and
    // holds at most the original of that camera (CheckOneCameraResult).
    std::optional<std::string> one_camera;
    // The version of a composite made again from the saved photos (optional, #445): 2 to kWpdAgentV3MaxResultRevision, as the last field
    // of the result on the wire. There only for a composite that is not the capture's own (version 1), and never together with
    // `one_camera`; every other result has no such field and is written and read as it always was.
    std::optional<std::uint32_t> revision;
};

// The largest version number of a result (#445): 999, the four digits of the folder of a version (review-r0002 to review-r0999).
inline constexpr std::uint32_t kWpdAgentV3MaxResultRevision = 999;

struct WpdAgentV3Capture {
    WpdAgentV3CaptureStatus status{WpdAgentV3CaptureStatus::None};
    std::vector<WpdAgentV3Row> rows;
    WpdAgentV3CaptureAllowed allowed;
    // There exactly when the status is Ended.
    std::optional<WpdAgentV3Result> result;
};

struct WpdAgentV3Hold {
    // Empty for a hold of every camera.
    std::optional<std::string> alias;
    WpdAgentV3HoldKind kind{WpdAgentV3HoldKind::PowerCycle};
    // Empty for a hold of every camera.
    std::optional<WpdAgentV3HoldCause> cause;
    std::uint32_t hold_serial{0};
    std::vector<WpdAgentV3Row> rows;
    std::vector<WpdAgentV3Row> result_rows;
    std::string action;
    WpdAgentV3Confirm confirm;
};

struct WpdAgentV3Settings {
    WpdAgentV3SettingsStatus status{WpdAgentV3SettingsStatus::Unread};
    // 0 exactly while the status is Unread.
    std::uint32_t settings_serial{0};
    std::vector<WpdAgentV3Row> rows;
    std::string action;
    WpdAgentV3Confirm confirm;
};

struct WpdAgentV3FocusRow {
    std::string alias;
    WpdAgentV3PressStatus auto_focus, focus_near, focus_far;
    WpdAgentV3FocusStatus status{WpdAgentV3FocusStatus::Idle};
    std::string text;
};

struct WpdAgentV3StatePayload {
    std::vector<WpdAgentV3FocusRow> focus;
    std::vector<WpdAgentCameraStatus> cameras;
    std::vector<WpdAgentV3PressStatus> presses;
    WpdAgentV2Composite composite;
    WpdAgentV3Placement placement;
    std::vector<WpdAgentV3LevelEntry> level;
    std::vector<WpdAgentV2StepCamera> step_cameras;
    WpdAgentV3Capture capture;
    std::vector<WpdAgentV3Hold> holds;
    bool holds_readable{true};
    WpdAgentV3Settings settings;
};

// One sentence for each code of PressNotAllowed, in the order of the codes.
struct WpdAgentV3PressRefusalText {
    WpdAgentV3PressCode code{WpdAgentV3PressCode::LiveNotRunning};
    std::string text;
};

// `hello` holds only what does not change while the Agent runs.
struct WpdAgentV3HelloPayload {
    std::uint32_t stage{kWpdAgentV3Stage};
    std::vector<std::string> cameras;
    std::vector<std::string> movable_cameras;
    std::vector<WpdAgentV2StepSizeText> sizes;
    std::vector<WpdAgentV3PressRefusalText> press_refusals;
};

// The payload of an accepted press: the request's payload, unchanged. The fields
// of other presses are meaningless.
struct WpdAgentV3PressPayload {
    WpdAgentV3Press press{WpdAgentV3Press::StartLive};
    std::string press_id;
    std::string camera_alias;
    WpdAgentV2Direction direction{WpdAgentV2Direction::Left};
    WpdAgentV2StepSize size{WpdAgentV2StepSize::Fine};
    std::uint32_t seen_serial{0};
    std::uint32_t seen_hold_serial{0};
    std::uint32_t seen_settings_serial{0};
    WpdAgentV3CameraSettingsAction settings_action{WpdAgentV3CameraSettingsAction::OpenPanel};
    WpdAgentV3CameraSettingsItem settings_item{WpdAgentV3CameraSettingsItem::Iso};
    std::uint32_t settings_entry{0};
    std::uint32_t seen_panel_serial{0};
    std::uint32_t seen_view_serial{0};
    WpdAgentV3RecalibrationAction recalibration_action{WpdAgentV3RecalibrationAction::Open};
    std::uint32_t seen_flow_serial{0};
    std::uint32_t seen_outcome_id{0};
    std::uint32_t af_seen_frame{0};
    std::uint32_t af_frame_width{0};
    std::uint32_t af_frame_height{0};
    std::uint32_t af_x{0};
    std::uint32_t af_y{0};
    // MoveAfAreaJoined only (#442): the serial of the composite picture that was clicked; the other fields of the press are the `af_`
    // fields above.
    std::uint64_t af_joined_seen_serial{0};
    // AdjustResult only (#445): the action, the run of the result on the screen and the adjustSerial of the resultAdjust answer on the
    // screen. A step also has `direction` and `size` (the fields of StepPosition).
    WpdAgentV3ResultAdjustAction adjust_action{WpdAgentV3ResultAdjustAction::Step};
    std::string adjust_run_id;
    std::uint32_t seen_adjust_serial{0};
    // DismissResult only (#449): the run of the result that was put away. The acceptance repeats it.
    std::string dismiss_run_id;
    // SwapSides, TurnCamera and TurnBoth only (#463): the rigLayoutSerial the operator saw, and the direction of the turn (the body of a
    // TurnCamera is `camera_alias`). The acceptance repeats them.
    std::uint32_t seen_rig_layout_serial{0};
    WpdAgentV3TurnDirection turn_direction{WpdAgentV3TurnDirection::Clockwise};
};

[[nodiscard]] inline WpdAgentV3PressPayload WpdAgentV3PressPayloadOf(const WpdAgentV3Request& request) {
    WpdAgentV3PressPayload press;
    press.press = request.press;
    press.press_id = request.press_id;
    press.camera_alias = request.camera_alias;
    press.direction = request.direction;
    press.size = request.size;
    press.seen_serial = request.seen_serial;
    press.seen_hold_serial = request.seen_hold_serial;
    press.seen_settings_serial = request.seen_settings_serial;
    press.settings_action = request.settings_action;
    press.settings_item = request.settings_item;
    press.settings_entry = request.settings_entry;
    press.seen_panel_serial = request.seen_panel_serial;
    press.seen_view_serial = request.seen_view_serial;
    press.recalibration_action = request.recalibration_action;
    press.seen_flow_serial = request.seen_flow_serial;
    press.seen_outcome_id = request.seen_outcome_id;
    press.af_seen_frame = request.af_seen_frame;
    press.af_frame_width = request.af_frame_width;
    press.af_frame_height = request.af_frame_height;
    press.af_x = request.af_x;
    press.af_y = request.af_y;
    press.af_joined_seen_serial = request.af_joined_seen_serial;
    press.adjust_action = request.adjust_action;
    press.adjust_run_id = request.adjust_run_id;
    press.seen_adjust_serial = request.seen_adjust_serial;
    press.dismiss_run_id = request.dismiss_run_id;
    press.seen_rig_layout_serial = request.seen_rig_layout_serial;
    press.turn_direction = request.turn_direction;
    return press;
}

// A refusal as it is read. `code` is there exactly for PressNotAllowed.
struct WpdAgentV3RefusalPayload {
    std::string detail;
    std::optional<WpdAgentV3PressCode> code;
};

// The hello of an Agent, made from what is fixed while the Agent runs: the
// registered aliases (the first is the reference camera), the sentences for the
// sizes of a step and the sentence of each refusal code.
[[nodiscard]] inline WpdAgentV3HelloPayload MakeWpdAgentV3Hello(
    const std::vector<std::string>& registered_aliases, const std::vector<WpdAgentV2StepSizeText>& sizes,
    const std::vector<WpdAgentV3PressRefusalText>& press_refusals) {
    WpdAgentV3HelloPayload hello;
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

[[nodiscard]] inline const char* CheckWpdAgentV3Hello(const WpdAgentV3HelloPayload& hello) {
    if (hello.stage != kWpdAgentV3Stage) return "the stage is not the supported stage";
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
        if (!IsWpdAgentV3DisplayText(hello.sizes[index].text)) return "an amount text is not allowed";
    }
    // Check 2: one sentence for every code, in the order of the codes.
    if (hello.press_refusals.size() != kWpdAgentV3PressCodeNames.size()) {
        return "the refusal table does not hold every code once in the order of the codes";
    }
    for (std::size_t index = 0; index < hello.press_refusals.size(); ++index) {
        if (hello.press_refusals[index].code != static_cast<WpdAgentV3PressCode>(index)) {
            return "the refusal table does not hold every code once in the order of the codes";
        }
        if (!IsWpdAgentV3DisplayText(hello.press_refusals[index].text)) return "a refusal sentence is not allowed";
    }
    return nullptr;
}

namespace wpd_agent_v3_detail {

[[nodiscard]] inline const char* CheckRows(const std::vector<WpdAgentV3Row>& rows, bool display) {
    if (rows.size() > kWpdAgentV3MaxRows) return "a list of rows is longer than the limit";
    for (const auto& row : rows) {
        if (!IsWpdAgentV2RowKind(row.kind)) return "a row kind has the wrong shape";
        if (display ? !IsWpdAgentV3DisplayText(row.text) : !IsWpdAgentV3Text(row.text)) {
            return "a row text is not allowed";
        }
    }
    return nullptr;
}

[[nodiscard]] inline bool ConfirmAllowed(const WpdAgentV3Confirm& confirm, bool display) {
    const auto allowed = [display](std::string_view text) {
        return display ? IsWpdAgentV3DisplayText(text) : IsWpdAgentV3Text(text);
    };
    return allowed(confirm.text) && allowed(confirm.accept) && allowed(confirm.cancel);
}

[[nodiscard]] inline const WpdAgentV3PressStatus* PressRow(const WpdAgentV3StatePayload& state, WpdAgentV3Press press) {
    for (const auto& row : state.presses) {
        if (row.press == press) return &row;
    }
    return nullptr;
}

[[nodiscard]] inline bool HasWarning(const WpdAgentV3Result& result, WpdAgentV3WarningCode code) {
    return std::any_of(result.warnings.begin(), result.warnings.end(),
                       [code](const WpdAgentV3Warning& warning) { return warning.code == code; });
}

[[nodiscard]] inline bool HasChoice(const WpdAgentV3Result& result, WpdAgentV3Choice choice) {
    return std::find(result.choices.begin(), result.choices.end(), choice) != result.choices.end();
}

// The rules of the result of a capture of one camera (it names its camera in `oneCamera`). Such a result is never a composite and
// is never offered for output or calibration: it has the choice to retake and nothing else, no composite image, no gate, tolerance,
// seam column or warning, and no decision on a composite. It is originalsOnly with the one original of its camera, or none with no
// image. The rules that every result keeps (the run id, the rows, the sentences, the deadline) are those of CheckResult.
[[nodiscard]] inline const char* CheckOneCameraResult(
    const WpdAgentV3Result& result, const std::vector<WpdAgentCameraStatus>& cameras) {
    if (!result.one_camera.has_value()) return nullptr;
    const std::string& camera = *result.one_camera;
    if (!IsWpdAgentCameraAlias(camera)) return "the camera of a one-camera result has the wrong shape";
    const bool listed = std::any_of(cameras.begin(), cameras.end(), [&camera](const WpdAgentCameraStatus& status) {
        return status.alias == camera;
    });
    if (!listed) return "the camera of a one-camera result is not listed";
    if (result.kind == WpdAgentV3ResultKind::Composite) return "a one-camera result is a composite";
    if (result.choices.size() != 1U || result.choices.front() != WpdAgentV3Choice::Retake) {
        return "a one-camera result offers the retake choice and no other";
    }
    if (!result.warnings.empty()) return "a one-camera result has a warning";
    if (result.seam_column.has_value() || result.record.gate.has_value() || result.record.tolerance.has_value()) {
        return "a one-camera result has a gate, a tolerance or a seam column";
    }
    if (result.record.decision != WpdAgentV3RecordDecision::None ||
        result.record.photo_correction != WpdAgentV3PhotoCorrection::NotGiven || result.record.over_line) {
        return "a one-camera result has the decision or the photo correction of a composite";
    }
    const bool saved = result.kind == WpdAgentV3ResultKind::OriginalsOnly;
    if (result.images.size() != (saved ? 1U : 0U)) {
        return "a one-camera result has its one original exactly when it is originalsOnly";
    }
    if (saved && (result.images.front().role != WpdAgentV3ImageRole::Original ||
                  !result.images.front().camera_alias.has_value() || *result.images.front().camera_alias != camera)) {
        return "the original of a one-camera result is not the original of its camera";
    }
    return nullptr;
}

// Checks 6, 7, 8 and 14 (the shapes) for the result of an ended capture.
[[nodiscard]] inline const char* CheckResult(
    const WpdAgentV3Result& result, const std::vector<WpdAgentCameraStatus>& cameras) {
    if (!IsWpdAgentV3RunId(result.run_id)) return "the run id does not have the form run-<digits>-<digits>";
    if (const char* reason = CheckRows(result.rows, true)) return reason;
    if (const char* reason = CheckOneCameraResult(result, cameras)) return reason;
    // The version of a composite made again from the saved photos (#445): 2 to 999, for a composite only, never with `oneCamera`.
    if (result.revision.has_value()) {
        if (*result.revision < 2U || *result.revision > kWpdAgentV3MaxResultRevision) {
            return "the version of a result is out of range";
        }
        if (result.kind != WpdAgentV3ResultKind::Composite) return "a version is there only for a composite";
        if (result.one_camera.has_value()) return "a one-camera result has a version";
    }

    // Check 6: the choices and the warnings.
    const bool composite = result.kind == WpdAgentV3ResultKind::Composite;
    {
        std::unordered_set<int> seen;
        for (const WpdAgentV3Choice choice : result.choices) {
            if (!seen.insert(static_cast<int>(choice)).second) return "a choice is listed twice";
        }
    }
    if (composite != HasChoice(result, WpdAgentV3Choice::Output)) {
        return "the output choice is there exactly when the kind is composite";
    }
    if (!HasChoice(result, WpdAgentV3Choice::Retake)) return "the retake choice is not there";
    if (HasChoice(result, WpdAgentV3Choice::Calibrate) && result.kind != WpdAgentV3ResultKind::OriginalsOnly) {
        return "the calibrate choice is there although the kind is not originalsOnly";
    }
    if (!result.warnings.empty() && !composite) return "a result without a composite has a warning";
    if (result.warnings.size() > kWpdAgentV3MaxWarnings) return "there are more warnings than the limit";
    {
        std::unordered_set<int> seen;
        for (const auto& warning : result.warnings) {
            if (!seen.insert(static_cast<int>(warning.code)).second) return "a warning code is given twice";
            if (!IsWpdAgentV3DisplayText(warning.text)) return "a warning text is not allowed";
        }
    }

    // Check 7: the images.
    if (result.images.size() > kWpdAgentV3MaxImages) return "there are more images than the limit";
    std::size_t composites = 0;
    std::unordered_set<std::string> originals;
    for (const auto& image : result.images) {
        if (!IsWpdAgentV3Sha256(image.sha256)) return "an image digest is not 64 hex characters";
        if (image.bytes < 1U || image.bytes > kWpdAgentV3MaxCounter) return "an image size is out of range";
        if (image.role == WpdAgentV3ImageRole::Composite) {
            ++composites;
            if (image.camera_alias.has_value()) return "the composite image names a camera";
            continue;
        }
        if (!image.camera_alias.has_value()) return "an original image does not name its camera";
        const bool listed = std::any_of(cameras.begin(), cameras.end(), [&image](const WpdAgentCameraStatus& camera) {
            return camera.alias == *image.camera_alias;
        });
        if (!listed) return "an original image names a camera that is not listed";
        if (!originals.insert(*image.camera_alias).second) return "two original images name the same camera";
    }
    if (composites != (composite ? 1U : 0U)) return "the composite image is there once exactly when the kind is composite";

    // Check 8: the record.
    const WpdAgentV3Record& record = result.record;
    if ((result.camera_side == WpdAgentV3CameraSide::Deadline) != record.past_deadline) {
        return "the deadline side and the past deadline mark disagree";
    }
    if (!IsWpdAgentV3LastResort(record.last_resort)) return "the last resort is not a code";
    if (!composite) {
        if (record.gate.has_value() || record.tolerance.has_value() || result.seam_column.has_value()) {
            return "a result without a composite has a gate, a tolerance or a seam column";
        }
        return nullptr;
    }
    if (!record.gate.has_value() || !record.tolerance.has_value() || !result.seam_column.has_value()) {
        return "a composite result has no gate, tolerance or seam column";
    }
    if (*result.seam_column > kWpdAgentV3MaxCounter) return "the seam column is out of range";
    const WpdAgentV3Gate& gate = *record.gate;
    const WpdAgentV3Tolerance& tolerance = *record.tolerance;
    if (!IsWpdAgentV3MeasureLexeme(gate.line_px.lexeme) || !IsWpdAgentV3MeasureLexeme(tolerance.px.lexeme) ||
        (gate.max_px.has_value() && !IsWpdAgentV3MeasureLexeme(gate.max_px->lexeme))) {
        return "a measure is not a number of the allowed form";
    }
    if (!IsWpdAgentV3ToleranceSource(tolerance.source)) return "the tolerance source has the wrong shape";
    const bool unmeasured_warning = HasWarning(result, WpdAgentV3WarningCode::SeamUnmeasurable) ||
                                    HasWarning(result, WpdAgentV3WarningCode::GateNotRun);
    const bool displacement = HasWarning(result, WpdAgentV3WarningCode::SeamDisplacement);
    if (!gate.max_px.has_value() != unmeasured_warning) {
        return "the gate maximum is null exactly when a warning says it could not be measured";
    }
    if (!gate.max_px.has_value()) {
        if (record.over_line || displacement) return "an unmeasured gate is over the line or has a displacement warning";
        return nullptr;
    }
    if (record.over_line != (CompareWpdAgentV3Measures(gate.max_px->lexeme, gate.line_px.lexeme) > 0)) {
        return "the over line mark is not the maximum over the line of the gate";
    }
    if (displacement != (CompareWpdAgentV3Measures(gate.max_px->lexeme, tolerance.px.lexeme) > 0)) {
        return "the displacement warning is not the maximum over the tolerance";
    }
    return nullptr;
}

} // namespace wpd_agent_v3_detail

// The rules of a state payload: those of v2 read for the v3 fields, and the
// checks 3 to 14 of the client in the document. Returns nullptr when it is
// consistent, otherwise a fixed sentence naming the rule. `registered_aliases`,
// when given, is the list `hello` returned: the cameras and the level entries
// must be exactly that list in that order.
//
// The life of the live after a capture is not checked here (the document keeps
// it out of the checks of the client): an ended result stays until the next
// capture, whether the live runs or not.
[[nodiscard]] inline const char* CheckWpdAgentV3State(
    const WpdAgentV3StatePayload& state, const std::vector<std::string>* registered_aliases) {
    using namespace wpd_agent_v3_detail;

    // The cameras (v2).
    if (state.cameras.empty() || state.cameras.size() > kWpdAgentMaxCameras) {
        return "the camera list size is outside the allowed range";
    }
    std::unordered_set<std::string> seen;
    for (const auto& camera : state.cameras) {
        if (!IsWpdAgentCameraAlias(camera.alias)) return "a camera alias has the wrong shape";
        if (!seen.insert(camera.alias).second) return "a camera alias is listed twice";
        if (camera.frame_count > kWpdAgentV3MaxCounter) return "a frame count is out of range";
        if (camera.frame_age_ms.has_value() != (camera.frame_count > 0)) {
            return "the frame age and the frame count disagree";
        }
        if (camera.frame_age_ms.has_value() && *camera.frame_age_ms > kWpdAgentV3MaxCounter) {
            return "a frame age is out of range";
        }
        const bool failed = camera.state == WpdAgentCameraState::Failed;
        if (failed != !camera.failure_text.empty()) return "the failure text and the camera state disagree";
        if (!IsWpdAgentV3Text(camera.failure_text, true)) return "a failure text is not allowed";
    }
    if (registered_aliases != nullptr) {
        if (state.cameras.size() != registered_aliases->size()) return "the cameras differ from the registered aliases";
        for (std::size_t index = 0; index < state.cameras.size(); ++index) {
            if (state.cameras[index].alias != (*registered_aliases)[index]) {
                return "the cameras differ from the registered aliases";
            }
        }
    }
    const bool live = std::all_of(state.cameras.begin(), state.cameras.end(), [](const WpdAgentCameraStatus& camera) {
        return camera.state == WpdAgentCameraState::Live;
    });

    // The press table follows the order of hello.
    if (state.presses.size() != kWpdAgentV3Presses.size()) return "the press table is not the fixed table";
    for (std::size_t index = 0; index < state.presses.size(); ++index) {
        const auto& press = state.presses[index];
        if (press.press != kWpdAgentV3Presses[index]) return "the press table is not the fixed table";
        if (press.allowed != press.reason.empty()) return "the reason and the allowed flag disagree";
        if (!IsWpdAgentV3DisplayText(press.reason, true)) return "a reason is not allowed";
    }

    if (state.focus.size() != state.cameras.size()) return "one focus row per camera is required";
    for (std::size_t index = 0; index < state.focus.size(); ++index) {
        const auto& row = state.focus[index];
        if (row.alias != state.cameras[index].alias || WpdAgentV3FocusStatusName(row.status).empty() ||
            !IsWpdAgentV3DisplayText(row.text, true)) return "invalid focus row";
        if (row.auto_focus.press != WpdAgentV3Press::AutoFocus || row.focus_near.press != WpdAgentV3Press::FocusNear ||
            row.focus_far.press != WpdAgentV3Press::FocusFar) return "invalid focus action";
        for (const auto* action : {&row.auto_focus, &row.focus_near, &row.focus_far}) {
            if (action->allowed != action->reason.empty() || !IsWpdAgentV3DisplayText(action->reason, true))
                return "invalid focus permission";
            if (action->allowed && (state.cameras[index].state != WpdAgentCameraState::Live ||
                IsWpdAgentV3CaptureRunning(state.capture.status) || row.status == WpdAgentV3FocusStatus::Running ||
                row.status == WpdAgentV3FocusStatus::Uncertain)) return "focus is not available";
        }
    }
    if (PressRow(state, WpdAgentV3Press::AutoFocus)->allowed != std::ranges::any_of(state.focus, [](const auto& row) { return row.auto_focus.allowed; }) ||
        PressRow(state, WpdAgentV3Press::FocusNear)->allowed != std::ranges::any_of(state.focus, [](const auto& row) { return row.focus_near.allowed; }) ||
        PressRow(state, WpdAgentV3Press::FocusFar)->allowed != std::ranges::any_of(state.focus, [](const auto& row) { return row.focus_far.allowed; }))
        return "focus permissions disagree with the press table";
    // The composite display (v2).
    const WpdAgentV2Composite& composite = state.composite;
    if (!composite.unconfirmed) return "the composite is not marked unconfirmed";
    if (composite.frame_number > kWpdAgentV3MaxCounter) return "a composite frame number is out of range";
    if ((composite.frame_number == 0U) != (composite.status == WpdAgentV2CompositeStatus::Unavailable)) {
        return "the composite frame number and the composite status disagree";
    }
    if (composite.rows.empty() || composite.rows.size() > kWpdAgentV2MaxCompositeRows) {
        return "the number of composite rows is outside the allowed range";
    }
    if (composite.rows.front().kind != "unconfirmed") return "the first composite row is not the unconfirmed row";
    {
        std::unordered_set<std::string> kinds;
        for (const auto& row : composite.rows) {
            if (!IsWpdAgentV2RowKind(row.kind)) return "a composite row kind has the wrong shape";
            if (!kinds.insert(row.kind).second) return "a composite row kind is listed twice";
            if (!IsWpdAgentV3DisplayText(row.text)) return "a composite row text is not allowed";
        }
    }

    // Check 10 (first half): the placement.
    if (state.placement.serial > kWpdAgentV3MaxCounter) return "a placement serial is out of range";
    if (state.placement.source == WpdAgentV3PlacementSource::None && state.placement.serial != 0U) {
        return "the placement serial is not 0 while the source is none";
    }

    // The levels (v2) and the photo tilt (check 12).
    if (state.level.size() != state.cameras.size()) return "the level entries differ from the cameras";
    for (std::size_t index = 0; index < state.level.size(); ++index) {
        const auto& entry = state.level[index];
        if (entry.alias != state.cameras[index].alias) return "the level entries differ from the cameras";
        if (!IsWpdAgentV3DisplayText(entry.position)) return "a level position is not allowed";
        if (!IsWpdAgentV3DisplayText(entry.text)) return "a level text is not allowed";
        const WpdAgentV3PhotoTilt& tilt = entry.photo_tilt;
        if (tilt.state == WpdAgentV3PhotoTiltState::None &&
            (tilt.figure != WpdAgentV3PhotoTiltFigure::None || !tilt.text.empty())) {
            return "a photo tilt of the state none has a figure or a text";
        }
        if (tilt.old && tilt.state == WpdAgentV3PhotoTiltState::None) return "a photo tilt is old without a state";
        if (tilt.state != WpdAgentV3PhotoTiltState::None && tilt.text.empty()) return "a photo tilt with a state has no text";
        if (tilt.text.size() > kWpdAgentV3MaxPhotoTiltLines) return "a photo tilt has more lines than the limit";
        for (const auto& line : tilt.text) {
            if (!IsWpdAgentV3DisplayText(line)) return "a photo tilt text is not allowed";
        }
    }

    // The movable cameras (v2).
    if (state.step_cameras.size() + 1U != state.cameras.size()) {
        return "the movable cameras are not the cameras without the first one";
    }
    for (std::size_t index = 0; index < state.step_cameras.size(); ++index) {
        if (state.step_cameras[index].alias != state.cameras[index + 1U].alias) {
            return "the movable cameras are not the cameras without the first one";
        }
        if (!IsWpdAgentV3DisplayText(state.step_cameras[index].text)) return "a camera position word is not allowed";
    }

    const WpdAgentV3Capture& capture = state.capture;
    const bool running = IsWpdAgentV3CaptureRunning(capture.status);
    if (const char* reason = CheckRows(capture.rows, true)) return reason;

    // Check 3: the CapturePair row and capture.allowed agree.
    const WpdAgentV3PressStatus* capture_row = PressRow(state, WpdAgentV3Press::CapturePair);
    if (capture_row == nullptr || capture.allowed.allowed != capture_row->allowed ||
        capture.allowed.reason != capture_row->reason) {
        return "capture.allowed is not the CapturePair row of the press table";
    }
    if (capture.allowed.allowed == capture.allowed.code.has_value()) {
        return "the code of capture.allowed is empty exactly when it is allowed";
    }
    if (capture.allowed.code.has_value() &&
        !IsWpdAgentV3PressCodeOf(WpdAgentV3Press::CapturePair, *capture.allowed.code)) {
        return "the code of capture.allowed is not a code of CapturePair";
    }

    // Check 13: while a capture runs, only StopLive may be allowed.
    if (running) {
        for (const auto& press : state.presses) {
            if (press.press != WpdAgentV3Press::StopLive && press.allowed) {
                return "a press other than StopLive is allowed while a capture runs";
            }
        }
    }

    // Check 4: the holds and the code of a capture.
    const WpdAgentV3PressStatus* release_row = PressRow(state, WpdAgentV3Press::ReleaseCameraHold);
    if (running) {
        if (!state.holds.empty()) return "a hold is listed while a capture runs";
        if (capture.allowed.code != WpdAgentV3PressCode::CaptureRunning) {
            return "the code of capture.allowed is not captureRunning while a capture runs";
        }
    } else if (!state.holds.empty() && capture.allowed.code != WpdAgentV3PressCode::CameraHold) {
        return "the code of capture.allowed is not cameraHold while a hold is up";
    }
    if (!state.holds_readable) {
        if (!state.holds.empty()) return "a hold is listed although the holds cannot be read";
        if (!running && capture.allowed.code != WpdAgentV3PressCode::HoldRecordUnreadable) {
            return "the code of capture.allowed is not holdRecordUnreadable although the holds cannot be read";
        }
        if (release_row == nullptr || release_row->allowed) {
            return "ReleaseCameraHold is allowed although the holds cannot be read";
        }
    }

    // Check 5: the holds.
    if (state.holds.size() > kWpdAgentV3MaxHolds) return "there are more holds than the limit";
    {
        std::unordered_set<std::uint32_t> serials;
        std::unordered_set<std::string> pairs;
        std::size_t groups = 0;
        bool alone = false;
        for (const auto& hold : state.holds) {
            if (hold.hold_serial < 1U || hold.hold_serial > kWpdAgentV3MaxCounter) return "a hold serial is out of range";
            if (!serials.insert(hold.hold_serial).second) return "a hold serial is listed twice";
            const bool group_kind = IsWpdAgentV3GroupHoldKind(hold.kind);
            if (!hold.alias.has_value()) {
                if (!group_kind || hold.cause.has_value()) {
                    return "a hold of every camera has a kind of one camera or a cause";
                }
                ++groups;
            } else {
                if (group_kind || !hold.cause.has_value()) {
                    return "a hold of one camera has a kind of every camera or no cause";
                }
                const bool listed = std::any_of(state.cameras.begin(), state.cameras.end(),
                                                [&hold](const WpdAgentCameraStatus& camera) {
                                                    return camera.alias == *hold.alias;
                                                });
                if (!listed) return "a hold names a camera that is not listed";
            }
            const std::string pair = hold.alias.value_or(std::string()) + "|" +
                                     std::string(WpdAgentV3HoldKindName(hold.kind));
            if (!pairs.insert(pair).second) return "a hold of one camera and one kind is listed twice";
            if (hold.kind == WpdAgentV3HoldKind::RecordsMissing ||
                hold.kind == WpdAgentV3HoldKind::RegistrationChanged) {
                alone = true;
            }
            if (const char* reason = CheckRows(hold.rows, false)) return reason;
            if (const char* reason = CheckRows(hold.result_rows, false)) return reason;
            if (!IsWpdAgentV3Text(hold.action)) return "a hold button text is not allowed";
            if (!ConfirmAllowed(hold.confirm, false)) return "a hold confirmation text is not allowed";
        }
        if (groups > 1U) return "more than one hold of every camera is listed";
        if (alone && state.holds.size() != 1U) {
            return "a hold of missing or re-registered records is listed with other holds";
        }
    }

    // Check 9 and the result.
    if ((capture.status == WpdAgentV3CaptureStatus::Ended) != capture.result.has_value()) {
        return "the result is there exactly when the capture ended";
    }
    if (capture.result.has_value()) {
        if (const char* reason = CheckResult(*capture.result, state.cameras)) return reason;
    }

    // Check 10 (second half): ReturnToAutomatic.
    const WpdAgentV3PressStatus* return_row = PressRow(state, WpdAgentV3Press::ReturnToAutomatic);
    if (return_row != nullptr && return_row->allowed &&
        (state.placement.source != WpdAgentV3PlacementSource::Manual || !live || running)) {
        return "ReturnToAutomatic is allowed without a hand-set position, a running live or outside a capture";
    }

    // Check 16: AutoAdjust.
    const WpdAgentV3PressStatus* auto_adjust_row = PressRow(state, WpdAgentV3Press::AutoAdjust);
    if (auto_adjust_row != nullptr && auto_adjust_row->allowed && (!live || running)) {
        return "AutoAdjust is allowed without a running live or while a capture runs";
    }

    // Check 11: the settings.
    const WpdAgentV3Settings& settings = state.settings;
    if ((settings.status == WpdAgentV3SettingsStatus::Unread) != (settings.settings_serial == 0U)) {
        return "the settings serial is 0 exactly while the settings are unread";
    }
    if (settings.settings_serial > kWpdAgentV3MaxCounter) return "the settings serial is out of range";
    if (const char* reason = CheckRows(settings.rows, true)) return reason;
    if (!IsWpdAgentV3DisplayText(settings.action)) return "the settings button text is not allowed";
    if (!ConfirmAllowed(settings.confirm, true)) return "the settings confirmation text is not allowed";

    return nullptr;
}

// The order of the holds that the Agent writes (the document's order; the reader
// does not refuse another order): the hold of every camera first, then the
// holds of the cameras in the order of `cameras`, and powerCycle before
// cardCheck for one camera.
[[nodiscard]] inline bool WpdAgentV3HoldsInOrder(const WpdAgentV3StatePayload& state) {
    const auto rank = [&state](const WpdAgentV3Hold& hold) -> std::size_t {
        if (!hold.alias.has_value()) return 0U;
        std::size_t camera = state.cameras.size();
        for (std::size_t index = 0; index < state.cameras.size(); ++index) {
            if (state.cameras[index].alias == *hold.alias) camera = index;
        }
        return 1U + camera * 2U + (hold.kind == WpdAgentV3HoldKind::CardCheck ? 1U : 0U);
    };
    for (std::size_t index = 1; index < state.holds.size(); ++index) {
        if (rank(state.holds[index - 1U]) >= rank(state.holds[index])) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Builders (the writing side of both directions)
// ---------------------------------------------------------------------------

namespace wpd_agent_v3_detail {

// The fields of a CameraSettings press after its id, in the order of CameraSettingsFieldNames. There is no place for a value.
inline void AppendCameraSettingsPressFields(std::string& payload, WpdAgentV3CameraSettingsAction action, const std::string& alias,
    WpdAgentV3CameraSettingsItem item, std::uint32_t entry, std::uint32_t seen_panel_serial, std::uint32_t seen_view_serial) {
    RequireBuild(!WpdAgentV3CameraSettingsActionName(action).empty());
    payload += ",\"action\":" + Quote(WpdAgentV3CameraSettingsActionName(action));
    if (WpdAgentV3CameraSettingsActionNamesCamera(action)) {
        RequireBuild(IsWpdAgentCameraAlias(alias));
        payload += ",\"cameraAlias\":" + Quote(alias);
    }
    if (WpdAgentV3CameraSettingsActionNamesItem(action)) {
        RequireBuild(!WpdAgentV3CameraSettingsItemName(item).empty());
        payload += ",\"item\":" + Quote(WpdAgentV3CameraSettingsItemName(item));
    }
    if (WpdAgentV3CameraSettingsActionNamesEntry(action)) {
        RequireBuild(entry <= kWpdAgentV3CameraSettingsMaxEntry);
        payload += ",\"entry\":" + Number(entry);
    }
    if (WpdAgentV3CameraSettingsActionNamesPanel(action)) {
        RequireBuild(seen_panel_serial >= 1U && seen_panel_serial <= kWpdAgentV3MaxCounter);
        payload += ",\"seenPanelSerial\":" + Number(seen_panel_serial);
    }
    if (WpdAgentV3CameraSettingsActionNamesView(action)) {
        RequireBuild(seen_view_serial >= 1U && seen_view_serial <= kWpdAgentV3MaxCounter);
        payload += ",\"seenViewSerial\":" + Number(seen_view_serial);
    }
}

// The fields of a Recalibration press after its id, in the order of RecalibrationFieldNames. There is no place for a value.
inline void AppendRecalibrationPressFields(
    std::string& payload, WpdAgentV3RecalibrationAction action, std::uint32_t seen_flow_serial, std::uint32_t seen_outcome_id) {
    RequireBuild(!WpdAgentV3RecalibrationActionName(action).empty());
    payload += ",\"action\":" + Quote(WpdAgentV3RecalibrationActionName(action));
    if (WpdAgentV3RecalibrationActionNamesFlow(action)) {
        RequireBuild(seen_flow_serial >= 1U && seen_flow_serial <= kWpdAgentV3MaxCounter);
        payload += ",\"seenFlowSerial\":" + Number(seen_flow_serial);
    }
    if (WpdAgentV3RecalibrationActionNamesOutcome(action)) {
        RequireBuild(seen_outcome_id >= 1U && seen_outcome_id <= kWpdAgentV3MaxCounter);
        payload += ",\"seenOutcomeId\":" + Number(seen_outcome_id);
    }
}

// The fields of a MoveAfArea press after its id, in the order of the document: the camera, the frame that was clicked, its size and
// the clicked pixel. There is no place for a value of the camera. The same rules as the reader: a frame is numbered from 1, the size
// is 1 to kWpdAgentMaxFrameDimension, and the pixel is inside the frame.
inline void AppendMoveAfAreaPressFields(
    std::string& payload, std::string_view camera_alias, std::uint32_t seen_frame, std::uint32_t frame_width,
    std::uint32_t frame_height, std::uint32_t x, std::uint32_t y) {
    RequireBuild(IsWpdAgentCameraAlias(camera_alias));
    RequireBuild(seen_frame >= 1U && seen_frame <= kWpdAgentV3MaxCounter);
    RequireBuild(frame_width >= 1U && frame_width <= kWpdAgentMaxFrameDimension);
    RequireBuild(frame_height >= 1U && frame_height <= kWpdAgentMaxFrameDimension);
    RequireBuild(x < frame_width && y < frame_height);
    payload += ",\"cameraAlias\":" + Quote(camera_alias);
    payload += ",\"seenFrame\":" + Number(seen_frame);
    payload += ",\"frameWidth\":" + Number(frame_width);
    payload += ",\"frameHeight\":" + Number(frame_height);
    payload += ",\"x\":" + Number(x);
    payload += ",\"y\":" + Number(y);
}

// The fields of a MoveAfAreaJoined press after its id, in the order of the document: the picture that was clicked (its number, its
// serial and its size) and the clicked pixel. There is no camera and no place of a camera. The same rules as the reader.
inline void AppendMoveAfAreaJoinedPressFields(
    std::string& payload, std::uint32_t seen_frame, std::uint64_t seen_serial, std::uint32_t frame_width, std::uint32_t frame_height,
    std::uint32_t x, std::uint32_t y) {
    RequireBuild(seen_frame >= 1U && seen_frame <= kWpdAgentV3MaxCounter);
    RequireBuild(seen_serial <= kWpdAgentV3MaxJoinedSerial);
    RequireBuild(frame_width >= 1U && frame_width <= kWpdAgentV3MaxJoinedFrameDimension);
    RequireBuild(frame_height >= 1U && frame_height <= kWpdAgentV3MaxJoinedFrameDimension);
    RequireBuild(x < frame_width && y < frame_height);
    payload += ",\"seenFrame\":" + Number(seen_frame);
    payload += ",\"seenSerial\":" + Number64(seen_serial);
    payload += ",\"frameWidth\":" + Number(frame_width);
    payload += ",\"frameHeight\":" + Number(frame_height);
    payload += ",\"x\":" + Number(x);
    payload += ",\"y\":" + Number(y);
}

// The fields of an AdjustResult press after its id, in the order of AdjustResultFieldNames: the action, the run and the serial of the
// answer that was on the screen, then the direction and the size of a step. There is no place for an amount. The same rules as the
// reader.
inline void AppendAdjustResultPressFields(
    std::string& payload, WpdAgentV3ResultAdjustAction action, std::string_view run_id, std::uint32_t seen_adjust_serial,
    WpdAgentV2Direction direction, WpdAgentV2StepSize size) {
    RequireBuild(!WpdAgentV3ResultAdjustActionName(action).empty());
    RequireBuild(IsWpdAgentV3RunId(run_id));
    RequireBuild(seen_adjust_serial <= kWpdAgentV3MaxCounter);
    payload += ",\"action\":" + Quote(WpdAgentV3ResultAdjustActionName(action));
    payload += ",\"runId\":" + Quote(run_id);
    payload += ",\"seenAdjustSerial\":" + Number(seen_adjust_serial);
    if (action == WpdAgentV3ResultAdjustAction::Step) {
        RequireBuild(!WpdAgentV2DirectionName(direction).empty() && !WpdAgentV2StepSizeName(size).empty());
        payload += ",\"direction\":" + Quote(WpdAgentV2DirectionName(direction));
        payload += ",\"size\":" + Quote(WpdAgentV2StepSizeName(size));
    }
}

// The field of a DismissResult press after its id: the run of the result that was put away, and nothing else. The press and the
// acceptance of it are written with this one function, so the acceptance repeats the press field for field (#449).
inline void AppendDismissResultPressFields(std::string& payload, std::string_view run_id) {
    RequireBuild(IsWpdAgentV3RunId(run_id));
    payload += ",\"runId\":" + Quote(run_id);
}

// The fields of a SwapSides, TurnCamera or TurnBoth press after `press` and `pressId` (#463), in the order of the reader's table:
// rigLayoutSerial, then for a TurnCamera the body, then for a turn the direction.
inline void AppendRigLayoutPressFields(std::string& payload, WpdAgentV3Press press, std::uint32_t seen_serial,
                                       const std::string& camera_alias, WpdAgentV3TurnDirection direction) {
    RequireBuild(seen_serial >= 1U && seen_serial <= kWpdAgentV3MaxCounter);
    payload += ",\"rigLayoutSerial\":" + Number(seen_serial);
    if (press == WpdAgentV3Press::TurnCamera) {
        RequireBuild(IsWpdAgentCameraAlias(camera_alias));
        payload += ",\"cameraAlias\":" + Quote(camera_alias);
    }
    if (press != WpdAgentV3Press::SwapSides) {
        const std::string_view name = WpdAgentV3TurnDirectionName(direction);
        RequireBuild(!name.empty());
        payload += ",\"direction\":" + Quote(name);
    }
}

} // namespace wpd_agent_v3_detail

[[nodiscard]] inline std::string BuildWpdAgentV3Request(const WpdAgentV3Request& request) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request.request_id));
    std::string payload;
    switch (request.operation) {
    case WpdAgentV3Operation::Hello:
    case WpdAgentV3Operation::State:
    case WpdAgentV3Operation::CompositeFrame:
    case WpdAgentV3Operation::RecordingDestinationPreparation:
    case WpdAgentV3Operation::CameraSettings:
    case WpdAgentV3Operation::SeamView:
    case WpdAgentV3Operation::AfArea:
    case WpdAgentV3Operation::Calibration:
    case WpdAgentV3Operation::OneCameraCapture:
    case WpdAgentV3Operation::AfAreaJoined:
    case WpdAgentV3Operation::AfAreaMarks:
    case WpdAgentV3Operation::ResultAdjust:
    case WpdAgentV3Operation::ReadSendsEnded:
    case WpdAgentV3Operation::CompositeOverlap:
    case WpdAgentV3Operation::ResultOriginals:
    case WpdAgentV3Operation::RigLayout:
        payload = "{}";
        break;
    case WpdAgentV3Operation::Press:
        RequireBuild(IsWpdAgentPressId(request.press_id));
        payload = "{\"press\":" + Quote(WpdAgentV3PressName(request.press)) + ",\"pressId\":" + Quote(request.press_id);
        if (request.press == WpdAgentV3Press::CameraSettings) {
            AppendCameraSettingsPressFields(payload, request.settings_action, request.camera_alias, request.settings_item,
                request.settings_entry, request.seen_panel_serial, request.seen_view_serial);
        }
        if (request.press == WpdAgentV3Press::Recalibration) {
            AppendRecalibrationPressFields(
                payload, request.recalibration_action, request.seen_flow_serial, request.seen_outcome_id);
        }
        if (request.press == WpdAgentV3Press::MoveAfArea) {
            AppendMoveAfAreaPressFields(payload, request.camera_alias, request.af_seen_frame, request.af_frame_width,
                request.af_frame_height, request.af_x, request.af_y);
        }
        if (request.press == WpdAgentV3Press::MoveAfAreaJoined) {
            AppendMoveAfAreaJoinedPressFields(payload, request.af_seen_frame, request.af_joined_seen_serial, request.af_frame_width,
                request.af_frame_height, request.af_x, request.af_y);
        }
        if (request.press == WpdAgentV3Press::AdjustResult) {
            AppendAdjustResultPressFields(payload, request.adjust_action, request.adjust_run_id, request.seen_adjust_serial,
                request.direction, request.size);
        }
        if (request.press == WpdAgentV3Press::DismissResult) {
            AppendDismissResultPressFields(payload, request.dismiss_run_id);
        }
        if (PressHasRigLayoutSerial(request.press)) {
            AppendRigLayoutPressFields(payload, request.press, request.seen_rig_layout_serial, request.camera_alias,
                request.turn_direction);
        }
        if (request.press == WpdAgentV3Press::StepPosition || IsFocusPress(request.press) ||
            request.press == WpdAgentV3Press::CaptureOne) {
            RequireBuild(IsWpdAgentCameraAlias(request.camera_alias));
            payload += ",\"cameraAlias\":" + Quote(request.camera_alias);
        }
        if (request.press == WpdAgentV3Press::StepPosition) {
            payload += ",\"direction\":" + Quote(WpdAgentV2DirectionName(request.direction));
            payload += ",\"size\":" + Quote(WpdAgentV2StepSizeName(request.size));
        }
        if (PressHasSeenSerial(request.press)) {
            RequireBuild(request.seen_serial <= kWpdAgentV3MaxCounter);
            payload += ",\"seenSerial\":" + Number(request.seen_serial);
        }
        if (request.press == WpdAgentV3Press::ReleaseCameraHold) {
            RequireBuild(request.seen_hold_serial >= 1U && request.seen_hold_serial <= kWpdAgentV3MaxCounter);
            payload += ",\"seenHoldSerial\":" + Number(request.seen_hold_serial);
        }
        if (request.press == WpdAgentV3Press::ApproveCaptureSettings) {
            RequireBuild(request.seen_settings_serial >= 1U && request.seen_settings_serial <= kWpdAgentV3MaxCounter);
            payload += ",\"seenSettingsSerial\":" + Number(request.seen_settings_serial);
        }
        payload += "}";
        break;
    case WpdAgentV3Operation::Frame:
        RequireBuild(IsWpdAgentCameraAlias(request.camera_alias));
        payload = "{\"cameraAlias\":" + Quote(request.camera_alias) + "}";
        break;
    case WpdAgentV3Operation::ResultPreview:
        // The same rules as the reader: a slot of the table or null, and a number in range.
        RequireBuild(request.preview_serial <= kWpdAgentV3MaxCounter);
        if (request.preview_slot.has_value()) RequireBuild(!WpdAgentV3SeamCropSlotName(*request.preview_slot).empty());
        payload = "{\"slot\":" +
                  (request.preview_slot.has_value() ? Quote(WpdAgentV3SeamCropSlotName(*request.preview_slot)) : std::string("null")) +
                  ",\"previewSerial\":" + Number(request.preview_serial) + "}";
        break;
    }
    RequireBuild(!payload.empty());
    std::string output;
    output += "{\"schemaVersion\":" + Quote(kWpdAgentV3SchemaVersion);
    output += ",\"simulation\":false,\"marker\":" + Quote(kWpdAgentMarker);
    output += ",\"requestId\":" + Quote(request.request_id);
    output += ",\"operation\":" + Quote(WpdAgentV3OperationName(request.operation));
    output += ",\"payload\":" + payload + "}";
    RequireBuild(output.size() <= kWpdAgentMaxRequestBytes);
    return output;
}

// A refusal that carries only its sentence. Always succeeds: an id that has the
// wrong shape becomes "rejected", and the sentence is the fixed one for the code.
// PressNotAllowed needs the code of the press (BuildWpdAgentV3PressNotAllowed);
// asked for here without it, the answer is AgentFailure, so that a refusal
// without its code is never sent.
[[nodiscard]] inline std::string BuildWpdAgentV3Rejection(WpdAgentV3Rejection rejection, std::string_view request_id) {
    using namespace wpd_agent_v3_detail;
    if (rejection == WpdAgentV3Rejection::PressNotAllowed) rejection = WpdAgentV3Rejection::AgentFailure;
    const std::string_view safe_id = IsWpdAgentRequestId(request_id) ? request_id : kWpdAgentRejectedRequestId;
    std::string output = ResponsePrefix(safe_id, false, WpdAgentV3RejectionCode(rejection));
    output += "{\"detail\":" + Quote(WpdAgentV3RejectionDetail(rejection)) + "}}";
    return output;
}

// The refusal of a press that the session does not allow now, with its code.
// Throws WpdAgentBuildError when the code is not one of the codes of the press.
[[nodiscard]] inline std::string BuildWpdAgentV3PressNotAllowed(
    std::string_view request_id, WpdAgentV3Press press, WpdAgentV3PressCode code) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentV3PressCodeOf(press, code));
    const std::string_view safe_id = IsWpdAgentRequestId(request_id) ? request_id : kWpdAgentRejectedRequestId;
    std::string output = ResponsePrefix(safe_id, false, WpdAgentV3RejectionCode(WpdAgentV3Rejection::PressNotAllowed));
    output += "{\"detail\":" + Quote(WpdAgentV3RejectionDetail(WpdAgentV3Rejection::PressNotAllowed));
    output += ",\"code\":" + Quote(WpdAgentV3PressCodeName(code)) + "}}";
    return output;
}

namespace wpd_agent_v3_detail {

inline void AppendRows(std::string& output, const std::vector<WpdAgentV3Row>& rows) {
    output += '[';
    for (std::size_t index = 0; index < rows.size(); ++index) {
        if (index != 0) output += ',';
        output += "{\"kind\":" + Quote(rows[index].kind) + ",\"text\":" + Quote(rows[index].text) + "}";
    }
    output += ']';
}

inline void AppendConfirm(std::string& output, const WpdAgentV3Confirm& confirm) {
    output += "{\"text\":" + Quote(confirm.text) + ",\"accept\":" + Quote(confirm.accept) +
              ",\"cancel\":" + Quote(confirm.cancel) + "}";
}

inline void AppendResult(std::string& output, const WpdAgentV3Result& result) {
    output += "{\"runId\":" + Quote(result.run_id);
    output += ",\"kind\":" + Quote(WpdAgentV3ResultKindName(result.kind));
    output += ",\"cameraSide\":" + Quote(WpdAgentV3CameraSideName(result.camera_side));
    output += ",\"rows\":";
    AppendRows(output, result.rows);
    output += ",\"choices\":[";
    for (std::size_t index = 0; index < result.choices.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(WpdAgentV3ChoiceName(result.choices[index]));
    }
    output += "],\"warnings\":[";
    for (std::size_t index = 0; index < result.warnings.size(); ++index) {
        if (index != 0) output += ',';
        output += "{\"code\":" + Quote(WpdAgentV3WarningCodeName(result.warnings[index].code)) +
                  ",\"text\":" + Quote(result.warnings[index].text) + "}";
    }
    const WpdAgentV3Record& record = result.record;
    output += "],\"record\":{\"decision\":" + Quote(WpdAgentV3RecordDecisionName(record.decision));
    output += ",\"gate\":";
    if (record.gate.has_value()) {
        output += "{\"maxPx\":" + (record.gate->max_px.has_value() ? record.gate->max_px->lexeme : std::string("null"));
        output += ",\"linePx\":" + record.gate->line_px.lexeme + "}";
    } else {
        output += "null";
    }
    output += ",\"tolerance\":";
    if (record.tolerance.has_value()) {
        output += "{\"px\":" + record.tolerance->px.lexeme + ",\"source\":" + Quote(record.tolerance->source) + "}";
    } else {
        output += "null";
    }
    output += ",\"lastResort\":" + Quote(record.last_resort);
    output += ",\"photoCorrection\":" + Quote(WpdAgentV3PhotoCorrectionName(record.photo_correction));
    output += record.past_deadline ? ",\"pastDeadline\":true" : ",\"pastDeadline\":false";
    output += record.over_line ? ",\"overLine\":true" : ",\"overLine\":false";
    output += "},\"images\":[";
    for (std::size_t index = 0; index < result.images.size(); ++index) {
        const auto& image = result.images[index];
        if (index != 0) output += ',';
        output += "{\"role\":" + Quote(WpdAgentV3ImageRoleName(image.role));
        output += ",\"cameraAlias\":" + (image.camera_alias.has_value() ? Quote(*image.camera_alias) : std::string("null"));
        output += ",\"sha256\":" + Quote(image.sha256);
        output += ",\"bytes\":" + Number(image.bytes) + "}";
    }
    output += "],\"seamColumn\":" +
              (result.seam_column.has_value() ? Number(*result.seam_column) : std::string("null"));
    // The field of a capture of one camera comes last, and only there: a result of a pair is written as it always was.
    if (result.one_camera.has_value()) output += ",\"oneCamera\":" + Quote(*result.one_camera);
    // The version of a composite made again from the saved photos (#445) is the last field of all.
    if (result.revision.has_value()) output += ",\"revision\":" + Number(*result.revision);
    output += "}";
}

} // namespace wpd_agent_v3_detail

[[nodiscard]] inline std::string BuildWpdAgentV3HelloResponse(
    std::string_view request_id, const WpdAgentV3HelloPayload& hello) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3Hello(hello) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultHello);
    output += "{\"stage\":" + Number(hello.stage) + ",\"cameras\":[";
    for (std::size_t index = 0; index < hello.cameras.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(hello.cameras[index]);
    }
    output += "],\"presses\":[";
    for (std::size_t index = 0; index < kWpdAgentV3Presses.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(WpdAgentV3PressName(kWpdAgentV3Presses[index]));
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
        output += "{\"code\":" + Quote(WpdAgentV3PressCodeName(hello.press_refusals[index].code));
        output += ",\"text\":" + Quote(hello.press_refusals[index].text) + "}";
    }
    output += "]}}";
    return output;
}

[[nodiscard]] inline std::string BuildWpdAgentV3StateResponse(
    std::string_view request_id, const WpdAgentV3StatePayload& state,
    const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsValidWpdAgentAliasList(registered_aliases));
    RequireBuild(CheckWpdAgentV3State(state, &registered_aliases) == nullptr);
    RequireBuild(WpdAgentV3HoldsInOrder(state));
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
        output += "{\"press\":" + Quote(WpdAgentV3PressName(press.press));
        output += press.allowed ? ",\"allowed\":true" : ",\"allowed\":false";
        output += ",\"reason\":" + Quote(press.reason) + "}";
    }
    output += "],\"focus\":[";
    for (std::size_t index = 0; index < state.focus.size(); ++index) {
        const auto& row = state.focus[index];
        if (index != 0) output += ',';
        output += "{\"alias\":" + Quote(row.alias);
        const auto append = [&](const char* key, const WpdAgentV3PressStatus& press) {
            output += ",\"" + std::string(key) + "\":{\"press\":" + Quote(WpdAgentV3PressName(press.press));
            output += press.allowed ? ",\"allowed\":true" : ",\"allowed\":false";
            output += ",\"reason\":" + Quote(press.reason) + "}";
        };
        append("autoFocus", row.auto_focus);
        append("near", row.focus_near);
        append("far", row.focus_far);
        output += ",\"status\":" + Quote(WpdAgentV3FocusStatusName(row.status)) + ",\"text\":" + Quote(row.text) + "}";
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
    const WpdAgentV3Capture& capture = state.capture;
    output += "]},\"capture\":{\"status\":" + Quote(WpdAgentV3CaptureStatusName(capture.status));
    output += ",\"rows\":";
    AppendRows(output, capture.rows);
    output += ",\"allowed\":{\"allowed\":";
    output += capture.allowed.allowed ? "true" : "false";
    output += ",\"code\":" +
              Quote(capture.allowed.code.has_value() ? WpdAgentV3PressCodeName(*capture.allowed.code) : std::string_view{});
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
    output += "}}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

[[nodiscard]] inline std::string BuildWpdAgentV3RecordingDestinationPreparationResponse(
    std::string_view request_id, const WpdAgentV3RecordingDestinationPreparation& preparation,
    const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3RecordingDestinationPreparation(preparation, registered_aliases) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultRecordingDestinationPreparation);
    output += "{\"status\":" + Quote(WpdAgentV3RecordingDestinationPreparationStatusName(preparation.status));
    output += preparation.allowed ? ",\"allowed\":true" : ",\"allowed\":false";
    output += ",\"reason\":" + Quote(preparation.reason) + ",\"rows\":[";
    for (std::size_t index = 0; index < preparation.rows.size(); ++index) {
        if (index != 0) output += ',';
        const auto& row = preparation.rows[index];
        output += "{\"alias\":" + Quote(row.alias) + ",\"text\":" + Quote(row.text) + "}";
    }
    output += "]}}";
    return output;
}

namespace wpd_agent_v3_detail {

inline void AppendControlState(std::string& output, const WpdAgentV3CameraSettingsControlState& state) {
    output += state.shown ? "\"shown\":true" : "\"shown\":false";
    output += state.enabled ? ",\"enabled\":true" : ",\"enabled\":false";
}

inline void AppendStrings(std::string& output, const std::vector<std::string>& values) {
    output += '[';
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) output += ',';
        output += Quote(values[index]);
    }
    output += ']';
}

} // namespace wpd_agent_v3_detail

// The answer to cameraSettings. Throws WpdAgentBuildError when the settings break a rule of CheckWpdAgentV3CameraSettings (a
// sentence longer than 512 bytes among them), so that the client never reads what it must refuse.
[[nodiscard]] inline std::string BuildWpdAgentV3CameraSettingsResponse(
    std::string_view request_id, const WpdAgentV3CameraSettings& settings, const std::vector<std::string>& registered_aliases) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsValidWpdAgentAliasList(registered_aliases));
    RequireBuild(CheckWpdAgentV3CameraSettings(settings, registered_aliases) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultCameraSettings);
    output += "{\"step\":" + Quote(WpdAgentV3CameraSettingsStepName(settings.step));
    output += settings.busy ? ",\"busy\":true" : ",\"busy\":false";
    output += settings.capture_held ? ",\"captureHeld\":true" : ",\"captureHeld\":false";
    output += ",\"offer\":" + Quote(settings.offer);
    output += ",\"notice\":" + Quote(settings.notice);
    output += ",\"stopNotice\":" + Quote(settings.stop_notice);
    output += ",\"controls\":[";
    for (std::size_t index = 0; index < settings.controls.size(); ++index) {
        const auto& button = settings.controls[index];
        if (index != 0) output += ',';
        output += "{\"control\":" + Quote(WpdAgentV3CameraSettingsControlName(button.control));
        output += ",\"label\":" + Quote(button.label) + ",";
        AppendControlState(output, button.state);
        output += '}';
    }
    output += "],\"panel\":";
    if (settings.panel.has_value()) {
        const auto& panel = *settings.panel;
        output += "{\"serial\":" + Number(panel.serial);
        output += panel.stale ? ",\"stale\":true" : ",\"stale\":false";
        output += ",\"title\":" + Quote(panel.title) + ",\"headers\":";
        AppendStrings(output, panel.headers);
        output += ",\"rows\":[";
        for (std::size_t index = 0; index < panel.rows.size(); ++index) {
            const auto& row = panel.rows[index];
            if (index != 0) output += ',';
            output += "{\"item\":" + Quote(WpdAgentV3CameraSettingsRowItemName(row.item));
            output += ",\"label\":" + Quote(row.label) + ",\"difference\":" + Quote(row.difference) + ",\"cameras\":[";
            for (std::size_t camera = 0; camera < row.cameras.size(); ++camera) {
                const auto& cell = row.cameras[camera];
                if (camera != 0) output += ',';
                output += "{\"alias\":" + Quote(cell.alias) + ",\"value\":" + Quote(cell.value) + ",\"note\":" + Quote(cell.note);
                output += ",\"entries\":[";
                for (std::size_t entry = 0; entry < cell.entries.size(); ++entry) {
                    if (entry != 0) output += ',';
                    output += "{\"label\":" + Quote(cell.entries[entry].label);
                    output += cell.entries[entry].pickable ? ",\"pickable\":true}" : ",\"pickable\":false}";
                }
                output += "],\"selected\":" + (cell.selected ? Number(*cell.selected) : std::string("null"));
                output += ",\"pick\":";
                if (cell.pick) {
                    output += '{';
                    AppendControlState(output, *cell.pick);
                    output += '}';
                } else {
                    output += "null";
                }
                output += '}';
            }
            output += "],\"sameAsA\":";
            if (row.same_as_a) {
                output += "{\"label\":" + Quote(row.same_as_a->label) + ",";
                AppendControlState(output, row.same_as_a->state);
                output += '}';
            } else {
                output += "null";
            }
            output += '}';
        }
        output += "],\"summary\":" + Quote(panel.summary) + "}";
    } else {
        output += "null";
    }
    output += ",\"view\":";
    if (settings.view.has_value()) {
        const auto& view = *settings.view;
        output += "{\"serial\":" + Number(view.serial) + ",\"title\":" + Quote(view.title) + ",\"lines\":";
        AppendStrings(output, view.lines);
        output += view.confirmation ? ",\"confirmation\":true}" : ",\"confirmation\":false}";
    } else {
        output += "null";
    }
    output += "}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

// The answer to seamView. Throws WpdAgentBuildError when the view breaks a rule of CheckWpdAgentV3SeamView (a sentence longer than 512
// bytes among them, and a summary whose first line is not the unconfirmed sentence), so that the client never reads what it must refuse.
// A view that is not present is `{"present":false}`; an
// unavailable seam is `{"available":false,"reason":...}`, an available one `{"available":true,"column":...,"point":...,"crops":[...]}`.
[[nodiscard]] inline std::string BuildWpdAgentV3SeamViewResponse(std::string_view request_id, const WpdAgentV3SeamView& view) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(CheckWpdAgentV3SeamView(view) == nullptr);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultSeamView);
    if (!view.present) return output + "{\"present\":false}}";
    output += "{\"present\":true,\"runId\":" + Quote(view.run_id) + ",\"jpegSha256\":" + Quote(view.jpeg_sha256);
    output += ",\"width\":" + Number(view.width) + ",\"height\":" + Number(view.height) + ",\"seam\":{";
    if (view.seam.available) {
        output += "\"available\":true,\"column\":" + Number(view.seam.column);
        output += ",\"point\":{\"x\":" + view.seam.point.x.lexeme + ",\"y\":" + view.seam.point.y.lexeme + "},\"crops\":[";
        for (std::size_t index = 0; index < view.seam.crops.size(); ++index) {
            const auto& crop = view.seam.crops[index];
            if (index != 0) output += ',';
            output += "{\"slot\":" + Quote(WpdAgentV3SeamCropSlotName(crop.slot));
            output += ",\"left\":" + Number(crop.left) + ",\"top\":" + Number(crop.top);
            output += ",\"width\":" + Number(crop.width) + ",\"height\":" + Number(crop.height);
            output += ",\"seamIndex\":" + Number(crop.seam_index) + ",\"label\":" + Quote(crop.label) + "}";
        }
        output += "]}";
    } else {
        output += "\"available\":false,\"reason\":" + Quote(view.seam.reason) + "}";
    }
    output += ",\"cell\":{\"width\":" + Number(view.cell.width) + ",\"height\":" + Number(view.cell.height);
    output += ",\"gap\":" + Number(view.cell.gap) + "},\"title\":" + Quote(view.title) + ",\"help\":";
    AppendStrings(output, view.help);
    output += ",\"summary\":";
    AppendStrings(output, view.summary);
    output += ",\"lines\":";
    AppendStrings(output, view.lines);
    const auto& labels = view.labels;
    output += ",\"labels\":{\"open\":" + Quote(labels.open) + ",\"fit\":" + Quote(labels.fit);
    output += ",\"actual\":" + Quote(labels.actual) + ",\"twice\":" + Quote(labels.twice);
    output += ",\"toSeam\":" + Quote(labels.to_seam) + ",\"seamShow\":" + Quote(labels.seam_show);
    output += ",\"seamHide\":" + Quote(labels.seam_hide) + ",\"crops\":" + Quote(labels.crops);
    output += ",\"cropsBack\":" + Quote(labels.crops_back) + "}";
    const auto& notices = view.notices;
    output += ",\"notices\":{\"initial\":" + Quote(notices.initial) + ",\"seamShown\":" + Quote(notices.seam_shown);
    output += ",\"seamHidden\":" + Quote(notices.seam_hidden) + ",\"cropsShown\":" + Quote(notices.crops_shown);
    output += ",\"cropsBack\":" + Quote(notices.crops_back) + ",\"cropsUnavailable\":" + Quote(notices.crops_unavailable);
    output += "}}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

// The answer to an accepted press: the request's fields, unchanged.
[[nodiscard]] inline std::string BuildWpdAgentV3PressResponse(
    std::string_view request_id, const WpdAgentV3PressPayload& press) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsWpdAgentPressId(press.press_id));
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultPress);
    output += "{\"press\":" + Quote(WpdAgentV3PressName(press.press)) + ",\"pressId\":" + Quote(press.press_id);
    if (press.press == WpdAgentV3Press::CameraSettings) {
        AppendCameraSettingsPressFields(output, press.settings_action, press.camera_alias, press.settings_item,
            press.settings_entry, press.seen_panel_serial, press.seen_view_serial);
    }
    if (press.press == WpdAgentV3Press::Recalibration) {
        AppendRecalibrationPressFields(output, press.recalibration_action, press.seen_flow_serial, press.seen_outcome_id);
    }
    if (press.press == WpdAgentV3Press::MoveAfArea) {
        AppendMoveAfAreaPressFields(output, press.camera_alias, press.af_seen_frame, press.af_frame_width, press.af_frame_height,
            press.af_x, press.af_y);
    }
    if (press.press == WpdAgentV3Press::MoveAfAreaJoined) {
        AppendMoveAfAreaJoinedPressFields(output, press.af_seen_frame, press.af_joined_seen_serial, press.af_frame_width,
            press.af_frame_height, press.af_x, press.af_y);
    }
    if (press.press == WpdAgentV3Press::AdjustResult) {
        AppendAdjustResultPressFields(output, press.adjust_action, press.adjust_run_id, press.seen_adjust_serial, press.direction,
            press.size);
    }
    if (press.press == WpdAgentV3Press::DismissResult) {
        AppendDismissResultPressFields(output, press.dismiss_run_id);
    }
    if (PressHasRigLayoutSerial(press.press)) {
        AppendRigLayoutPressFields(output, press.press, press.seen_rig_layout_serial, press.camera_alias, press.turn_direction);
    }
    if (press.press == WpdAgentV3Press::StepPosition || IsFocusPress(press.press) ||
        press.press == WpdAgentV3Press::CaptureOne) {
        RequireBuild(IsWpdAgentCameraAlias(press.camera_alias));
        output += ",\"cameraAlias\":" + Quote(press.camera_alias);
    }
    if (press.press == WpdAgentV3Press::StepPosition) {
        output += ",\"direction\":" + Quote(WpdAgentV2DirectionName(press.direction));
        output += ",\"size\":" + Quote(WpdAgentV2StepSizeName(press.size));
    }
    if (PressHasSeenSerial(press.press)) {
        RequireBuild(press.seen_serial <= kWpdAgentV3MaxCounter);
        output += ",\"seenSerial\":" + Number(press.seen_serial);
    }
    if (press.press == WpdAgentV3Press::ReleaseCameraHold) {
        RequireBuild(press.seen_hold_serial >= 1U && press.seen_hold_serial <= kWpdAgentV3MaxCounter);
        output += ",\"seenHoldSerial\":" + Number(press.seen_hold_serial);
    }
    if (press.press == WpdAgentV3Press::ApproveCaptureSettings) {
        RequireBuild(press.seen_settings_serial >= 1U && press.seen_settings_serial <= kWpdAgentV3MaxCounter);
        output += ",\"seenSettingsSerial\":" + Number(press.seen_settings_serial);
    }
    output += "}}";
    return output;
}

namespace wpd_agent_v3_detail {

inline void RequirePicture(std::uint32_t width, std::uint32_t height, std::span<const std::uint8_t> jpeg,
                           std::uint32_t max_dimension, std::size_t max_bytes) {
    RequireBuild(width >= 1U && width <= max_dimension);
    RequireBuild(height >= 1U && height <= max_dimension);
    RequireBuild(jpeg.size() >= 4U && jpeg.size() <= max_bytes);
    RequireBuild(jpeg[0] == 0xFFU && jpeg[1] == 0xD8U);
    RequireBuild(jpeg[jpeg.size() - 2U] == 0xFFU && jpeg[jpeg.size() - 1U] == 0xD9U);
}

} // namespace wpd_agent_v3_detail

// The same rules as v2: `jpeg` is a decoded-and-accepted frame, never truncated.
[[nodiscard]] inline std::string BuildWpdAgentV3FrameResponse(
    std::string_view request_id, std::string_view camera_alias, std::uint32_t frame_number, std::uint32_t width,
    std::uint32_t height, std::span<const std::uint8_t> jpeg) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(IsWpdAgentCameraAlias(camera_alias));
    RequireBuild(frame_number >= 1U && frame_number <= kWpdAgentV3MaxCounter);
    RequirePicture(width, height, jpeg, kWpdAgentMaxFrameDimension, kWpdAgentMaxFrameBytes);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultFrame);
    output += "{\"cameraAlias\":" + Quote(camera_alias);
    output += ",\"frameNumber\":" + Number(frame_number);
    output += ",\"width\":" + Number(width);
    output += ",\"height\":" + Number(height);
    output += ",\"frameBytes\":" + std::to_string(jpeg.size());
    output += ",\"frameBase64\":" + Quote(EncodeWpdAgentBase64(jpeg)) + "}}";
    return output;
}

[[nodiscard]] inline std::string BuildWpdAgentV3CompositeFrameResponse(
    std::string_view request_id, std::uint32_t frame_number, std::uint32_t placement_serial, std::uint32_t width,
    std::uint32_t height, std::uint32_t seam_column, std::span<const std::uint8_t> jpeg) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    RequireBuild(frame_number >= 1U && frame_number <= kWpdAgentV3MaxCounter);
    RequireBuild(placement_serial <= kWpdAgentV3MaxCounter);
    RequireBuild(seam_column < width);
    RequirePicture(width, height, jpeg, kWpdAgentV2MaxCompositeFrameDimension, kWpdAgentV2MaxCompositeFrameBytes);
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV2ResultCompositeFrame);
    output += "{\"frameNumber\":" + Number(frame_number);
    output += ",\"placementSerial\":" + Number(placement_serial);
    output += ",\"width\":" + Number(width);
    output += ",\"height\":" + Number(height);
    output += ",\"seamColumn\":" + Number(seam_column);
    output += ",\"frameBytes\":" + std::to_string(jpeg.size());
    output += ",\"frameBase64\":" + Quote(EncodeWpdAgentBase64(jpeg)) + "}}";
    return output;
}

// ---------------------------------------------------------------------------
// readSendsEnded (optional, #451)
// ---------------------------------------------------------------------------

// The answer to `readSendsEnded`. `ended` is true when the Agent will send nothing more to any camera in this process: a latch refuses
// StartLive for good (a Live, capture, preparation or settings close that was not confirmed) and nothing that sends to a camera is
// running. The Agent never turns it from true to false again, and every press either is refused or reaches no camera while it is true.
// The operation changes nothing in the Agent and sends nothing to a camera. The answer has this one field.
struct WpdAgentV3SendsEnded {
    bool ended{false};
};

// The whole response, success true, resultCode "SendsEnded", payload {"ended": true|false}.
[[nodiscard]] inline std::string BuildWpdAgentV3SendsEndedResponse(std::string_view request_id, const WpdAgentV3SendsEnded& answer) {
    using namespace wpd_agent_v3_detail;
    RequireBuild(IsWpdAgentRequestId(request_id));
    std::string output = ResponsePrefix(request_id, true, kWpdAgentV3ResultSendsEnded);
    output += answer.ended ? "{\"ended\":true}}" : "{\"ended\":false}}";
    RequireBuild(output.size() <= kWpdAgentMaxResponseBytes);
    return output;
}

} // namespace a0::phase0::experimental
