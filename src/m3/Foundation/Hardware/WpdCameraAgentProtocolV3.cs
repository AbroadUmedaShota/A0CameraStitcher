using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// Client side of <c>a0.camera-agent.wpd-dual.v3</c> (Issue #351, stage 3): the pipe agreement between the operator
/// app and the WPD dual Live View Camera Agent, with the pair capture and its result, the holds that stop a
/// capture, the approval of the capture settings and the photo tilt marks of the body level rows. The wire format
/// and the checks are described in <c>docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V3.md</c>; the samples under
/// <c>tests/fixtures/wpd-camera-agent-v3</c> are read by this codec's tests and by the C++ codec's tests.
/// </summary>
/// <remarks>
/// <para>
/// This codec is not used by the app yet. It does not replace <see cref="WpdCameraAgentProtocolV2Codec"/> or
/// <see cref="WpdCameraAgentProtocolCodec"/>, which speak the earlier versions and are not changed: the three
/// refuse each other's bytes at the protocol identity check.
/// </para>
/// <para>
/// As in the earlier versions, a response with a field this document does not list, a missing field, a repeated
/// field, a result code that does not belong to the operation, a refusal sentence other than the fixed one of its
/// code, or a text that carries a path or an identifier is a protocol violation, not something to skip. The
/// types carry what the Agent said and nothing else: they hold no comparison of numbers and no judgment. The
/// checks that tie one field to another are made here, when the answer is read, and a state that fails one of them
/// is never handed on.
/// </para>
/// <para>
/// A version that does not match is not a broken agreement. An answer in another envelope (the refusal an Agent of
/// an earlier version gives to a v3 request, or an earlier Agent's own answer) and a <c>hello</c> whose stage is not
/// 3 are thrown with <see cref="WpdCameraAgentProtocolV3.RefusalCodes.ProtocolRequired"/>; the client reads that
/// code, before a hello was accepted, as "this is not an Agent of this agreement" and does not treat the Agent as
/// untrusted.
/// </para>
/// </remarks>
public static partial class WpdCameraAgentProtocolV3
{
    public const string SchemaVersion = "a0.camera-agent.wpd-dual.v3";

    public const string Marker = "WpdDual";

    /// <summary>The only value of <c>stage</c> this schema version reports.</summary>
    public const int Stage = 3;

    public const int MaximumRequestBytes = 64 * 1024;
    public const int MaximumResponseBytes = 1024 * 1024;
    public const int MaximumJsonDepth = 32;
    public const int MaximumCameraCount = 8;

    /// <summary>Longest sentence of a state or a hello, in UTF-8 bytes.</summary>
    public const int MaximumTextBytes = 512;

    /// <summary>Longest refusal <c>detail</c>, in UTF-8 bytes.</summary>
    public const int MaximumDetailBytes = 256;

    public const int MaximumFrameBytes = 256 * 1024;
    public const int MaximumFrameDimension = 1024;

    public const int MaximumCompositeFrameBytes = 256 * 1024;
    public const int MaximumCompositeFrameDimension = 1024;
    public const int MaximumCompositeRows = 16;
    public const int MaximumRowKindLength = 32;

    /// <summary>Two holds per camera and one for the group of all cameras.</summary>
    public const int MaximumHolds = 2 * MaximumCameraCount + 1;

    /// <summary>One original per camera and the composite.</summary>
    public const int MaximumImages = MaximumCameraCount + 1;

    /// <summary>The largest value of a counter on the wire (serials, frame numbers).</summary>
    public const int MaximumCounter = int.MaxValue;

    /// <summary>The most originals the answer to <c>resultOriginals</c> lists (#458): one for each of the two bodies of the rig.</summary>
    public const int MaximumResultOriginals = 2;

    /// <summary>The largest version of a composite made again from the saved photos (#445). The smallest on the wire is 2: version 1 is the capture's own composite and has no field.</summary>
    public const int MaximumResultRevision = 999;

    /// <summary>The largest placement serial of the joined picture on the wire (#442): the largest whole number a JSON number holds exactly, 2^53 - 1.</summary>
    public const long MaximumJoinedSerial = 9_007_199_254_740_991L;

    /// <summary>The <c>requestId</c> an answer carries when the Agent could not read the request's own.</summary>
    public const string RejectedRequestId = "rejected";

    public static class Operations
    {
        public const string Hello = "hello";
        public const string State = "state";
        public const string Press = "press";
        public const string Frame = "frame";
        public const string CompositeFrame = "compositeFrame";
        public const string RecordingDestinationPreparation = "recordingDestinationPreparation";

        /// <summary>Optional (#416): the settings screen of an Agent built with the settings write.</summary>
        public const string CameraSettings = "cameraSettings";

        /// <summary>
        /// Optional (#351, #418): what the seam window shows of the last saved composite. It takes no field and has no press.
        /// An Agent built without it refuses with <c>UnsupportedOperation</c>, and the app then shows no entrance.
        /// </summary>
        public const string SeamView = "seamView";

        /// <summary>
        /// Optional (#351, #426): where a click may be sent and the two rectangles of the AF area of each camera. It takes no field. An
        /// Agent built without it refuses with <c>UnsupportedOperation</c>, and the app then shows no AF area move.
        /// </summary>
        public const string AfArea = "afArea";

        /// <summary>
        /// Optional (#351, #439): the state of the one-button recalibration. It takes no field. An Agent built without it refuses
        /// with <c>UnsupportedOperation</c>, and the app then shows no calibration page of the Agent.
        /// </summary>
        public const string Calibration = "calibration";

        /// <summary>
        /// Optional (#351): the cameras a capture of one camera may be asked for and the sentence of each button. It takes no field. An
        /// Agent built without it refuses with <c>UnsupportedOperation</c>, and the app then shows no button of its own for one camera.
        /// </summary>
        public const string OneCameraCapture = "oneCameraCapture";

        /// <summary>
        /// Optional (#442): where a click on the joined picture may be sent and the places of the answer. It takes no field. An Agent built
        /// without it refuses with <c>UnsupportedOperation</c>, and the app then shows no AF frame move on the joined picture.
        /// </summary>
        public const string AfAreaJoined = "afAreaJoined";

        /// <summary>
        /// Optional (#442): the focus mark of the Live View header of each camera, for the colour of the AF frame on the picture of that
        /// camera, each with the number of the frame whose header gave it. It takes no field. An Agent built without it refuses with
        /// <c>UnsupportedOperation</c>, and the app then draws the frame of each camera without a mark.
        /// </summary>
        public const string AfAreaMarks = "afAreaMarks";

        /// <summary>
        /// Optional (#454): for each row of the joined live picture, the columns that both cameras cover, for the band that a screen paints
        /// over that picture. It takes no field and has no press. An Agent built without it refuses with <c>UnsupportedOperation</c>, and
        /// the app then shows no such band.
        /// </summary>
        public const string CompositeOverlap = "compositeOverlap";

        /// <summary>
        /// Optional (#445): the hand adjustment of the result screen (whether it is offered for the result on the screen, what the Agent
        /// is doing, the amount entered, the sentences and which buttons may be pressed). It takes no field. An Agent built without it
        /// refuses with <c>UnsupportedOperation</c>, and the app then shows no hand adjustment on the result screen.
        /// </summary>
        public const string ResultAdjust = "resultAdjust";

        /// <summary>
        /// Optional (#446): the three crops of the seam drawn again for the hand amount entered on the result screen, before the composite is
        /// made again. It takes two fields (the crop that is asked for, or null, and the number of the preview the screen waits for). An Agent
        /// built without it refuses with <c>UnsupportedOperation</c>, and the app then shows the saved crops only.
        /// </summary>
        public const string ResultPreview = "resultPreview";

        /// <summary>
        /// Optional (#451): whether the Agent will send nothing more to any camera. It takes no field and has no press. An Agent built
        /// without it refuses with <c>UnsupportedOperation</c>, and the app then closes only as it did before the operation existed.
        /// </summary>
        public const string SendsEnded = "readSendsEnded";

        /// <summary>
        /// Optional (#458): whether the saved originals of the result on the screen may be output as they are, which they are, and the name
        /// of the button and the sentence under it. It takes no field and has no press, and it is not a choice of <c>state</c>. An Agent
        /// built without it refuses with <c>UnsupportedOperation</c>, and the app then offers no output of the originals.
        /// </summary>
        public const string ResultOriginals = "resultOriginals";

        /// <summary>
        /// Optional (#463): which body is on the left and which on the right, how each is turned, whether that placement was calibrated, and
        /// whether it may be changed now. It takes no field and has no press of its own. An Agent built without it refuses with
        /// <c>UnsupportedOperation</c>, and the app then shows the cameras in the order of <c>hello</c>.
        /// </summary>
        public const string RigLayout = "rigLayout";
    }

    public static class PressNames
    {
        public const string StartLive = "StartLive";
        public const string StopLive = "StopLive";
        public const string StepPosition = "StepPosition";
        public const string CapturePair = "CapturePair";
        public const string ReturnToAutomatic = "ReturnToAutomatic";
        public const string ReleaseCameraHold = "ReleaseCameraHold";
        public const string ApproveCaptureSettings = "ApproveCaptureSettings";
        public const string AutoFocus = "AutoFocus";
        public const string FocusNear = "FocusNear";
        public const string FocusFar = "FocusFar";

        /// <summary>The estimate button of the development preview: one estimate of the position from the Live View. It carries no value.</summary>
        public const string AutoAdjust = "AutoAdjust";

        /// <summary>Optional and not in <see cref="Required"/>: <c>hello</c> and <c>state</c> do not report it.</summary>
        public const string PrepareRecordingDestination = "PrepareRecordingDestination";

        /// <summary>
        /// Optional (#416) and not in <see cref="Required"/>: one press for every control of the settings screen, with its
        /// <c>action</c>. It names a camera, an item and the place of an entry in a list the Agent sent, never a value.
        /// </summary>
        public const string CameraSettings = "CameraSettings";

        /// <summary>
        /// Optional (#351, #426) and not in <see cref="Required"/>: a click on the picture of one camera moves the AF area. It names the
        /// camera, the frame that was clicked, its size and the clicked pixel, never a position.
        /// </summary>
        public const string MoveAfArea = "MoveAfArea";

        /// <summary>
        /// Optional (#351, #439) and not in <see cref="Required"/>: one press for every action of the one-button recalibration, with
        /// its <c>action</c>. It names an action of a choice the Agent sent and the serials of the answer that was on the screen,
        /// never a value.
        /// </summary>
        public const string Recalibration = "Recalibration";

        /// <summary>
        /// Optional (#351) and not in <see cref="Required"/>: the capture of one camera. It names the camera and the serial of the picture
        /// that was on the screen. It is judged like <see cref="CapturePair"/>, with the same seven refusal codes.
        /// </summary>
        public const string CaptureOne = "CaptureOne";

        /// <summary>
        /// Optional (#442) and not in <see cref="Required"/>: a click on the joined picture moves the AF frames of both cameras. It names
        /// the picture that was clicked (its number, its placement serial and its size) and the clicked pixel, never a camera or a position.
        /// </summary>
        public const string MoveAfAreaJoined = "MoveAfAreaJoined";

        /// <summary>
        /// Optional (#445) and not in <see cref="Required"/>: one press for the four actions of the hand adjustment of the result screen
        /// (a step, back to no hand amount, make the composite again from the saved photos, keep the position as the calibration, #471),
        /// with its <c>action</c>. It names the run and the serial of the answer that was on the screen, and for a step a direction and a
        /// size, never an amount.
        /// </summary>
        public const string AdjustResult = "AdjustResult";

        /// <summary>
        /// Optional (#449) and not in <see cref="Required"/>: the person put the result on the screen away with the retake button. It carries
        /// the run of that result and nothing else. The Agent alone decides whether Live View starts after it; the answer is
        /// <c>PressAccepted</c> only, and what the Agent did is read from <c>state</c>.
        /// </summary>
        public const string DismissResult = "DismissResult";

        /// <summary>
        /// Optional (#463) and not in <see cref="Required"/>: put the left body on the right and the right body on the left. It names the
        /// <c>rigLayoutSerial</c> of the answer that was on the screen and nothing else.
        /// </summary>
        public const string SwapSides = "SwapSides";

        /// <summary>
        /// Optional (#463) and not in <see cref="Required"/>: turn one body by a quarter turn. It names the serial, the body and the direction.
        /// An Agent of stage 1 of #463 has no turn and refuses it with <c>UnknownPress</c>.
        /// </summary>
        public const string TurnCamera = "TurnCamera";

        /// <summary>Optional (#463) and not in <see cref="Required"/>: turn both bodies by a quarter turn. It names the serial and the direction.</summary>
        public const string TurnBoth = "TurnBoth";

        /// <summary>The press table, in the order <c>hello</c> and <c>state</c> report it.</summary>
        public static IReadOnlyList<string> Required { get; } = Array.AsReadOnly(
        [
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
            AutoAdjust,
        ]);
    }

    /// <summary>The directions of a turn of TurnCamera and TurnBoth (#463), in their order. Case matters.</summary>
    public static IReadOnlyList<string> TurnDirectionNames { get; } = Array.AsReadOnly(["clockwise", "counterclockwise"]);

    /// <summary>The codes of the placement presses (#463): the same three for each, and no code is added to the table of <c>hello</c>.</summary>
    public static IReadOnlyList<string> RigLayoutPressCodes { get; } =
        Array.AsReadOnly(["captureRunning", "seenSerialChanged", "settingsWriteHold"]);

    /// <summary>The words before the alias of a heading of the answer to <c>rigLayout</c>: the left body and the right body.</summary>
    public const string LeftHeadingPrefix = "\u5DE6: ";

    public const string RightHeadingPrefix = "\u53F3: ";

    /// <summary>The direction table of <c>hello</c>, in its fixed order. Case matters.</summary>
    public static IReadOnlyList<string> DirectionNames { get; } =
        Array.AsReadOnly(["left", "right", "up", "down", "rotateCcw", "rotateCw"]);

    /// <summary>The size table of <c>hello</c>, in its fixed order. Case matters.</summary>
    public static IReadOnlyList<string> StepSizeNames { get; } = Array.AsReadOnly(["fine", "coarse", "pixel"]);

    public static class ResultCodes
    {
        public const string Hello = "AgentHello";
        public const string State = "AgentState";
        public const string PressAccepted = "PressAccepted";
        public const string LiveFrame = "LiveFrame";
        public const string CompositeFrame = "CompositeFrame";
        public const string RecordingDestinationPreparation = "RecordingDestinationPreparation";
        public const string CameraSettings = "CameraSettings";
        public const string SeamView = "SeamView";
        public const string Calibration = "Calibration";
        public const string AfArea = "AfArea";
        public const string OneCameraCapture = "OneCameraCapture";
        public const string AfAreaJoined = "AfAreaJoined";
        public const string AfAreaMarks = "AfAreaMarks";
        public const string CompositeOverlap = "CompositeOverlap";
        public const string ResultAdjust = "ResultAdjust";
        public const string ResultPreview = "ResultPreview";
        public const string SendsEnded = "SendsEnded";
        public const string ResultOriginals = "ResultOriginals";
        public const string RigLayout = "RigLayout";
    }

    /// <summary>Refusal codes the document defines. Any other code in an answer is a violation.</summary>
    public static class RefusalCodes
    {
        public const string RequestTooLarge = "RequestTooLarge";
        public const string MalformedEnvelope = "MalformedEnvelope";
        public const string UnexpectedField = "UnexpectedField";
        public const string InvalidFieldType = "InvalidFieldType";
        public const string ProtocolRequired = "WpdDualProtocolRequired";
        public const string InvalidRequestId = "InvalidRequestId";
        public const string UnsupportedOperation = "UnsupportedOperation";
        public const string UnknownPress = "UnknownPress";
        public const string InvalidPressId = "InvalidPressId";
        public const string UnknownCameraAlias = "UnknownCameraAlias";
        public const string PressAlreadySeen = "PressAlreadySeen";
        public const string PressIdTableFull = "PressIdTableFull";
        public const string PressNotAllowed = "PressNotAllowed";
        public const string FrameUnavailable = "LiveViewFrameUnavailable";
        public const string FrameTooLarge = "LiveViewFrameTooLarge";
        public const string AgentFailure = "AgentFailure";
        public const string CompositeFrameUnavailable = "CompositeFrameUnavailable";
        public const string CompositeFrameTooLarge = "CompositeFrameTooLarge";
        public const string CameraNotMovable = "CameraNotMovable";
        public const string UnknownDirection = "UnknownDirection";
        public const string UnknownStepSize = "UnknownStepSize";
    }

    /// <summary>
    /// The one fixed sentence of each refusal code. A refusal whose <c>detail</c> is any other sentence (for
    /// example one that repeats a value of the request) is a violation.
    /// </summary>
    public static IReadOnlyDictionary<string, string> RefusalDetails { get; } =
        new Dictionary<string, string>(StringComparer.Ordinal)
        {
            [RefusalCodes.RequestTooLarge] = "the request is larger than the limit",
            [RefusalCodes.MalformedEnvelope] = "the request is not a well-formed protocol JSON object",
            [RefusalCodes.UnexpectedField] = "the payload has a field that is not part of the operation",
            [RefusalCodes.InvalidFieldType] = "a field has a type that is not allowed",
            [RefusalCodes.ProtocolRequired] = "the request is not the WPD dual v3 protocol for this host",
            [RefusalCodes.InvalidRequestId] = "the request id is not a valid request id",
            [RefusalCodes.UnsupportedOperation] = "the operation is not supported",
            [RefusalCodes.UnknownPress] = "the press is not in the press table",
            [RefusalCodes.InvalidPressId] = "the press id is not a valid press id",
            [RefusalCodes.UnknownCameraAlias] = "the camera alias is not a registered alias",
            [RefusalCodes.PressAlreadySeen] = "this press id was already used",
            [RefusalCodes.PressIdTableFull] = "the press id table is full",
            [RefusalCodes.PressNotAllowed] = "the press is not allowed in the current state",
            [RefusalCodes.FrameUnavailable] = "no decoded frame is available for this camera",
            [RefusalCodes.FrameTooLarge] = "the decoded frame is larger than the limit",
            [RefusalCodes.AgentFailure] = "the agent could not handle the request",
            [RefusalCodes.CompositeFrameUnavailable] = "no composite frame is available",
            [RefusalCodes.CompositeFrameTooLarge] = "the composite frame is larger than the limit",
            [RefusalCodes.CameraNotMovable] = "the camera is the reference camera and is not moved",
            [RefusalCodes.UnknownDirection] = "the direction is not in the direction table",
            [RefusalCodes.UnknownStepSize] = "the step size is not in the size table",
        };

    /// <summary>
    /// The codes a <c>PressNotAllowed</c> answer may carry, in the order of <c>hello</c>'s <c>pressRefusals</c>.
    /// </summary>
    public static IReadOnlyList<string> PressNotAllowedCodes { get; } = Array.AsReadOnly(
    [
        "liveNotRunning",
        "liveRunning",
        "captureRunning",
        "seenSerialChanged",
        "compositeNotReady",
        "cameraHold",
        "holdRecordUnreadable",
        "settingsWriteHold",
        "settingsMismatch",
        "settingsSerialChanged",
        "noSettingsToApprove",
        "holdChanged",
        "holdNotFound",
        "holdMoveFailed",
        "noManualPosition",
        "focusUnavailable",
        "autoAdjustUnavailable",
    ]);

    private static readonly IReadOnlyList<string> FocusCodes =
        Array.AsReadOnly(["liveNotRunning", "captureRunning", "settingsWriteHold", "focusUnavailable"]);

    // The codes of the pair capture. The Recalibration press is refused with the same seven (#351, #439).
    private static readonly IReadOnlyList<string> CapturePairCodes = Array.AsReadOnly(
    [
        "liveNotRunning",
        "captureRunning",
        "seenSerialChanged",
        "compositeNotReady",
        "cameraHold",
        "holdRecordUnreadable",
        "settingsWriteHold",
    ]);

    /// <summary>The codes each press may be refused with. A code that is not in its press's row is a violation.</summary>
    public static IReadOnlyDictionary<string, IReadOnlyList<string>> PressCodes { get; } =
        new Dictionary<string, IReadOnlyList<string>>(StringComparer.Ordinal)
        {
            [PressNames.AutoFocus] = FocusCodes,
            [PressNames.FocusNear] = FocusCodes,
            [PressNames.FocusFar] = FocusCodes,
            [PressNames.StartLive] = Array.AsReadOnly(["liveRunning", "captureRunning"]),
            [PressNames.StopLive] = Array.AsReadOnly(["liveNotRunning"]),
            [PressNames.StepPosition] = Array.AsReadOnly(["liveNotRunning", "captureRunning"]),
            [PressNames.CapturePair] = CapturePairCodes,
            [PressNames.ReturnToAutomatic] = Array.AsReadOnly(["liveNotRunning", "captureRunning", "noManualPosition"]),
            [PressNames.AutoAdjust] = Array.AsReadOnly(["liveNotRunning", "captureRunning", "autoAdjustUnavailable"]),
            [PressNames.ReleaseCameraHold] = Array.AsReadOnly(
            [
                "liveRunning",
                "captureRunning",
                "holdRecordUnreadable",
                "holdChanged",
                "holdNotFound",
                "holdMoveFailed",
            ]),
            [PressNames.ApproveCaptureSettings] = Array.AsReadOnly(
            [
                "captureRunning",
                "settingsMismatch",
                "settingsSerialChanged",
                "noSettingsToApprove",
            ]),
            [PressNames.Recalibration] = CapturePairCodes,

            // The AF area move is refused with the codes of the focus presses (#351, #426).
            [PressNames.MoveAfArea] = FocusCodes,

            // The AF frame move from the joined picture is refused with the codes of the focus presses (#442).
            [PressNames.MoveAfAreaJoined] = FocusCodes,

            // The capture of one camera is judged like the pair capture and refused with the same seven codes (#351).
            [PressNames.CaptureOne] = CapturePairCodes,

            // The hand adjustment of the result screen is refused with three of the codes that exist (#445).
            [PressNames.AdjustResult] = Array.AsReadOnly(["captureRunning", "seenSerialChanged", "compositeNotReady"]),

            // The put-away of the result screen (#449) is never refused with PressNotAllowed, so it has no row here.

            // The presses of the placement of the two bodies (#463) are refused with three of the codes that exist.
            [PressNames.SwapSides] = RigLayoutPressCodes,
            [PressNames.TurnCamera] = RigLayoutPressCodes,
            [PressNames.TurnBoth] = RigLayoutPressCodes,
        };

    // ---- the camera settings (optional, #416) ----

    /// <summary>The codes a <c>CameraSettings</c> press may be refused with. Not in <see cref="PressCodes"/>, whose rows are the fixed table's.</summary>
    public static IReadOnlyList<string> CameraSettingsPressCodes { get; } =
        Array.AsReadOnly(["liveRunning", "captureRunning", "seenSerialChanged", "settingsWriteHold"]);

    public static IReadOnlyList<string> CameraSettingsActions { get; } = Array.AsReadOnly(
    [
        "openPanel",
        "closePanel",
        "pick",
        "pickSameAsA",
        "cancelPicks",
        "planPicks",
        "copyAToB",
        "confirmWrite",
        "discardPlan",
        "reread",
    ]);

    /// <summary>The five items whose value may be picked.</summary>
    public static IReadOnlyList<string> CameraSettingsItems { get; } =
        Array.AsReadOnly(["iso", "shutterSpeed", "aperture", "whiteBalance", "metering"]);

    /// <summary>The rows of the panel, top to bottom: the two that are only read, then the five that may be picked.</summary>
    public static IReadOnlyList<string> CameraSettingsRowItems { get; } = Array.AsReadOnly(
        ["exposureMode", "isoAuto", "iso", "shutterSpeed", "aperture", "whiteBalance", "metering"]);

    public static IReadOnlyList<string> CameraSettingsSteps { get; } = Array.AsReadOnly(
        ["idle", "readingForPlan", "confirming", "writing", "rereading", "readingForPanel", "readingForChosen"]);

    /// <summary>The eight buttons, in the order the Agent lists them. Each sends the action of its own name.</summary>
    public static IReadOnlyList<string> CameraSettingsControls { get; } = Array.AsReadOnly(
        ["openPanel", "closePanel", "cancelPicks", "planPicks", "copyAToB", "reread", "confirmWrite", "discardPlan"]);

    /// <summary>The marks of the difference column: the same, not the same (U+2260), not readable.</summary>
    public static IReadOnlyList<string> CameraSettingsDifferences { get; } = Array.AsReadOnly(["=", "≠", "?"]);

    /// <summary>The place of an entry in a list: the most values a camera lists (1,024) and the entry of a value that cannot be picked.</summary>
    public const int MaximumCameraSettingsEntry = 1024;

    public const int MaximumCameraSettingsEntries = MaximumCameraSettingsEntry + 1;

    /// <summary>The lines of a confirmation or a result of the settings screen (provisional).</summary>
    public const int MaximumCameraSettingsViewLines = 32;

    // ---- the seam view (optional, #351, #418) ----

    /// <summary>The slots of the three crops, top to bottom, in the order of the crops of the answer.</summary>
    public static IReadOnlyList<string> SeamCropSlots { get; } = Array.AsReadOnly(["top", "middle", "bottom"]);

    /// <summary>The number of crops an available seam carries.</summary>
    public const int SeamViewCropCount = 3;

    /// <summary>
    /// The largest side of a saved picture, a crop or a cell: the limit of a JPEG's own size field (provisional: the saved composite
    /// is the full-resolution one, so <see cref="MaximumCompositeFrameDimension"/> of the live composite does not apply).
    /// </summary>
    public const int MaximumSeamViewDimension = 65535;

    // ---- wire names of the closed sets. The order is the order of the matching enum. ----

    public static IReadOnlyList<string> CompositeStatuses { get; } = Array.AsReadOnly(["unavailable", "drawn", "notBuilt"]);

    /// <summary>The two positions from the Live View estimate follow the first four, in the spelling of the report.</summary>
    public static IReadOnlyList<string> PlacementSources { get; } =
        Array.AsReadOnly(["none", "fixed-condition", "manual", "after-capture", "auto-start", "auto-button"]);

    public static IReadOnlyList<string> LevelMarks { get; } = Array.AsReadOnly(["none", "collecting", "bodyUnverified"]);

    public static IReadOnlyList<string> PhotoTiltStates { get; } =
        Array.AsReadOnly(["parallel", "tilted", "beyond", "none", "refused"]);

    /// <summary>
    /// The figure of a photo tilt mark. The arrow names go round clockwise from up. The four that the samples do
    /// not use (down-right, down-left, left, up-left) follow the same pattern as the ones they do use.
    /// </summary>
    public static IReadOnlyList<string> PhotoTiltFigures { get; } = Array.AsReadOnly(
    [
        "none",
        "dot",
        "arrowUp",
        "arrowUpRight",
        "arrowRight",
        "arrowDownRight",
        "arrowDown",
        "arrowDownLeft",
        "arrowLeft",
        "arrowUpLeft",
    ]);

    public static IReadOnlyList<string> CaptureStatuses { get; } =
        Array.AsReadOnly(["none", "stoppingLive", "capturing", "composing", "ended"]);

    public static IReadOnlyList<string> ResultKinds { get; } = Array.AsReadOnly(["composite", "originalsOnly", "none"]);

    public static IReadOnlyList<string> CameraSides { get; } =
        Array.AsReadOnly(["notSent", "complete", "deadline", "failed", "uncertain"]);

    public static IReadOnlyList<string> Choices { get; } = Array.AsReadOnly(["retake", "output", "calibrate"]);

    public static IReadOnlyList<string> ImageRoles { get; } = Array.AsReadOnly(["composite", "original"]);

    public static IReadOnlyList<string> WarningCodes { get; } = Array.AsReadOnly(
    [
        "seam-displacement",
        "seam-dx-unmeasured",
        "seam-unmeasurable",
        "placement-unverified",
        "placement-mismatch",
        "gate-configuration",
        "gate-not-run",
        "geometry-level",
        "time-budget",
        "capture-deadline",
        "camera-position",
        "camera-rotation",
        "camera-tilt",
        "camera-height",
        "surface-height",
        "surface-tilt",
        "output-edge-uncovered",
        "seam-lift",
        "seam-lift-limit",
        "fold-near-seam",
        "gutter-in-band",
        "seam-wide-search",
        "position-by-hand",
        "position-from-live",
        "estimate-beyond-envelope",
        "seam-unused-rows-beyond",
    ]);

    /// <summary>The limit of warnings in one result: one per code, since a code is not listed twice.</summary>
    public static int MaximumWarnings => WarningCodes.Count;

    public static IReadOnlyList<string> PhotoCorrectionCodes { get; } = Array.AsReadOnly(
    [
        "not-given",
        "kept-not-enabled",
        "kept-by-hand",
        "kept-estimate-not-verified",
        "kept-beyond-range",
        "kept-difference-within-band",
        "kept-gate-unmeasured",
        "kept-gate-within-line",
        "kept-time-budget",
        "kept-remade-unmeasured",
        "kept-no-improvement",
        "corrected",
    ]);

    public static IReadOnlyList<string> Decisions { get; } = Array.AsReadOnly(["none", "accepted", "acceptedWithWarnings"]);

    public static IReadOnlyList<string> SettingsStatuses { get; } =
        Array.AsReadOnly(["unread", "notApproved", "approved", "mismatch"]);

    public static IReadOnlyList<string> HoldKinds { get; } = Array.AsReadOnly(
        ["powerCycle", "cardCheck", "recordsMissing", "registrationChanged", "unknownRecord"]);

    /// <summary>The kinds of a hold that belongs to no camera (<c>alias</c> is null).</summary>
    public static IReadOnlyList<string> GroupHoldKinds { get; } =
        Array.AsReadOnly(["recordsMissing", "registrationChanged", "unknownRecord"]);

    public static IReadOnlyList<string> HoldCauses { get; } = Array.AsReadOnly(
    [
        "inFlight",
        "importIncomplete",
        "shutterUncertain",
        "objectAfterFailure",
        "objectAtPreflight",
        "cardImage",
        "recordUnreadable",
    ]);
}

/// <summary>The presses of stage 3. The eleven presses of the table are in the order of the <c>hello</c> table.</summary>
public enum WpdV3Press
{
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
    AutoAdjust,

    // Not in the hello table; it stays after the eleven presses of the table.
    PrepareRecordingDestination,

    // Optional (#416), not in the hello table either.
    CameraSettings,

    // Optional (#351, #439), not in the hello table either.
    Recalibration,

    // Optional (#351, #426), not in the hello table either.
    MoveAfArea,

    // Optional (#351), not in the hello table either.
    CaptureOne,

    // Optional (#442), not in the hello table either.
    MoveAfAreaJoined,

    // Optional (#445), not in the hello table either.
    AdjustResult,

    // Optional (#449), not in the hello table either.
    DismissResult,

    // Optional (#463), not in the hello table either. Last, so that the numbers of the presses before them do not move.
    SwapSides,
    TurnCamera,
    TurnBoth,
}

public enum WpdV3CameraSettingsAction
{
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
}

public enum WpdV3CameraSettingsItem
{
    Iso,
    ShutterSpeed,
    Aperture,
    WhiteBalance,
    Metering,
}

public enum WpdV3CameraSettingsRowItem
{
    ExposureMode,
    IsoAuto,
    Iso,
    ShutterSpeed,
    Aperture,
    WhiteBalance,
    Metering,
}

public enum WpdV3CameraSettingsStep
{
    Idle,
    ReadingForPlan,
    Confirming,
    Writing,
    Rereading,
    ReadingForPanel,
    ReadingForChosen,
}

public enum WpdV3CameraSettingsControl
{
    OpenPanel,
    ClosePanel,
    CancelPicks,
    PlanPicks,
    CopyAToB,
    Reread,
    ConfirmWrite,
    DiscardPlan,
}

/// <summary>The slot of a crop of the seam view: the rows of the saved picture it is cut from. The enum keeps the order of the wire names.</summary>
public enum WpdV3SeamCropSlot
{
    Top,
    Middle,
    Bottom,
}

public enum WpdV3RecordingDestinationPreparationStatus
{
    Idle,
    Running,
    Finished,
}

/// <summary>The direction table of <c>hello</c>, in its order.</summary>
public enum WpdV3StepDirection
{
    Left,
    Right,
    Up,
    Down,
    RotateCcw,
    RotateCw,
}

/// <summary>The size table of <c>hello</c>, in its order. The client never sends an amount.</summary>
public enum WpdV3StepSize
{
    Fine,
    Coarse,
    Pixel,
}

public enum WpdV3CompositeStatus
{
    /// <summary>No composite picture can be shown.</summary>
    Unavailable,

    /// <summary>The picture of the current placement exists (it may still be waiting to be redrawn).</summary>
    Drawn,

    /// <summary>The current placement could not be drawn; the picture before it is still the newest.</summary>
    NotBuilt,
}

public enum WpdV3PlacementSource
{
    None,
    FixedCondition,
    Manual,
    AfterCapture,

    /// <summary>Estimated from the Live View when the live started.</summary>
    AutoStart,

    /// <summary>Estimated from the Live View when the estimate button (AutoAdjust) was pressed.</summary>
    AutoButton,
}

public enum WpdV3LevelMark
{
    None,
    Collecting,
    BodyUnverified,
}

public enum WpdV3PhotoTiltState
{
    Parallel,
    Tilted,
    Beyond,
    None,
    Refused,
}

public enum WpdV3PhotoTiltFigure
{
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
}

public enum WpdV3CaptureStatus
{
    None,
    StoppingLive,
    Capturing,
    Composing,
    Ended,
}

public enum WpdV3ResultKind
{
    Composite,
    OriginalsOnly,
    None,
}

/// <summary>How the camera side of a capture ended. It is not the result of the composite and has no word for success of the whole.</summary>
public enum WpdV3CameraSide
{
    NotSent,
    Complete,
    Deadline,
    Failed,
    Uncertain,
}

public enum WpdV3Choice
{
    Retake,
    Output,
    Calibrate,
}

public enum WpdV3ImageRole
{
    Composite,
    Original,
}

public enum WpdV3HoldKind
{
    PowerCycle,
    CardCheck,
    RecordsMissing,
    RegistrationChanged,
    UnknownRecord,
}

public enum WpdV3HoldCause
{
    InFlight,
    ImportIncomplete,
    ShutterUncertain,
    ObjectAfterFailure,
    ObjectAtPreflight,
    CardImage,
    RecordUnreadable,
}

public enum WpdV3SettingsStatus
{
    Unread,
    NotApproved,
    Approved,
    Mismatch,
}

/// <summary>
/// A typed refusal from the Agent. It is an answer the Agent chose to give, not a violation. A
/// <c>PressNotAllowed</c> refusal carries the <see cref="Code"/> of the reason and the <see cref="Text"/> that the
/// Agent's <c>hello</c> table holds for that code; this client does not write a sentence of its own.
/// </summary>
public sealed record WpdV3Refusal
{
    public required string ResultCode { get; init; }

    /// <summary>Fixed English sentence for the code. Never echoes the request.</summary>
    public required string Detail { get; init; }

    /// <summary><c>PressNotAllowed</c> only: the reason code of the press that was refused. Null for every other refusal.</summary>
    public string? Code { get; init; }

    /// <summary><c>PressNotAllowed</c> only: the sentence of <c>hello</c>'s <c>pressRefusals</c> for <see cref="Code"/>, shown as it is.</summary>
    public string? Text { get; init; }
}

/// <summary>Success value or a typed refusal. Exactly one is present.</summary>
public sealed record WpdV3Reply<T> where T : class
{
    private WpdV3Reply(T? value, WpdV3Refusal? refusal)
    {
        Value = value;
        Refusal = refusal;
    }

    public T? Value { get; }

    public WpdV3Refusal? Refusal { get; }

    public bool Succeeded => Value is not null;

    public static WpdV3Reply<T> Accepted(T value) => new(value, null);

    public static WpdV3Reply<T> Refused(WpdV3Refusal refusal) => new(null, refusal);
}

/// <summary>
/// A camera that may be moved: its alias (what is sent) and the position word the screen shows. It is carried by
/// <c>state</c>, not by <c>hello</c>, because the word follows the condition.
/// </summary>
public sealed record WpdV3StepCamera
{
    public required string Alias { get; init; }

    /// <summary>The Agent's own words ("the video on the right"). Never names an alias. Shown as it is.</summary>
    public required string Text { get; init; }
}

public sealed record WpdV3StepSizeText
{
    public required WpdV3StepSize Size { get; init; }

    /// <summary>The amount of the step as a sentence. The client never sends an amount.</summary>
    public required string Text { get; init; }
}

/// <summary>One row of the table that gives the sentence of each refusal code.</summary>
public sealed record WpdV3PressRefusalText
{
    public required string Code { get; init; }

    /// <summary>Written by the Agent, shown as it is, never changed or made from the code by the client.</summary>
    public required string Text { get; init; }
}

public sealed record WpdV3HelloResult
{
    public required int Stage { get; init; }

    /// <summary>Registered camera aliases, 1 to 8, no duplicates. The first is the reference camera.</summary>
    public required IReadOnlyList<string> Cameras { get; init; }

    public required IReadOnlyList<string> Presses { get; init; }

    /// <summary>The aliases of the cameras that may be moved: <see cref="Cameras"/> without its first alias, in the same order.</summary>
    public required IReadOnlyList<string> MovableCameras { get; init; }

    public required IReadOnlyList<WpdV3StepSizeText> Sizes { get; init; }

    /// <summary>One sentence for each code of <see cref="WpdCameraAgentProtocolV3.PressNotAllowedCodes"/>, in the same order.</summary>
    public required IReadOnlyList<WpdV3PressRefusalText> PressRefusals { get; init; }
}

public sealed record WpdV3PressStatus
{
    public required WpdV3Press Press { get; init; }
    public required bool Allowed { get; init; }

    /// <summary>Non-empty exactly when <see cref="Allowed"/> is false.</summary>
    public required string Reason { get; init; }
}

public sealed record WpdV3Row
{
    /// <summary>1 to 32 ASCII letters. An open set: a kind this client does not know is shown as it is.</summary>
    public required string Kind { get; init; }

    public required string Text { get; init; }
}

public sealed record WpdV3Composite
{
    public required WpdV3CompositeStatus Status { get; init; }

    /// <summary>Always true. There is no way to take the "unconfirmed" mark off.</summary>
    public required bool Unconfirmed { get; init; }

    /// <summary>0 exactly when <see cref="Status"/> is Unavailable.</summary>
    public required int FrameNumber { get; init; }

    /// <summary>1 to 16 rows; the first is the "unconfirmed" row; no kind twice. Shown in this order, as they are.</summary>
    public required IReadOnlyList<WpdV3Row> Rows { get; init; }
}

public sealed record WpdV3Placement
{
    public required WpdV3PlacementSource Source { get; init; }

    /// <summary>0 while the source is None.</summary>
    public required int Serial { get; init; }
}

public sealed record WpdV3PhotoTilt
{
    public required WpdV3PhotoTiltState State { get; init; }
    public required WpdV3PhotoTiltFigure Figure { get; init; }

    /// <summary>Set after a photo was taken, when the body said it is near level. Not set by the passing of time.</summary>
    public required bool Old { get; init; }

    /// <summary>0 to 2 sentences. Empty exactly when <see cref="State"/> is None. Shown as they are.</summary>
    public required IReadOnlyList<string> Text { get; init; }
}

public sealed record WpdV3LevelEntry
{
    public required string Alias { get; init; }

    /// <summary>
    /// The Agent's own words for where the camera is ("the camera on the left"), made from the condition's camera
    /// order. Never empty, never names an alias, and not part of <see cref="Text"/>. Shown as the heading of the row.
    /// </summary>
    public required string Position { get; init; }

    public required WpdV3LevelMark Mark { get; init; }
    public required string Text { get; init; }
    public required WpdV3PhotoTilt PhotoTilt { get; init; }
}

/// <summary>The Agent's answer to whether a pair capture is allowed now. The same as the <c>CapturePair</c> row of the presses.</summary>
public sealed record WpdV3CaptureAllowed
{
    public required bool Allowed { get; init; }

    /// <summary>Empty exactly when <see cref="Allowed"/> is true; otherwise a code of the <c>CapturePair</c> row of the code table.</summary>
    public required string Code { get; init; }

    public required string Reason { get; init; }
}

public sealed record WpdV3Warning
{
    public required string Code { get; init; }
    public required string Text { get; init; }
}

public sealed record WpdV3Gate
{
    /// <summary>Null when the gate could not measure a largest value.</summary>
    public required double? MaxPx { get; init; }

    public required double LinePx { get; init; }
}

public sealed record WpdV3Tolerance
{
    public required double Px { get; init; }

    /// <summary>1 to 32 letters and hyphens. Shown to the person as the source of the tolerance; this client does not map it.</summary>
    public required string Source { get; init; }
}

/// <summary>The source of the confirmation record. The names of its fields are not final in the document.</summary>
public sealed record WpdV3Record
{
    public required string Decision { get; init; }

    /// <summary>Null unless the result is a composite.</summary>
    public required WpdV3Gate? Gate { get; init; }

    /// <summary>Null unless the result is a composite.</summary>
    public required WpdV3Tolerance? Tolerance { get; init; }

    /// <summary>A code or empty.</summary>
    public required string LastResort { get; init; }

    public required string PhotoCorrection { get; init; }
    public required bool PastDeadline { get; init; }
    public required bool OverLine { get; init; }
}

public sealed record WpdV3Image
{
    public required WpdV3ImageRole Role { get; init; }

    /// <summary>Null for the composite, the camera for an original.</summary>
    public required string? CameraAlias { get; init; }

    /// <summary>64 hex digits. Never written to a log or shown in a technical information window.</summary>
    public required string Sha256 { get; init; }

    public required int Bytes { get; init; }
}

public sealed record WpdV3CaptureResult
{
    /// <summary><c>run-&lt;digits&gt;-&lt;digits&gt;</c>. Never written to a log or shown in a technical information window.</summary>
    public required string RunId { get; init; }

    public required WpdV3ResultKind Kind { get; init; }
    public required WpdV3CameraSide CameraSide { get; init; }
    public required IReadOnlyList<WpdV3Row> Rows { get; init; }
    public required IReadOnlyList<WpdV3Choice> Choices { get; init; }
    public required IReadOnlyList<WpdV3Warning> Warnings { get; init; }
    public required WpdV3Record Record { get; init; }
    public required IReadOnlyList<WpdV3Image> Images { get; init; }

    /// <summary>The seam column of a composite; null for any other result.</summary>
    public required int? SeamColumn { get; init; }

    /// <summary>
    /// The camera of a capture of one camera (#351), null for any other result. Such a result is not a composite, offers the retake
    /// choice only, and holds the original of that camera when it was saved (kind originalsOnly) and no image when it was not (kind none).
    /// </summary>
    public string? OneCamera { get; init; }

    /// <summary>
    /// The version of a composite made again from the saved photos (#445): 2 to 999. Null for the capture's own composite (version 1) and
    /// for every other result. Never together with <see cref="OneCamera"/>, and only for a composite.
    /// </summary>
    public int? Revision { get; init; }
}

public sealed record WpdV3Capture
{
    public required WpdV3CaptureStatus Status { get; init; }
    public required IReadOnlyList<WpdV3Row> Rows { get; init; }
    public required WpdV3CaptureAllowed Allowed { get; init; }

    /// <summary>Not null exactly when <see cref="Status"/> is Ended.</summary>
    public required WpdV3CaptureResult? Result { get; init; }
}

public sealed record WpdV3Confirm
{
    public required string Text { get; init; }
    public required string Accept { get; init; }
    public required string Cancel { get; init; }
}

/// <summary>A record that stops the capture. The Agent holds it; the app shows it and never sets or clears one itself.</summary>
public sealed record WpdV3Hold
{
    /// <summary>The camera the hold belongs to; null for a hold of the group of all cameras.</summary>
    public required string? Alias { get; init; }

    public required WpdV3HoldKind Kind { get; init; }

    /// <summary>Null exactly when <see cref="Alias"/> is null.</summary>
    public required WpdV3HoldCause? Cause { get; init; }

    /// <summary>1 to 2,147,483,647. A token without meaning; it is what a release names.</summary>
    public required int HoldSerial { get; init; }

    /// <summary>The rows of the setup screen.</summary>
    public required IReadOnlyList<WpdV3Row> Rows { get; init; }

    /// <summary>The rows of the result screen.</summary>
    public required IReadOnlyList<WpdV3Row> ResultRows { get; init; }

    public required string Action { get; init; }
    public required WpdV3Confirm Confirm { get; init; }
}

public sealed record WpdV3Settings
{
    public required WpdV3SettingsStatus Status { get; init; }

    /// <summary>0 exactly when <see cref="Status"/> is Unread; otherwise 1 to 2,147,483,647.</summary>
    public required int SettingsSerial { get; init; }

    public required IReadOnlyList<WpdV3Row> Rows { get; init; }
    public required string Action { get; init; }
    public required WpdV3Confirm Confirm { get; init; }
}

public enum WpdV3FocusStatus { Idle, Running, Completed, Refused, Uncertain }

public sealed record WpdV3FocusRow(string Alias, WpdV3PressStatus AutoFocus, WpdV3PressStatus Near,
    WpdV3PressStatus Far, WpdV3FocusStatus Status, string Text);

public sealed record WpdV3StateResult
{
    public required IReadOnlyList<WpdV3FocusRow> Focus { get; init; }
    public required IReadOnlyList<WpdCameraStatus> Cameras { get; init; }
    public required IReadOnlyList<WpdV3PressStatus> Presses { get; init; }
    public required WpdV3Composite Composite { get; init; }
    public required WpdV3Placement Placement { get; init; }
    public required IReadOnlyList<WpdV3LevelEntry> Level { get; init; }

    /// <summary>
    /// The movable cameras with the words for them: the cameras of the accepted <c>hello</c> without the first, in
    /// the same order.
    /// </summary>
    public required IReadOnlyList<WpdV3StepCamera> StepCameras { get; init; }

    public required WpdV3Capture Capture { get; init; }
    public required IReadOnlyList<WpdV3Hold> Holds { get; init; }

    /// <summary>False when the place of the holds could not be read; then <see cref="Holds"/> is empty.</summary>
    public required bool HoldsReadable { get; init; }

    public required WpdV3Settings Settings { get; init; }
}

/// <summary>
/// The Agent took the press and entered its procedure (or, as the expected value of a read, the press that was
/// sent). This does not say that anything changed; the next <c>state</c> does.
/// </summary>
public sealed record WpdV3PressResult
{
    public required WpdV3Press Press { get; init; }
    public required string PressId { get; init; }

    /// <summary>StepPosition, the focus presses and CaptureOne: the camera.</summary>
    public string? CameraAlias { get; init; }

    /// <summary>StepPosition only.</summary>
    public WpdV3StepDirection? Direction { get; init; }

    /// <summary>StepPosition only.</summary>
    public WpdV3StepSize? Size { get; init; }

    /// <summary>StepPosition, CapturePair, CaptureOne, ReturnToAutomatic and AutoAdjust: the placement serial of the picture that was on the screen.</summary>
    public int? SeenSerial { get; init; }

    /// <summary>ReleaseCameraHold only: the <c>holdSerial</c> of the hold that was on the screen.</summary>
    public int? SeenHoldSerial { get; init; }

    /// <summary>ApproveCaptureSettings only: the <c>settingsSerial</c> of the settings that were on the screen.</summary>
    public int? SeenSettingsSerial { get; init; }

    /// <summary>CameraSettings only: which control was pressed and what it names. It carries no value of a setting.</summary>
    public WpdV3CameraSettingsPress? CameraSettings { get; init; }

    /// <summary>Recalibration only: which action was pressed and the serials of the answer that was on the screen.</summary>
    public WpdV3RecalibrationPress? Recalibration { get; init; }

    /// <summary>MoveAfArea only: the camera, the frame that was clicked, its size and the clicked pixel.</summary>
    public WpdV3AfAreaPress? AfArea { get; init; }

    /// <summary>MoveAfAreaJoined only: the joined picture that was clicked (number, placement serial, size) and the clicked pixel.</summary>
    public WpdV3AfAreaJoinedPress? AfAreaJoined { get; init; }

    /// <summary>AdjustResult only: the action, the run and the serial that were on the screen.</summary>
    public WpdV3AdjustResultPress? AdjustResult { get; init; }

    /// <summary>DismissResult only: the run of the result that was put away.</summary>
    public WpdV3DismissResultPress? DismissResult { get; init; }

    /// <summary>SwapSides only: the serial of the placement answer that was on the screen.</summary>
    public WpdV3SwapSidesPress? SwapSides { get; init; }

    /// <summary>TurnCamera only: the serial that was on the screen, the body and the direction.</summary>
    public WpdV3TurnCameraPress? TurnCamera { get; init; }

    /// <summary>TurnBoth only: the serial that was on the screen and the direction.</summary>
    public WpdV3TurnBothPress? TurnBoth { get; init; }
}

/// <summary>
/// A press of the settings screen (#416): the action of the control and, for that action only, the camera, the item, the
/// place of the entry in the list the Agent sent, and the serial of the panel or of the confirmation that was on the screen.
/// There is no field for a value: the Agent takes the value back from its own read of the camera. Made by
/// <see cref="WpdCameraSettingsPresses"/>; the codec refuses one whose fields are not exactly those of its action.
/// </summary>
public sealed record WpdV3CameraSettingsPress
{
    public required WpdV3CameraSettingsAction Action { get; init; }

    /// <summary>Pick only.</summary>
    public string? CameraAlias { get; init; }

    /// <summary>Pick and PickSameAsA only.</summary>
    public WpdV3CameraSettingsItem? Item { get; init; }

    /// <summary>Pick only: the place of the entry in the cell's list (0 to 1,024).</summary>
    public int? Entry { get; init; }

    /// <summary>Pick, PickSameAsA, CancelPicks and PlanPicks: the serial of the panel that was on the screen.</summary>
    public int? SeenPanelSerial { get; init; }

    /// <summary>ConfirmWrite and DiscardPlan: the serial of the confirmation that was on the screen.</summary>
    public int? SeenViewSerial { get; init; }
}

/// <summary>The presses of the settings screen, one call per action, each with exactly the fields of its action.</summary>
public static class WpdCameraSettingsPresses
{
    public static WpdV3CameraSettingsPress OpenPanel() => new() { Action = WpdV3CameraSettingsAction.OpenPanel };

    public static WpdV3CameraSettingsPress ClosePanel() => new() { Action = WpdV3CameraSettingsAction.ClosePanel };

    public static WpdV3CameraSettingsPress CopyAToB() => new() { Action = WpdV3CameraSettingsAction.CopyAToB };

    public static WpdV3CameraSettingsPress Reread() => new() { Action = WpdV3CameraSettingsAction.Reread };

    /// <summary>A pick: the entry is the place in the list of the cell the Agent sent, never a value.</summary>
    public static WpdV3CameraSettingsPress Pick(string cameraAlias, WpdV3CameraSettingsItem item, int entry, int seenPanelSerial) => new()
    {
        Action = WpdV3CameraSettingsAction.Pick,
        CameraAlias = cameraAlias,
        Item = item,
        Entry = entry,
        SeenPanelSerial = seenPanelSerial,
    };

    public static WpdV3CameraSettingsPress PickSameAsA(WpdV3CameraSettingsItem item, int seenPanelSerial) => new()
    {
        Action = WpdV3CameraSettingsAction.PickSameAsA,
        Item = item,
        SeenPanelSerial = seenPanelSerial,
    };

    public static WpdV3CameraSettingsPress CancelPicks(int seenPanelSerial) =>
        new() { Action = WpdV3CameraSettingsAction.CancelPicks, SeenPanelSerial = seenPanelSerial };

    public static WpdV3CameraSettingsPress PlanPicks(int seenPanelSerial) =>
        new() { Action = WpdV3CameraSettingsAction.PlanPicks, SeenPanelSerial = seenPanelSerial };

    public static WpdV3CameraSettingsPress ConfirmWrite(int seenViewSerial) =>
        new() { Action = WpdV3CameraSettingsAction.ConfirmWrite, SeenViewSerial = seenViewSerial };

    public static WpdV3CameraSettingsPress DiscardPlan(int seenViewSerial) =>
        new() { Action = WpdV3CameraSettingsAction.DiscardPlan, SeenViewSerial = seenViewSerial };

    /// <summary>The press of one of the eight buttons of a state: the action of its name, with the serial of the state it needs.</summary>
    public static WpdV3CameraSettingsPress Of(WpdV3CameraSettingsControl control, WpdV3CameraSettings state)
    {
        ArgumentNullException.ThrowIfNull(state);
        var panel = state.Panel?.Serial ?? 0;
        var view = state.View?.Serial ?? 0;
        return control switch
        {
            WpdV3CameraSettingsControl.OpenPanel => OpenPanel(),
            WpdV3CameraSettingsControl.ClosePanel => ClosePanel(),
            WpdV3CameraSettingsControl.CancelPicks => CancelPicks(panel),
            WpdV3CameraSettingsControl.PlanPicks => PlanPicks(panel),
            WpdV3CameraSettingsControl.CopyAToB => CopyAToB(),
            WpdV3CameraSettingsControl.Reread => Reread(),
            WpdV3CameraSettingsControl.ConfirmWrite => ConfirmWrite(view),
            WpdV3CameraSettingsControl.DiscardPlan => DiscardPlan(view),
            _ => throw new ArgumentOutOfRangeException(nameof(control)),
        };
    }
}

/// <summary>Whether a control of the settings screen stands and whether it may be pressed (the app enables it only when both hold).</summary>
public sealed record WpdV3ControlState
{
    public required bool Shown { get; init; }
    public required bool Enabled { get; init; }
}

public sealed record WpdV3CameraSettingsButton
{
    public required WpdV3CameraSettingsControl Control { get; init; }

    /// <summary>The Agent's name of the button now (the write button names the number of picks). Shown as it is.</summary>
    public required string Label { get; init; }

    public required WpdV3ControlState State { get; init; }
}

/// <summary>An entry of a drop-down. One that is not pickable stands for an unread cell or a value the app cannot set again.</summary>
public sealed record WpdV3CameraSettingsEntry
{
    public required string Label { get; init; }
    public required bool Pickable { get; init; }
}

public sealed record WpdV3CameraSettingsCell
{
    public required string Alias { get; init; }

    /// <summary>A row that is only read: its value as the Agent words it. Empty in a row that may be picked.</summary>
    public required string Value { get; init; }

    /// <summary>Why the cell cannot be picked, or that a change is planned. May be empty.</summary>
    public required string Note { get; init; }

    /// <summary>The drop-down of a row that may be picked; empty in a row that is only read.</summary>
    public required IReadOnlyList<WpdV3CameraSettingsEntry> Entries { get; init; }

    /// <summary>The entry the drop-down shows; null when none stands for what is shown.</summary>
    public int? Selected { get; init; }

    /// <summary>The drop-down's state; null in a row that is only read.</summary>
    public WpdV3ControlState? Pick { get; init; }
}

public sealed record WpdV3CameraSettingsSameAsA
{
    public required string Label { get; init; }
    public required WpdV3ControlState State { get; init; }
}

public sealed record WpdV3CameraSettingsRow
{
    public required WpdV3CameraSettingsRowItem Item { get; init; }
    public required string Label { get; init; }

    /// <summary>The mark of the difference column, as the Agent writes it (one of <see cref="WpdCameraAgentProtocolV3.CameraSettingsDifferences"/>).</summary>
    public required string Difference { get; init; }

    /// <summary>One cell per registered camera, in the order of <c>hello</c>.</summary>
    public required IReadOnlyList<WpdV3CameraSettingsCell> Cameras { get; init; }

    /// <summary>"B to A" of a row that may be picked; null in a row that is only read.</summary>
    public WpdV3CameraSettingsSameAsA? SameAsA { get; init; }
}

public sealed record WpdV3CameraSettingsPanel
{
    /// <summary>A pick or a draft press names it; it changes when the panel's values are read again.</summary>
    public required int Serial { get; init; }

    /// <summary>The cameras were written after the values were read: they are old until the settings are read again.</summary>
    public required bool Stale { get; init; }

    public required string Title { get; init; }
    public required IReadOnlyList<string> Headers { get; init; }
    public required IReadOnlyList<WpdV3CameraSettingsRow> Rows { get; init; }
    public required string Summary { get; init; }
}

public sealed record WpdV3CameraSettingsView
{
    /// <summary>The confirm and the discard name it.</summary>
    public required int Serial { get; init; }

    public required string Title { get; init; }
    public required IReadOnlyList<string> Lines { get; init; }

    /// <summary>The confirmation before a write (the confirm button belongs to it), otherwise the last result.</summary>
    public required bool Confirmation { get; init; }
}

/// <summary>
/// The settings screen of the Agent (#416, optional). Every sentence is the Agent's (the words of the development preview's
/// settings panel) and is shown as it is; the sentences may name a camera alias. The app shows the panel, the drop-downs and the
/// buttons from it and sends a <see cref="WpdV3CameraSettingsPress"/>; it decides nothing.
/// </summary>
public sealed record WpdV3CameraSettings
{
    public required WpdV3CameraSettingsStep Step { get; init; }

    /// <summary>A read or a write of the cameras runs.</summary>
    public required bool Busy { get; init; }

    /// <summary>The record of the settings write holds the capture.</summary>
    public required bool CaptureHeld { get; init; }

    /// <summary>The line above the buttons.</summary>
    public required string Offer { get; init; }

    /// <summary>The line said after the last press or the last end of a read or a write. May be empty.</summary>
    public required string Notice { get; init; }

    /// <summary>
    /// The stop sentence that follows <see cref="Notice"/> when it is the line said as the panel opened with the capture held (the
    /// record that holds it, with the advice on a damaged record), in a field of its own so that neither sentence is cut or left out.
    /// Empty when the line said has none. The app shows it right under the notice, as it is.
    /// </summary>
    public required string StopNotice { get; init; }

    /// <summary>The eight buttons, in the order of <see cref="WpdCameraAgentProtocolV3.CameraSettingsControls"/>.</summary>
    public required IReadOnlyList<WpdV3CameraSettingsButton> Controls { get; init; }

    public WpdV3CameraSettingsPanel? Panel { get; init; }
    public WpdV3CameraSettingsView? View { get; init; }
}

/// <summary>
/// A crop of the seam view: the rectangle of the saved picture it is cut from, in pixels of that picture, and the seam column
/// inside the crop. The app cuts the saved JPEG by this rectangle and decides nothing else.
/// </summary>
public sealed record WpdV3SeamViewCrop
{
    public required WpdV3SeamCropSlot Slot { get; init; }
    public required int Left { get; init; }
    public required int Top { get; init; }
    public required int Width { get; init; }
    public required int Height { get; init; }

    /// <summary>The seam column inside the crop (0 to <see cref="Width"/> - 1).</summary>
    public required int SeamIndex { get; init; }

    /// <summary>The words over the crop, the Agent's, shown as they are.</summary>
    public required string Label { get; init; }
}

/// <summary>The point the "go to the seam" command centres the view on, in pixels of the saved picture (a half pixel is usual).</summary>
public sealed record WpdV3SeamViewPoint
{
    public required double X { get; init; }
    public required double Y { get; init; }
}

public sealed record WpdV3SeamViewSeam
{
    /// <summary>
    /// False for a composite whose seam is not one column or whose crops cannot be cut: the picture can still be looked at and
    /// moved, but there is no seam line, no "go to the seam" and no crops, and <see cref="Reason"/> says why.
    /// </summary>
    public required bool Available { get; init; }

    /// <summary>The sentence that says why not. Not empty exactly when <see cref="Available"/> is false.</summary>
    public string Reason { get; init; } = string.Empty;

    /// <summary>The seam column of the middle row. Read only when <see cref="Available"/>.</summary>
    public int Column { get; init; }

    public WpdV3SeamViewPoint? Point { get; init; }

    /// <summary>Three crops, top, middle and bottom, in this order. Empty when the seam is not available.</summary>
    public IReadOnlyList<WpdV3SeamViewCrop> Crops { get; init; } = [];
}

/// <summary>The cell of a crop and the gap between cells, in pixels of the saved picture.</summary>
public sealed record WpdV3SeamViewCell
{
    public required int Width { get; init; }
    public required int Height { get; init; }
    public required int Gap { get; init; }
}

/// <summary>The words of the buttons of the seam window, the Agent's, shown as they are.</summary>
public sealed record WpdV3SeamViewLabels
{
    public required string Open { get; init; }
    public required string Fit { get; init; }
    public required string Actual { get; init; }
    public required string Twice { get; init; }
    public required string ToSeam { get; init; }
    public required string SeamShow { get; init; }
    public required string SeamHide { get; init; }
    public required string Crops { get; init; }
    public required string CropsBack { get; init; }
}

/// <summary>The words of the notices under the picture, the Agent's, shown as they are.</summary>
public sealed record WpdV3SeamViewNotices
{
    public required string Initial { get; init; }
    public required string SeamShown { get; init; }
    public required string SeamHidden { get; init; }
    public required string CropsShown { get; init; }
    public required string CropsBack { get; init; }
    public required string CropsUnavailable { get; init; }
}

/// <summary>
/// What the seam window shows of the last saved composite (#351, #418, optional): its size, where its seam is, the three crops
/// around the seam, and every sentence, made once by the shared part and carried here as it is. The picture itself is not carried: the
/// app opens the saved JPEG by <see cref="RunId"/> as it does for a capture result, and checks it against
/// <see cref="JpegSha256"/>, <see cref="Width"/> and <see cref="Height"/>. <see cref="RunId"/> and <see cref="JpegSha256"/> are
/// structure fields, never shown. When <see cref="Present"/> is false nothing else is carried and the other members hold their empty
/// values: the app shows no entrance.
/// </summary>
public sealed record WpdV3SeamView
{
    public required bool Present { get; init; }
    public string RunId { get; init; } = string.Empty;
    public string JpegSha256 { get; init; } = string.Empty;

    /// <summary>The saved JPEG's size.</summary>
    public int Width { get; init; }

    public int Height { get; init; }
    public WpdV3SeamViewSeam Seam { get; init; } = new() { Available = false };
    public WpdV3SeamViewCell Cell { get; init; } = new() { Width = 0, Height = 0, Gap = 0 };

    /// <summary>The title. It carries no pair number.</summary>
    public string Title { get; init; } = string.Empty;

    /// <summary>The two lines under the title.</summary>
    public IReadOnlyList<string> Help { get; init; } = [];

    /// <summary>The line above the picture.</summary>
    public IReadOnlyList<string> Summary { get; init; } = [];

    /// <summary>The numbers panel. An empty string is an empty line.</summary>
    public IReadOnlyList<string> Lines { get; init; } = [];

    public WpdV3SeamViewLabels? Labels { get; init; }
    public WpdV3SeamViewNotices? Notices { get; init; }
}

public sealed record WpdV3RecordingDestinationPreparationRow
{
    public required string Alias { get; init; }
    public required string Text { get; init; }
}

public sealed record WpdV3RecordingDestinationPreparation
{
    public required WpdV3RecordingDestinationPreparationStatus Status { get; init; }
    public required bool Allowed { get; init; }
    public required string Reason { get; init; }
    public required IReadOnlyList<WpdV3RecordingDestinationPreparationRow> Rows { get; init; }
}

public sealed record WpdV3CompositeFrameResult
{
    public required int FrameNumber { get; init; }

    /// <summary>The serial of the placement this picture was drawn from. Smaller than the state's serial while the picture is old.</summary>
    public required int PlacementSerial { get; init; }

    public required int Width { get; init; }
    public required int Height { get; init; }
    public required int SeamColumn { get; init; }

    /// <summary>Held only long enough to display. Never written anywhere. Starts with FF D8 and ends with FF D9.</summary>
    public required byte[] Jpeg { get; init; }
}

public static partial class WpdCameraAgentProtocolV3Codec
{
    private static readonly string[] RejectedAnswerCodes =
    [
        WpdCameraAgentProtocolV3.RefusalCodes.RequestTooLarge,
        WpdCameraAgentProtocolV3.RefusalCodes.MalformedEnvelope,
        WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType,
        WpdCameraAgentProtocolV3.RefusalCodes.ProtocolRequired,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidRequestId,
    ];

    private static readonly string[] CommonRefusalCodes =
    [
        WpdCameraAgentProtocolV3.RefusalCodes.RequestTooLarge,
        WpdCameraAgentProtocolV3.RefusalCodes.MalformedEnvelope,
        WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType,
        WpdCameraAgentProtocolV3.RefusalCodes.ProtocolRequired,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidRequestId,
        WpdCameraAgentProtocolV3.RefusalCodes.UnsupportedOperation,
        WpdCameraAgentProtocolV3.RefusalCodes.AgentFailure,
    ];

    private static readonly string[] PressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownDirection,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownStepSize,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV3.RefusalCodes.CameraNotMovable,
        WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
    ];

    private static readonly string[] PreparationPressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
    ];

    private static readonly string[] PreparationPressNotAllowedCodes =
    [
        "liveRunning",
        "captureRunning",
        "cameraHold",
        "holdRecordUnreadable",
        "settingsWriteHold",
    ];

    private static readonly string[] CameraSettingsPressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
    ];

    private static readonly string[] RecalibrationPressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
    ];

    // The refusals of the capture of one camera are the ones of a press that names a camera and is judged by the session.
    private static readonly string[] CaptureOnePressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
    ];

    private static readonly string[] MoveAfAreaPressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
    ];

    // The refusals of the operation afAreaJoined: it takes no field and names no camera.
    private static readonly string[] AfAreaJoinedRefusalCodes = [.. CommonRefusalCodes];

    // The refusals of the operation afAreaMarks: it takes no field and names no camera.
    private static readonly string[] AfAreaMarksRefusalCodes = [.. CommonRefusalCodes];

    // The refusals of the two presses of the joined AF area: no camera is named, so there is no UnknownCameraAlias.
    private static readonly string[] AfAreaJoinedPressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
    ];

    // The refusals of the operation resultAdjust: it takes no field and names no camera.
    private static readonly string[] ResultAdjustRefusalCodes = [.. CommonRefusalCodes];

    // The refusals of the operation resultOriginals (#458): it takes no field, names no camera and has no press.
    private static readonly string[] ResultOriginalsRefusalCodes = [.. CommonRefusalCodes];

    // The refusals of the operation resultPreview: it names no camera and has no press. A field that is added, missing or of the wrong type
    // (a slot that is not in the table, a number out of range) is refused with the common codes.
    private static readonly string[] ResultPreviewRefusalCodes = [.. CommonRefusalCodes];

    // The refusals of the press AdjustResult: the ones of the joined AF area (no camera is named), and the two of a step's direction and size (#445).
    private static readonly string[] AdjustResultPressRefusalCodes =
    [
        .. AfAreaJoinedPressRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownDirection,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownStepSize,
    ];

    // The refusals of the operation rigLayout (#463): it takes no field, names no camera and has no press of its own.
    private static readonly string[] RigLayoutRefusalCodes = [.. CommonRefusalCodes];

    // The refusals of the presses of the placement (#463): the common ones and the four of a press; PressNotAllowed with one of the three
    // codes of the press. SwapSides names no camera and no direction; TurnCamera names a camera (UnknownCameraAlias) and a direction
    // (UnknownDirection); TurnBoth names a direction.
    private static readonly string[] SwapSidesPressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
        WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed,
    ];

    private static readonly string[] TurnCameraPressRefusalCodes =
    [
        .. SwapSidesPressRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownDirection,
    ];

    private static readonly string[] TurnBothPressRefusalCodes =
    [
        .. SwapSidesPressRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownDirection,
    ];

    // The refusals of the press DismissResult (#449): the common ones and the four of a press. No camera is named and the press is never
    // refused with PressNotAllowed (the Agent takes it and does nothing when it has no use for it), so neither of those two is listed: an
    // answer with one of them breaks the agreement.
    private static readonly string[] DismissResultPressRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress,
        WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId,
        WpdCameraAgentProtocolV3.RefusalCodes.PressAlreadySeen,
        WpdCameraAgentProtocolV3.RefusalCodes.PressIdTableFull,
    ];

    private static readonly string[] FrameRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias,
        WpdCameraAgentProtocolV3.RefusalCodes.FrameUnavailable,
        WpdCameraAgentProtocolV3.RefusalCodes.FrameTooLarge,
    ];

    private static readonly string[] CompositeFrameRefusalCodes =
    [
        .. CommonRefusalCodes,
        WpdCameraAgentProtocolV3.RefusalCodes.CompositeFrameUnavailable,
        WpdCameraAgentProtocolV3.RefusalCodes.CompositeFrameTooLarge,
    ];

    private static readonly string[] EnvelopeFields =
        ["schemaVersion", "simulation", "marker", "requestId", "success", "resultCode", "payload"];

    // Words the Agent must never put in a text: a path, a device identifier, a serial digest or the word for a
    // serial number, a PC name marker, a date or a time. The same pattern as the earlier versions, applied to every
    // sentence field of this version; the tests of the codecs run the same samples through it.
    [GeneratedRegex(
        @"\\|//|/Users/|/home/|usb#|vid_|serial|desktop-|[A-Za-z]:/|[0-9A-Fa-f]{32}|[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}|\d{4}[-/]\d{1,2}[-/]\d{1,2}|\d{4}\u5e74|\d{1,2}:\d{2}",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex ForbiddenTextPattern();

    // The form of a run ID, in a sentence. The run ID sits in a structural field only.
    [GeneratedRegex(@"run-\d+-\d+", RegexOptions.CultureInvariant)]
    private static partial Regex RunIdInTextPattern();

    [GeneratedRegex(@"CAM-[A-Za-z]", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex CamAliasPattern();

    [GeneratedRegex(@"\Arun-[0-9]{1,13}-[0-9]{1,10}\z", RegexOptions.CultureInvariant)]
    private static partial Regex RunIdPattern();

    [GeneratedRegex(@"\A[0-9a-fA-F]{64}\z", RegexOptions.CultureInvariant)]
    private static partial Regex Sha256Pattern();

    [GeneratedRegex(@"\A[A-Za-z-]{1,32}\z", RegexOptions.CultureInvariant)]
    private static partial Regex ToleranceSourcePattern();

    [GeneratedRegex(@"\A[a-z0-9-]{0,64}\z", RegexOptions.CultureInvariant)]
    private static partial Regex LastResortPattern();

    [GeneratedRegex(@"\A(?:0|[1-9][0-9]{0,8})(?:\.[0-9]{1,6})?\z", RegexOptions.CultureInvariant)]
    private static partial Regex MeasurePattern();

    // ---- requests ---------------------------------------------------------------------------------

    public static string CreateHelloRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Hello, static _ => { });

    public static string CreateStateRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.State, static _ => { });

    internal static void ValidateFocus(WpdV3Press press, string alias, WpdV3HelloResult hello)
    {
        if (press is not (WpdV3Press.AutoFocus or WpdV3Press.FocusNear or WpdV3Press.FocusFar))
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress, "A focus action was expected.");
        if (!IsValidAlias(alias) || !hello.Cameras.Contains(alias, StringComparer.Ordinal))
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias, "The camera is not registered.");
    }

    public static string CreateFocusRequest(string requestId, string pressId, WpdV3Press press, string alias, WpdV3HelloResult hello)
    {
        ValidateFocus(press, alias, hello);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", PressName(press));
            writer.WriteString("pressId", pressId);
            writer.WriteString("cameraAlias", alias);
        });
    }

    public static string CreateCompositeFrameRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.CompositeFrame, static _ => { });

    public static string CreateRecordingDestinationPreparationRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.RecordingDestinationPreparation, static _ => { });

    public static string CreatePrepareRecordingDestinationRequest(string requestId, string pressId) =>
        CreateSimplePressRequest(requestId, WpdCameraAgentProtocolV3.PressNames.PrepareRecordingDestination, pressId);

    /// <summary>The settings screen of an Agent built with the settings write (#416). Takes no field.</summary>
    public static string CreateCameraSettingsRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.CameraSettings, static _ => { });

    /// <summary>The seam window's picture and words of an Agent built with the seam view (#351, #418). Takes no field.</summary>
    public static string CreateSeamViewRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.SeamView, static _ => { });

    /// <summary>The state of the one-button recalibration of an Agent built with it (#351, #439). Takes no field.</summary>
    public static string CreateCalibrationRequest(string requestId) =>
        Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Calibration, static _ => { });

    /// <summary>
    /// A press of the settings screen. Written only for a person's press of the control. It carries the action and, for that
    /// action, the camera, the item, the place of the entry and the serial that was on the screen; there is nothing a value
    /// could be written into.
    /// </summary>
    public static string CreateCameraSettingsPressRequest(
        string requestId,
        string pressId,
        WpdV3CameraSettingsPress press,
        IReadOnlyList<string> registeredAliases)
    {
        ValidateCameraSettingsPress(press, registeredAliases);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.CameraSettings);
            writer.WriteString("pressId", pressId);
            writer.WriteString("action", WpdCameraAgentProtocolV3.CameraSettingsActions[(int)press.Action]);
            if (press.CameraAlias is { } alias) writer.WriteString("cameraAlias", alias);
            if (press.Item is { } item) writer.WriteString("item", WpdCameraAgentProtocolV3.CameraSettingsItems[(int)item]);
            if (press.Entry is { } entry) writer.WriteNumber("entry", entry);
            if (press.SeenPanelSerial is { } panel) writer.WriteNumber("seenPanelSerial", panel);
            if (press.SeenViewSerial is { } view) writer.WriteNumber("seenViewSerial", view);
        });
    }

    /// <summary>
    /// The checks of a settings press before anything is written: the action is one of the ten and has exactly its fields,
    /// the camera is registered, the item is one of the five, the entry and the serials are in range. A violation is thrown
    /// with the code the Agent would refuse with.
    /// </summary>
    public static void ValidateCameraSettingsPress(WpdV3CameraSettingsPress press, IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(press);
        ArgumentNullException.ThrowIfNull(registeredAliases);
        RequireCameraSettingsShape(press);
        if (press.CameraAlias is { } alias && (!IsValidAlias(alias) || !registeredAliases.Contains(alias, StringComparer.Ordinal)))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias, "The camera of the pick is not one the Agent registered.");
        }
    }

    private static void RequireCameraSettingsShape(WpdV3CameraSettingsPress press)
    {
        var action = press.Action;
        if (!Enum.IsDefined(action))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress, "The settings action is not one of the ten.");
        }

        if (SettingsActionNamesCamera(action) != (press.CameraAlias is not null) ||
            SettingsActionNamesItem(action) != (press.Item is not null) ||
            SettingsActionNamesEntry(action) != (press.Entry is not null) ||
            SettingsActionNamesPanel(action) != (press.SeenPanelSerial is not null) ||
            SettingsActionNamesView(action) != (press.SeenViewSerial is not null))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "The settings press does not carry exactly the fields of its action.");
        }

        if ((press.Item is { } item && !Enum.IsDefined(item)) ||
            press.Entry is < 0 or > WpdCameraAgentProtocolV3.MaximumCameraSettingsEntry ||
            press.SeenPanelSerial is < 1 || press.SeenViewSerial is < 1)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "An item, an entry or a serial of the settings press is out of range.");
        }
    }

    private static bool SettingsActionNamesCamera(WpdV3CameraSettingsAction action) => action == WpdV3CameraSettingsAction.Pick;

    private static bool SettingsActionNamesItem(WpdV3CameraSettingsAction action) =>
        action is WpdV3CameraSettingsAction.Pick or WpdV3CameraSettingsAction.PickSameAsA;

    private static bool SettingsActionNamesEntry(WpdV3CameraSettingsAction action) => action == WpdV3CameraSettingsAction.Pick;

    private static bool SettingsActionNamesPanel(WpdV3CameraSettingsAction action) =>
        action is WpdV3CameraSettingsAction.Pick or WpdV3CameraSettingsAction.PickSameAsA or
            WpdV3CameraSettingsAction.CancelPicks or WpdV3CameraSettingsAction.PlanPicks;

    private static bool SettingsActionNamesView(WpdV3CameraSettingsAction action) =>
        action is WpdV3CameraSettingsAction.ConfirmWrite or WpdV3CameraSettingsAction.DiscardPlan;

    // The fields of the payload of a settings press, in the order they are written.
    private static string[] CameraSettingsFieldNames(WpdV3CameraSettingsPress press)
    {
        var names = new List<string> { "press", "pressId", "action" };
        if (SettingsActionNamesCamera(press.Action)) names.Add("cameraAlias");
        if (SettingsActionNamesItem(press.Action)) names.Add("item");
        if (SettingsActionNamesEntry(press.Action)) names.Add("entry");
        if (SettingsActionNamesPanel(press.Action)) names.Add("seenPanelSerial");
        if (SettingsActionNamesView(press.Action)) names.Add("seenViewSerial");
        return [.. names];
    }

    /// <summary>StartLive or StopLive. The other presses are written by the call of their own name.</summary>
    public static string CreatePressRequest(string requestId, WpdV3Press press, string pressId)
    {
        var name = PressName(press);
        if (press is not (WpdV3Press.StartLive or WpdV3Press.StopLive))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "This press carries more fields than this call writes.");
        }

        return CreateSimplePressRequest(requestId, name, pressId);
    }

    private static string CreateSimplePressRequest(string requestId, string name, string pressId)
    {
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", name);
            writer.WriteString("pressId", pressId);
        });
    }

    /// <summary>
    /// A hand step of one camera. Only an alias that <c>hello</c> lists as movable is written; the reference
    /// camera and an alias the Agent did not list are refused here, before anything reaches the wire.
    /// </summary>
    public static string CreateStepPositionRequest(
        string requestId,
        string pressId,
        string cameraAlias,
        WpdV3StepDirection direction,
        WpdV3StepSize size,
        int seenSerial,
        WpdV3HelloResult hello)
    {
        ValidateStepPosition(cameraAlias, direction, size, seenSerial, hello);
        RequirePressId(pressId);
        var directionName = DirectionName(direction);
        var sizeName = SizeName(size);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.StepPosition);
            writer.WriteString("pressId", pressId);
            writer.WriteString("cameraAlias", cameraAlias);
            writer.WriteString("direction", directionName);
            writer.WriteString("size", sizeName);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>
    /// A pair capture. <paramref name="seenSerial"/> is the placement serial of the composite picture that was on
    /// the screen when the person pressed; the Agent takes the press only when it equals the serial of the moment.
    /// </summary>
    public static string CreateCapturePairRequest(string requestId, string pressId, int seenSerial)
    {
        ValidateSeenSerial(seenSerial);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.CapturePair);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>The return to the position before the first hand step. <paramref name="seenSerial"/> is read as a hand step reads it.</summary>
    public static string CreateReturnToAutomaticRequest(string requestId, string pressId, int seenSerial)
    {
        ValidateSeenSerial(seenSerial);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.ReturnToAutomatic);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>
    /// The estimate button (AutoAdjust). <paramref name="seenSerial"/> is the placement serial of the composite picture on
    /// the screen, read as a hand step reads it. Nothing else is written: no amount, no position and no time.
    /// </summary>
    public static string CreateAutoAdjustRequest(string requestId, string pressId, int seenSerial)
    {
        ValidateSeenSerial(seenSerial);
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.AutoAdjust);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenSerial", seenSerial);
        });
    }

    /// <summary>
    /// The release of one hold. <paramref name="seenHoldSerial"/> is the <c>holdSerial</c> of the row of the hold
    /// that was on the screen. It is written only when a person pressed the button of that row.
    /// </summary>
    public static string CreateReleaseCameraHoldRequest(string requestId, string pressId, int seenHoldSerial)
    {
        ValidateSeenToken(seenHoldSerial, "The serial of the hold on the screen is 1 to 2,147,483,647.");
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.ReleaseCameraHold);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenHoldSerial", seenHoldSerial);
        });
    }

    /// <summary>
    /// The approval of the capture settings that were read. <paramref name="seenSettingsSerial"/> is the
    /// <c>settingsSerial</c> that was on the screen. It is written only when a person pressed the button.
    /// </summary>
    public static string CreateApproveCaptureSettingsRequest(string requestId, string pressId, int seenSettingsSerial)
    {
        ValidateSeenToken(seenSettingsSerial, "The serial of the settings on the screen is 1 to 2,147,483,647.");
        RequirePressId(pressId);
        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Press, writer =>
        {
            writer.WriteString("press", WpdCameraAgentProtocolV3.PressNames.ApproveCaptureSettings);
            writer.WriteString("pressId", pressId);
            writer.WriteNumber("seenSettingsSerial", seenSettingsSerial);
        });
    }

    /// <summary>
    /// The checks of a hand step before anything is written: the alias is one the Agent registered and lists as
    /// movable, the direction and the size are in the tables, and the serial is not negative. A violation is thrown
    /// with the code the Agent would refuse with. The client calls this before it makes a press ID, so that a step
    /// that is not sent does not use one.
    /// </summary>
    public static void ValidateStepPosition(
        string cameraAlias,
        WpdV3StepDirection direction,
        WpdV3StepSize size,
        int seenSerial,
        WpdV3HelloResult hello)
    {
        ArgumentNullException.ThrowIfNull(hello);
        if (!IsValidAlias(cameraAlias) || !hello.Cameras.Contains(cameraAlias, StringComparer.Ordinal))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias, "The camera alias is not one the Agent registered.");
        }

        if (!hello.MovableCameras.Contains(cameraAlias, StringComparer.Ordinal))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.CameraNotMovable, "The camera is not one the Agent lists as movable.");
        }

        _ = DirectionName(direction);
        _ = SizeName(size);
        ValidateSeenSerial(seenSerial);
    }

    /// <summary>The serial of the picture on the screen is not negative.</summary>
    public static void ValidateSeenSerial(int seenSerial)
    {
        if (seenSerial < 0)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "The serial of the picture on the screen is not negative.");
        }
    }

    /// <summary>A hold serial or a settings serial that was on the screen: 1 to 2,147,483,647. 0 is the serial of "nothing read".</summary>
    public static void ValidateSeenToken(int seenToken, string message)
    {
        if (seenToken < 1)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, message);
        }
    }

    public static string CreateFrameRequest(
        string requestId,
        string cameraAlias,
        IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(registeredAliases);
        if (!IsValidAlias(cameraAlias) || !registeredAliases.Contains(cameraAlias, StringComparer.Ordinal))
        {
            // Refused before it reaches the wire: only an alias the Agent listed in hello is asked for.
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownCameraAlias, "The camera alias is not one the Agent registered.");
        }

        return Serialize(requestId, WpdCameraAgentProtocolV3.Operations.Frame, writer =>
            writer.WriteString("cameraAlias", cameraAlias));
    }

    /// <summary>A new press ID: a new GUID as 32 lower-case hex digits ("N" format).</summary>
    public static string NewPressId() => WpdCameraAgentProtocolCodec.NewPressId();

    /// <summary><c>CAM-</c> and one upper-case ASCII letter. Case matters.</summary>
    public static bool IsValidAlias(string? alias) => WpdCameraAgentProtocolCodec.IsValidAlias(alias);

    /// <summary>32 lower-case hex digits, not all zero.</summary>
    public static bool IsValidPressId(string? pressId) => WpdCameraAgentProtocolCodec.IsValidPressId(pressId);

    /// <summary>1 to 32 ASCII letters.</summary>
    public static bool IsValidRowKind(string? kind) =>
        kind is { Length: >= 1 and <= WpdCameraAgentProtocolV3.MaximumRowKindLength } && kind.All(char.IsAsciiLetter);

    /// <summary><c>run-</c>, digits, <c>-</c>, digits: the form of a run ID.</summary>
    public static bool IsValidRunId(string? runId) => runId is not null && RunIdPattern().IsMatch(runId);

    /// <summary>64 hex digits.</summary>
    public static bool IsValidSha256(string? digest) => digest is not null && Sha256Pattern().IsMatch(digest);

    /// <summary>True when the text has the form of a camera alias ("CAM-" and a letter, in any case).</summary>
    public static bool TextMentionsCameraAlias(string? text) => text is not null && CamAliasPattern().IsMatch(text);

    /// <summary>True when the text carries what a sentence may not: a path, an identifier, a date or time, the run ID form.</summary>
    public static bool TextCarriesForbiddenContent(string? text) =>
        text is not null && (ForbiddenTextPattern().IsMatch(text) || RunIdInTextPattern().IsMatch(text));

    // ---- responses --------------------------------------------------------------------------------

    public static WpdV3Reply<WpdV3HelloResult> DeserializeHelloResponse(string json, string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3HelloResult>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.Hello);

        // The stage is read before the other fields: a hello of another stage has other fields, and it is a version
        // that does not match, not an Agent that broke this agreement.
        if (envelope.Payload.TryGetProperty("stage", out var stageElement) &&
            stageElement.ValueKind == JsonValueKind.Number &&
            stageElement.TryGetInt32(out var reportedStage) &&
            reportedStage != WpdCameraAgentProtocolV3.Stage)
        {
            throw Violation(
                WpdCameraAgentProtocolV3.RefusalCodes.ProtocolRequired,
                "The Agent reports a stage this client does not speak.");
        }

        var fields = ReadExactObject(envelope.Payload, "stage", "cameras", "presses", "stepPosition", "pressRefusals");
        var stage = ReadInt(fields["stage"], "stage");
        if (stage != WpdCameraAgentProtocolV3.Stage)
        {
            throw Violation(
                WpdCameraAgentProtocolV3.RefusalCodes.ProtocolRequired,
                "The Agent reports a stage this client does not speak.");
        }

        var cameras = ReadStringArray(fields["cameras"], "cameras");
        if (cameras.Count is < 1 or > WpdCameraAgentProtocolV3.MaximumCameraCount ||
            cameras.Any(alias => !IsValidAlias(alias)) ||
            cameras.Distinct(StringComparer.Ordinal).Count() != cameras.Count)
        {
            throw Violation("InvalidPayload", "The camera list is empty, too long, repeated or not made of camera aliases.");
        }

        var presses = ReadStringArray(fields["presses"], "presses");
        if (!presses.SequenceEqual(WpdCameraAgentProtocolV3.PressNames.Required, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The press table is not the stage 3 table.");
        }

        var step = ReadExactObject(fields["stepPosition"], "cameras", "directions", "sizes");
        var movableCameras = ReadStringArray(step["cameras"], "cameras");
        if (!movableCameras.SequenceEqual(cameras.Skip(1), StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The movable cameras are not the cameras without the first one.");
        }

        if (!ReadStringArray(step["directions"], "directions").SequenceEqual(WpdCameraAgentProtocolV3.DirectionNames, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The direction table is not the fixed table.");
        }

        var sizeElements = ReadArray(step["sizes"], "sizes");
        if (sizeElements.Count != WpdCameraAgentProtocolV3.StepSizeNames.Count)
        {
            throw Violation("InvalidPayload", "The size table is not the fixed table.");
        }

        var sizes = new List<WpdV3StepSizeText>();
        for (var index = 0; index < sizeElements.Count; index++)
        {
            var entry = ReadExactObject(sizeElements[index], "size", "text");
            if (!string.Equals(ReadString(entry["size"], "size"), WpdCameraAgentProtocolV3.StepSizeNames[index], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The size table is not the fixed table.");
            }

            sizes.Add(new WpdV3StepSizeText
            {
                Size = (WpdV3StepSize)index,
                Text = ReadDisplayText(entry["text"], "text", allowEmpty: false),
            });
        }

        // Check 2: one sentence for every code of the code list, in the order of the list.
        var refusalElements = ReadArray(fields["pressRefusals"], "pressRefusals");
        if (refusalElements.Count != WpdCameraAgentProtocolV3.PressNotAllowedCodes.Count)
        {
            throw Violation("InvalidPayload", "The table of refusal sentences does not hold one sentence for each code.");
        }

        var pressRefusals = new List<WpdV3PressRefusalText>(refusalElements.Count);
        for (var index = 0; index < refusalElements.Count; index++)
        {
            var entry = ReadExactObject(refusalElements[index], "code", "text");
            if (!string.Equals(ReadString(entry["code"], "code"), WpdCameraAgentProtocolV3.PressNotAllowedCodes[index], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The table of refusal sentences is not in the order of the code list.");
            }

            pressRefusals.Add(new WpdV3PressRefusalText
            {
                Code = WpdCameraAgentProtocolV3.PressNotAllowedCodes[index],
                Text = ReadDisplayText(entry["text"], "text", allowEmpty: false),
            });
        }

        return WpdV3Reply<WpdV3HelloResult>.Accepted(new WpdV3HelloResult
        {
            Stage = stage,
            Cameras = cameras,
            Presses = presses,
            MovableCameras = movableCameras,
            Sizes = sizes,
            PressRefusals = pressRefusals,
        });
    }

    // What an answer is read against is never left empty or malformed: an expectation that is, is a fault of the
    // caller (an ArgumentException), not of the Agent, so it does not mark the Agent as breaking the agreement.
    private static void RequireRequestIdShape(string expectedRequestId)
    {
        try
        {
            DualBindingCameraAgentProtocolCodec.ValidateRequestId(expectedRequestId);
        }
        catch (HardwareProtocolViolationException exception)
        {
            throw new ArgumentException("The request ID that the answer is read against is not a request ID.", nameof(expectedRequestId), exception);
        }
    }

    // The list a state is read against is the one the Agent gave in hello: 1 to 8 camera aliases, none twice.
    private static void RequireRegisteredAliases(IReadOnlyList<string> registeredAliases)
    {
        ArgumentNullException.ThrowIfNull(registeredAliases);
        if (registeredAliases.Count is < 1 or > WpdCameraAgentProtocolV3.MaximumCameraCount ||
            registeredAliases.Any(alias => !IsValidAlias(alias)) ||
            registeredAliases.Distinct(StringComparer.Ordinal).Count() != registeredAliases.Count)
        {
            throw new ArgumentException(
                "The registered aliases are 1 to 8 camera aliases without repeats.",
                nameof(registeredAliases));
        }
    }

    public static WpdV3Reply<WpdV3StateResult> DeserializeStateResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3StateResult>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.State);
        var fields = ReadExactObject(
            envelope.Payload,
            "cameras",
            "presses",
            "composite",
            "placement",
            "level",
            "stepPosition",
            "capture",
            "holds",
            "holdsReadable",
            "focus",
            "settings");

        var cameraElements = ReadArray(fields["cameras"], "cameras");
        if (cameraElements.Count != registeredAliases.Count)
        {
            throw Violation("InvalidPayload", "The state does not list exactly the registered cameras.");
        }

        var cameras = new List<WpdCameraStatus>(cameraElements.Count);
        for (var index = 0; index < cameraElements.Count; index++)
        {
            cameras.Add(ReadCameraStatus(cameraElements[index], registeredAliases[index]));
        }

        var pressElements = ReadArray(fields["presses"], "presses");
        if (pressElements.Count != WpdCameraAgentProtocolV3.PressNames.Required.Count)
        {
            throw Violation("InvalidPayload", "The state does not list exactly the stage 3 presses.");
        }

        var presses = new List<WpdV3PressStatus>(pressElements.Count);
        for (var index = 0; index < pressElements.Count; index++)
        {
            presses.Add(ReadPressStatus(pressElements[index], index));
        }

        var focusElements = ReadArray(fields["focus"], "focus");
        if (focusElements.Count != registeredAliases.Count)
            throw Violation("InvalidPayload", "One focus row is required per camera.");
        var focus = focusElements.Select((element, index) =>
        {
            var row = ReadExactObject(element, "alias", "autoFocus", "near", "far", "status", "text");
            var alias = ReadString(row["alias"], "alias");
            if (alias != registeredAliases[index])
                throw Violation("InvalidPayload", "The focus camera does not match the registered order.");
            var status = (WpdV3FocusStatus)ReadChoice(row["status"], "status", ["idle", "running", "completed", "refused", "uncertain"]);
            return new WpdV3FocusRow(alias,
                ReadPressStatus(row["autoFocus"], (int)WpdV3Press.AutoFocus),
                ReadPressStatus(row["near"], (int)WpdV3Press.FocusNear),
                ReadPressStatus(row["far"], (int)WpdV3Press.FocusFar),
                status, ReadDisplayText(row["text"], "text", allowEmpty: true));
        }).ToArray();
        var composite = ReadComposite(fields["composite"]);
        var placement = ReadPlacement(fields["placement"]);

        var levelElements = ReadArray(fields["level"], "level");
        if (levelElements.Count != registeredAliases.Count)
        {
            throw Violation("InvalidPayload", "The state does not list one level entry per registered camera.");
        }

        var level = new List<WpdV3LevelEntry>(levelElements.Count);
        for (var index = 0; index < levelElements.Count; index++)
        {
            level.Add(ReadLevelEntry(levelElements[index], registeredAliases[index]));
        }

        var stepFields = ReadExactObject(fields["stepPosition"], "cameras");
        var stepElements = ReadArray(stepFields["cameras"], "cameras");
        if (stepElements.Count != registeredAliases.Count - 1)
        {
            throw Violation("InvalidPayload", "The movable cameras are not the cameras without the first one.");
        }

        var stepCameras = new List<WpdV3StepCamera>(stepElements.Count);
        for (var index = 0; index < stepElements.Count; index++)
        {
            var entry = ReadExactObject(stepElements[index], "alias", "text");
            if (!string.Equals(ReadString(entry["alias"], "alias"), registeredAliases[index + 1], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The movable cameras are not the cameras without the first one.");
            }

            stepCameras.Add(new WpdV3StepCamera
            {
                Alias = registeredAliases[index + 1],
                Text = ReadDisplayText(entry["text"], "text", allowEmpty: false),
            });
        }

        var capture = ReadCapture(fields["capture"], registeredAliases);
        var holdsReadable = ReadBool(fields["holdsReadable"], "holdsReadable");
        var holds = ReadHolds(fields["holds"], registeredAliases);
        var settings = ReadSettings(fields["settings"]);

        var state = new WpdV3StateResult
        {
            Cameras = cameras,
            Presses = presses,
            Focus = focus,
            Composite = composite,
            Placement = placement,
            Level = level,
            StepCameras = stepCameras,
            Capture = capture,
            Holds = holds,
            HoldsReadable = holdsReadable,
            Settings = settings,
        };
        RequireStateAgrees(state);
        return WpdV3Reply<WpdV3StateResult>.Accepted(state);
    }

    /// <summary>Reads the optional preparation status for the registered D810 pair in registration order.</summary>
    public static WpdV3Reply<WpdV3RecordingDestinationPreparation> DeserializeRecordingDestinationPreparationResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3RecordingDestinationPreparation>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.RecordingDestinationPreparation);
        var fields = ReadExactObject(envelope.Payload, "status", "allowed", "reason", "rows");
        var status = (WpdV3RecordingDestinationPreparationStatus)ReadChoice(
            fields["status"], "status", ["idle", "running", "finished"]);
        var allowed = ReadBool(fields["allowed"], "allowed");
        var reason = ReadDisplayText(fields["reason"], "reason", allowEmpty: true);
        if (allowed == (reason.Length > 0) || (allowed && status == WpdV3RecordingDestinationPreparationStatus.Running))
        {
            throw Violation("InvalidPayload", "The preparation status, allowance and reason disagree.");
        }

        var rowElements = ReadArray(fields["rows"], "rows");
        if (rowElements.Count != 2 || registeredAliases.Count != 2 ||
            registeredAliases[0] != "CAM-A" || registeredAliases[1] != "CAM-B")
        {
            throw Violation("InvalidPayload", "The preparation must report the registered pair CAM-A and CAM-B.");
        }

        var rows = new WpdV3RecordingDestinationPreparationRow[rowElements.Count];
        for (var index = 0; index < rows.Length; index++)
        {
            var row = ReadExactObject(rowElements[index], "alias", "text");
            var alias = ReadString(row["alias"], "alias");
            if (!string.Equals(alias, registeredAliases[index], StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "The preparation cameras are not in registration order.");
            }

            rows[index] = new WpdV3RecordingDestinationPreparationRow
            {
                Alias = alias,
                Text = ReadDisplayText(row["text"], "text", allowEmpty: false),
            };
        }

        return WpdV3Reply<WpdV3RecordingDestinationPreparation>.Accepted(new WpdV3RecordingDestinationPreparation
        {
            Status = status,
            Allowed = allowed,
            Reason = reason,
            Rows = Array.AsReadOnly(rows),
        });
    }

    /// <summary>
    /// Reads the settings screen (#416). An Agent built without the settings write refuses with
    /// <c>UnsupportedOperation</c>, which is returned as a refusal: the app then shows no settings panel. The sentences may
    /// name a camera alias and are checked by the text rules; the rules that tie one field to another are the Agent's (the
    /// same as the C++ check), and a state that breaks one is a violation.
    /// </summary>
    public static WpdV3Reply<WpdV3CameraSettings> DeserializeCameraSettingsResponse(
        string json,
        string expectedRequestId,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3CameraSettings>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.CameraSettings);
        var fields = ReadExactObject(envelope.Payload, "step", "busy", "captureHeld", "offer", "notice", "stopNotice", "controls", "panel", "view");
        var step = (WpdV3CameraSettingsStep)ReadChoice(fields["step"], "step", WpdCameraAgentProtocolV3.CameraSettingsSteps);
        var busy = ReadBool(fields["busy"], "busy");
        var busyStep = step is WpdV3CameraSettingsStep.ReadingForPlan or WpdV3CameraSettingsStep.Writing or
            WpdV3CameraSettingsStep.Rereading or WpdV3CameraSettingsStep.ReadingForPanel or WpdV3CameraSettingsStep.ReadingForChosen;
        if (busy != busyStep)
        {
            throw Violation("InvalidPayload", "The settings screen is busy exactly while it reads or writes.");
        }

        var controlElements = ReadArray(fields["controls"], "controls");
        if (controlElements.Count != WpdCameraAgentProtocolV3.CameraSettingsControls.Count)
        {
            throw Violation("InvalidPayload", "The settings screen does not list its eight controls.");
        }

        var controls = new WpdV3CameraSettingsButton[controlElements.Count];
        for (var index = 0; index < controls.Length; index++)
        {
            var control = ReadExactObject(controlElements[index], "control", "label", "shown", "enabled");
            if (ReadChoice(control["control"], "control", WpdCameraAgentProtocolV3.CameraSettingsControls) != index)
            {
                throw Violation("InvalidPayload", "The settings controls are not in the agreed order.");
            }

            controls[index] = new WpdV3CameraSettingsButton
            {
                Control = (WpdV3CameraSettingsControl)index,
                Label = ReadSettingsText(control["label"], "label", allowEmpty: false),
                State = ReadControlState(control),
            };
        }

        var panel = fields["panel"].ValueKind == JsonValueKind.Null ? null : ReadSettingsPanel(fields["panel"], registeredAliases);
        WpdV3CameraSettingsView? view = null;
        if (fields["view"].ValueKind != JsonValueKind.Null)
        {
            var viewFields = ReadExactObject(fields["view"], "serial", "title", "lines", "confirmation");
            var serial = ReadInt(viewFields["serial"], "serial");
            var lineElements = ReadArray(viewFields["lines"], "lines");
            if (serial < 1 || lineElements.Count > WpdCameraAgentProtocolV3.MaximumCameraSettingsViewLines)
            {
                throw Violation("InvalidPayload", "The view serial is not 1 or more, or the view has more lines than the limit.");
            }

            view = new WpdV3CameraSettingsView
            {
                Serial = serial,
                Title = ReadSettingsText(viewFields["title"], "title", allowEmpty: false),
                Lines = Array.AsReadOnly(lineElements.Select(line => ReadSettingsText(line, "lines", allowEmpty: true)).ToArray()),
                Confirmation = ReadBool(viewFields["confirmation"], "confirmation"),
            };
        }

        if (step == WpdV3CameraSettingsStep.Confirming && view is not { Confirmation: true })
        {
            throw Violation("InvalidPayload", "A confirming settings screen shows its confirmation.");
        }

        return WpdV3Reply<WpdV3CameraSettings>.Accepted(new WpdV3CameraSettings
        {
            Step = step,
            Busy = busy,
            CaptureHeld = ReadBool(fields["captureHeld"], "captureHeld"),
            Offer = ReadSettingsText(fields["offer"], "offer", allowEmpty: false),
            Notice = ReadSettingsText(fields["notice"], "notice", allowEmpty: true),
            StopNotice = ReadSettingsText(fields["stopNotice"], "stopNotice", allowEmpty: true),
            Controls = Array.AsReadOnly(controls),
            Panel = panel,
            View = view,
        });
    }

    private static WpdV3CameraSettingsPanel ReadSettingsPanel(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var fields = ReadExactObject(element, "serial", "stale", "title", "headers", "rows", "summary");
        var serial = ReadInt(fields["serial"], "serial");
        if (serial < 1)
        {
            throw Violation("InvalidPayload", "The panel serial is not 1 or more.");
        }

        var headers = ReadArray(fields["headers"], "headers").Select(header => ReadSettingsText(header, "headers", allowEmpty: false)).ToArray();
        var rowElements = ReadArray(fields["rows"], "rows");
        if (headers.Length != 5 || rowElements.Count != WpdCameraAgentProtocolV3.CameraSettingsRowItems.Count)
        {
            throw Violation("InvalidPayload", "The panel does not have its five column heads and its seven rows.");
        }

        var rows = new WpdV3CameraSettingsRow[rowElements.Count];
        for (var index = 0; index < rows.Length; index++)
        {
            var row = ReadExactObject(rowElements[index], "item", "label", "difference", "cameras", "sameAsA");
            if (ReadChoice(row["item"], "item", WpdCameraAgentProtocolV3.CameraSettingsRowItems) != index)
            {
                throw Violation("InvalidPayload", "The panel rows are not in the agreed order.");
            }

            var readOnly = index < 2;
            var difference = ReadString(row["difference"], "difference");
            if (!WpdCameraAgentProtocolV3.CameraSettingsDifferences.Contains(difference, StringComparer.Ordinal))
            {
                throw Violation("InvalidPayload", "A panel difference is not one of the agreed marks.");
            }

            WpdV3CameraSettingsSameAsA? sameAsA = null;
            if (row["sameAsA"].ValueKind != JsonValueKind.Null)
            {
                var same = ReadExactObject(row["sameAsA"], "label", "shown", "enabled");
                sameAsA = new WpdV3CameraSettingsSameAsA
                {
                    Label = ReadSettingsText(same["label"], "label", allowEmpty: false),
                    State = ReadControlState(same),
                };
            }

            if (readOnly == (sameAsA is not null))
            {
                throw Violation("InvalidPayload", "Only a row that may be picked has the same-as-A control.");
            }

            var cellElements = ReadArray(row["cameras"], "cameras");
            if (cellElements.Count != registeredAliases.Count)
            {
                throw Violation("InvalidPayload", "A panel row does not have one cell per registered camera.");
            }

            var cells = new WpdV3CameraSettingsCell[cellElements.Count];
            for (var camera = 0; camera < cells.Length; camera++)
            {
                cells[camera] = ReadSettingsCell(cellElements[camera], registeredAliases[camera], readOnly);
            }

            rows[index] = new WpdV3CameraSettingsRow
            {
                Item = (WpdV3CameraSettingsRowItem)index,
                Label = ReadSettingsText(row["label"], "label", allowEmpty: false),
                Difference = difference,
                Cameras = Array.AsReadOnly(cells),
                SameAsA = sameAsA,
            };
        }

        return new WpdV3CameraSettingsPanel
        {
            Serial = serial,
            Stale = ReadBool(fields["stale"], "stale"),
            Title = ReadSettingsText(fields["title"], "title", allowEmpty: false),
            Headers = Array.AsReadOnly(headers),
            Rows = Array.AsReadOnly(rows),
            Summary = ReadSettingsText(fields["summary"], "summary", allowEmpty: false),
        };
    }

    private static WpdV3CameraSettingsCell ReadSettingsCell(JsonElement element, string expectedAlias, bool readOnly)
    {
        var fields = ReadExactObject(element, "alias", "value", "note", "entries", "selected", "pick");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The panel cells are not in registration order.");
        }

        var value = ReadSettingsText(fields["value"], "value", allowEmpty: true);
        var entryElements = ReadArray(fields["entries"], "entries");
        var entries = new WpdV3CameraSettingsEntry[entryElements.Count];
        for (var index = 0; index < entries.Length; index++)
        {
            var entry = ReadExactObject(entryElements[index], "label", "pickable");
            entries[index] = new WpdV3CameraSettingsEntry
            {
                Label = ReadSettingsText(entry["label"], "label", allowEmpty: false),
                Pickable = ReadBool(entry["pickable"], "pickable"),
            };
        }

        int? selected = fields["selected"].ValueKind == JsonValueKind.Null ? null : ReadInt(fields["selected"], "selected");
        WpdV3ControlState? pick = null;
        if (fields["pick"].ValueKind != JsonValueKind.Null)
        {
            pick = ReadControlState(ReadExactObject(fields["pick"], "shown", "enabled"));
        }

        var shapeAgrees = readOnly
            ? value.Length > 0 && entries.Length == 0 && selected is null && pick is null
            : value.Length == 0 && pick is not null && entries.Length is >= 1 and <= WpdCameraAgentProtocolV3.MaximumCameraSettingsEntries &&
                (selected is null || (selected >= 0 && selected < entries.Length));
        if (!shapeAgrees)
        {
            throw Violation("InvalidPayload", "A row that is only read has a value and no drop-down; a row that may be picked has a drop-down and no value.");
        }

        return new WpdV3CameraSettingsCell
        {
            Alias = expectedAlias,
            Value = value,
            Note = ReadSettingsText(fields["note"], "note", allowEmpty: true),
            Entries = Array.AsReadOnly(entries),
            Selected = selected,
            Pick = pick,
        };
    }

    private static WpdV3ControlState ReadControlState(Dictionary<string, JsonElement> fields) => new()
    {
        Shown = ReadBool(fields["shown"], "shown"),
        Enabled = ReadBool(fields["enabled"], "enabled"),
    };

    /// <summary>A sentence of the settings screen: the text rules, and it may name a camera alias (the panel's words do).</summary>
    private static string ReadSettingsText(JsonElement element, string name, bool allowEmpty)
    {
        var text = ReadText(element, name, WpdCameraAgentProtocolV3.MaximumTextBytes);
        if (text.Length == 0 && !allowEmpty)
        {
            throw Violation("InvalidPayload", $"The text '{name}' is empty where it may not be.");
        }

        return text;
    }

    /// <summary>
    /// Reads what the seam window shows (#351, #418). An Agent built without the seam view refuses with
    /// <c>UnsupportedOperation</c>, which is returned as a refusal: the app then shows no entrance. <c>{"present":false}</c> is an
    /// accepted answer without a picture. The numbers are range-checked, the crops must lie inside the picture and in the order of the
    /// slots, and every sentence follows the rule of a display sentence (no camera alias); these are the same rules as the C++
    /// check, and an answer that breaks one is a violation.
    /// </summary>
    public static WpdV3Reply<WpdV3SeamView> DeserializeSeamViewResponse(string json, string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3SeamView>.Refused(ReadRefusal(envelope, CommonRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.SeamView);
        if (envelope.Payload.ValueKind != JsonValueKind.Object || !envelope.Payload.TryGetProperty("present", out var presentElement))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "A field of the agreement is missing.");
        }

        if (!ReadBool(presentElement, "present"))
        {
            ReadExactObject(envelope.Payload, "present");
            return WpdV3Reply<WpdV3SeamView>.Accepted(new WpdV3SeamView { Present = false });
        }

        var fields = ReadExactObject(
            envelope.Payload, "present", "runId", "jpegSha256", "width", "height", "seam", "cell", "title", "help", "summary", "lines",
            "labels", "notices");
        var runId = ReadString(fields["runId"], "runId");
        var digest = ReadString(fields["jpegSha256"], "jpegSha256");
        if (!IsValidRunId(runId) || !IsValidSha256(digest))
        {
            throw Violation("InvalidPayload", "The seam view run id or digest does not have its form.");
        }

        const int limit = WpdCameraAgentProtocolV3.MaximumSeamViewDimension;
        var width = ReadSeamNumber(fields["width"], "width", 1, limit);
        var height = ReadSeamNumber(fields["height"], "height", 1, limit);
        var cellFields = ReadExactObject(fields["cell"], "width", "height", "gap");
        var cell = new WpdV3SeamViewCell
        {
            Width = ReadSeamNumber(cellFields["width"], "width", 1, limit),
            Height = ReadSeamNumber(cellFields["height"], "height", 1, limit),
            Gap = ReadSeamNumber(cellFields["gap"], "gap", 0, limit),
        };

        return WpdV3Reply<WpdV3SeamView>.Accepted(new WpdV3SeamView
        {
            Present = true,
            RunId = runId,
            JpegSha256 = digest,
            Width = width,
            Height = height,
            Seam = ReadSeamViewSeam(fields["seam"], width, height),
            Cell = cell,
            Title = ReadDisplayText(fields["title"], "title", allowEmpty: false),
            Help = ReadSeamViewLines(fields["help"], "help", allowEmpty: false),
            Summary = ReadSeamViewLines(fields["summary"], "summary", allowEmpty: false),
            Lines = ReadSeamViewLines(fields["lines"], "lines", allowEmpty: true),
            Labels = ReadSeamViewLabels(fields["labels"]),
            Notices = ReadSeamViewNotices(fields["notices"]),
        });
    }

    private static int ReadSeamNumber(JsonElement element, string name, int minimum, int maximum)
    {
        var value = ReadInt(element, name);
        if (value < minimum || value > maximum)
        {
            throw Violation("InvalidPayload", $"The number '{name}' is outside its range.");
        }

        return value;
    }

    private static WpdV3SeamViewSeam ReadSeamViewSeam(JsonElement element, int pictureWidth, int pictureHeight)
    {
        if (element.ValueKind != JsonValueKind.Object || !element.TryGetProperty("available", out var availableElement))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "A field of the agreement is missing.");
        }

        if (!ReadBool(availableElement, "available"))
        {
            var unavailable = ReadExactObject(element, "available", "reason");
            return new WpdV3SeamViewSeam
            {
                Available = false,
                Reason = ReadDisplayText(unavailable["reason"], "reason", allowEmpty: false),
            };
        }

        const int limit = WpdCameraAgentProtocolV3.MaximumSeamViewDimension;
        var fields = ReadExactObject(element, "available", "column", "point", "crops");
        var column = ReadSeamNumber(fields["column"], "column", 0, limit);
        if (column >= pictureWidth)
        {
            throw Violation("InvalidPayload", "The seam column is outside the picture.");
        }

        var pointFields = ReadExactObject(fields["point"], "x", "y");
        var cropElements = ReadArray(fields["crops"], "crops");
        if (cropElements.Count != WpdCameraAgentProtocolV3.SeamViewCropCount)
        {
            throw Violation("InvalidPayload", "The seam view does not have its three crops.");
        }

        var crops = new WpdV3SeamViewCrop[cropElements.Count];
        for (var index = 0; index < crops.Length; index++)
        {
            var crop = ReadExactObject(cropElements[index], "slot", "left", "top", "width", "height", "seamIndex", "label");
            if (ReadChoice(crop["slot"], "slot", WpdCameraAgentProtocolV3.SeamCropSlots) != index)
            {
                throw Violation("InvalidPayload", "The seam crops are not in the agreed order.");
            }

            var left = ReadSeamNumber(crop["left"], "left", 0, limit);
            var top = ReadSeamNumber(crop["top"], "top", 0, limit);
            var cropWidth = ReadSeamNumber(crop["width"], "width", 1, limit);
            var cropHeight = ReadSeamNumber(crop["height"], "height", 1, limit);
            if ((long)left + cropWidth > pictureWidth || (long)top + cropHeight > pictureHeight)
            {
                throw Violation("InvalidPayload", "A seam crop is outside the picture.");
            }

            var seamIndex = ReadSeamNumber(crop["seamIndex"], "seamIndex", 0, limit);
            if (seamIndex >= cropWidth)
            {
                throw Violation("InvalidPayload", "The seam column of a crop is outside the crop.");
            }

            crops[index] = new WpdV3SeamViewCrop
            {
                Slot = (WpdV3SeamCropSlot)index,
                Left = left,
                Top = top,
                Width = cropWidth,
                Height = cropHeight,
                SeamIndex = seamIndex,
                Label = ReadDisplayText(crop["label"], "label", allowEmpty: false),
            };
        }

        return new WpdV3SeamViewSeam
        {
            Available = true,
            Column = column,
            Point = new WpdV3SeamViewPoint
            {
                X = ReadMeasure(pointFields["x"], "x"),
                Y = ReadMeasure(pointFields["y"], "y"),
            },
            Crops = Array.AsReadOnly(crops),
        };
    }

    private static IReadOnlyList<string> ReadSeamViewLines(JsonElement element, string name, bool allowEmpty)
    {
        var elements = ReadArray(element, name);
        if (elements.Count > WpdCameraAgentProtocolV3.MaximumCompositeRows)
        {
            throw Violation("InvalidPayload", $"The list '{name}' is longer than the limit.");
        }

        return Array.AsReadOnly(elements.Select(line => ReadDisplayText(line, name, allowEmpty)).ToArray());
    }

    private static WpdV3SeamViewLabels ReadSeamViewLabels(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "open", "fit", "actual", "twice", "toSeam", "seamShow", "seamHide", "crops", "cropsBack");
        string Word(string name) => ReadDisplayText(fields[name], name, allowEmpty: false);
        return new WpdV3SeamViewLabels
        {
            Open = Word("open"),
            Fit = Word("fit"),
            Actual = Word("actual"),
            Twice = Word("twice"),
            ToSeam = Word("toSeam"),
            SeamShow = Word("seamShow"),
            SeamHide = Word("seamHide"),
            Crops = Word("crops"),
            CropsBack = Word("cropsBack"),
        };
    }

    private static WpdV3SeamViewNotices ReadSeamViewNotices(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "initial", "seamShown", "seamHidden", "cropsShown", "cropsBack", "cropsUnavailable");
        string Word(string name) => ReadDisplayText(fields[name], name, allowEmpty: false);
        return new WpdV3SeamViewNotices
        {
            Initial = Word("initial"),
            SeamShown = Word("seamShown"),
            SeamHidden = Word("seamHidden"),
            CropsShown = Word("cropsShown"),
            CropsBack = Word("cropsBack"),
            CropsUnavailable = Word("cropsUnavailable"),
        };
    }

    /// <summary>
    /// Reads the answer to a press. <paramref name="sent"/> is the press that was sent; the answer must repeat it.
    /// <paramref name="hello"/> is the accepted <c>hello</c>: a <c>PressNotAllowed</c> refusal is given the
    /// sentence that its table holds for the code.
    /// </summary>
    public static WpdV3Reply<WpdV3PressResult> DeserializePressResponse(
        string json,
        string expectedRequestId,
        WpdV3PressResult sent,
        WpdV3HelloResult hello)
    {
        ArgumentNullException.ThrowIfNull(sent);
        ArgumentNullException.ThrowIfNull(hello);
        RequireSentPress(sent);

        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            var codes = sent.Press switch
            {
                WpdV3Press.PrepareRecordingDestination => PreparationPressRefusalCodes,
                WpdV3Press.CameraSettings => CameraSettingsPressRefusalCodes,
                WpdV3Press.Recalibration => RecalibrationPressRefusalCodes,
                WpdV3Press.MoveAfArea => MoveAfAreaPressRefusalCodes,
                WpdV3Press.CaptureOne => CaptureOnePressRefusalCodes,
                WpdV3Press.MoveAfAreaJoined => AfAreaJoinedPressRefusalCodes,
                WpdV3Press.AdjustResult => AdjustResultPressRefusalCodes,
                WpdV3Press.DismissResult => DismissResultPressRefusalCodes,
                WpdV3Press.SwapSides => SwapSidesPressRefusalCodes,
                WpdV3Press.TurnCamera => TurnCameraPressRefusalCodes,
                WpdV3Press.TurnBoth => TurnBothPressRefusalCodes,
                _ => PressRefusalCodes,
            };
            return WpdV3Reply<WpdV3PressResult>.Refused(ReadRefusal(envelope, codes, sent.Press, hello));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.PressAccepted);
        var fields = ReadExactObject(
            envelope.Payload,
            [.. sent.Press switch
            {
                WpdV3Press.CameraSettings => CameraSettingsFieldNames(sent.CameraSettings!),
                WpdV3Press.Recalibration => RecalibrationFieldNames(sent.Recalibration!),
                WpdV3Press.MoveAfArea => MoveAfAreaFieldNames(),
                WpdV3Press.CaptureOne => CaptureOneFieldNames(),
                WpdV3Press.MoveAfAreaJoined => MoveAfAreaJoinedFieldNames(),
                WpdV3Press.AdjustResult => AdjustResultFieldNames(sent.AdjustResult!),
                WpdV3Press.DismissResult => DismissResultFieldNames(),
                WpdV3Press.SwapSides => SwapSidesFieldNames(),
                WpdV3Press.TurnCamera => TurnCameraFieldNames(),
                WpdV3Press.TurnBoth => TurnBothFieldNames(),
                _ => AcceptedFieldNames(sent.Press),
            }]);
        var mismatch = !string.Equals(ReadString(fields["press"], "press"), PressName(sent.Press), StringComparison.Ordinal) ||
            !string.Equals(ReadString(fields["pressId"], "pressId"), sent.PressId, StringComparison.Ordinal);
        switch (sent.Press)
        {
            case WpdV3Press.AutoFocus:
            case WpdV3Press.FocusNear:
            case WpdV3Press.FocusFar:
                mismatch |= ReadString(fields["cameraAlias"], "cameraAlias") != sent.CameraAlias;
                break;
            case WpdV3Press.StepPosition:
                mismatch |= !string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), sent.CameraAlias, StringComparison.Ordinal) ||
                    !string.Equals(ReadString(fields["direction"], "direction"), sent.Direction is { } direction ? DirectionName(direction) : null, StringComparison.Ordinal) ||
                    !string.Equals(ReadString(fields["size"], "size"), sent.Size is { } size ? SizeName(size) : null, StringComparison.Ordinal) ||
                    ReadInt(fields["seenSerial"], "seenSerial") != sent.SeenSerial;
                break;
            case WpdV3Press.CapturePair:
            case WpdV3Press.ReturnToAutomatic:
            case WpdV3Press.AutoAdjust:
                mismatch |= ReadInt(fields["seenSerial"], "seenSerial") != sent.SeenSerial;
                break;
            case WpdV3Press.ReleaseCameraHold:
                mismatch |= ReadInt(fields["seenHoldSerial"], "seenHoldSerial") != sent.SeenHoldSerial;
                break;
            case WpdV3Press.ApproveCaptureSettings:
                mismatch |= ReadInt(fields["seenSettingsSerial"], "seenSettingsSerial") != sent.SeenSettingsSerial;
                break;
            case WpdV3Press.CameraSettings:
                mismatch |= CameraSettingsAnswerDiffers(fields, sent.CameraSettings!);
                break;
            case WpdV3Press.Recalibration:
                mismatch |= RecalibrationAnswerDiffers(fields, sent.Recalibration!);
                break;
            case WpdV3Press.MoveAfArea:
                mismatch |= MoveAfAreaAnswerDiffers(fields, sent.AfArea!);
                break;
            case WpdV3Press.CaptureOne:
                mismatch |= CaptureOneAnswerDiffers(fields, sent);
                break;
            case WpdV3Press.MoveAfAreaJoined:
                mismatch |= MoveAfAreaJoinedAnswerDiffers(fields, sent.AfAreaJoined!);
                break;
            case WpdV3Press.AdjustResult:
                mismatch |= AdjustResultAnswerDiffers(fields, sent.AdjustResult!);
                break;
            case WpdV3Press.DismissResult:
                mismatch |= DismissResultAnswerDiffers(fields, sent.DismissResult!);
                break;
            case WpdV3Press.SwapSides:
                mismatch |= SwapSidesAnswerDiffers(fields, sent.SwapSides!);
                break;
            case WpdV3Press.TurnCamera:
                mismatch |= TurnCameraAnswerDiffers(fields, sent.TurnCamera!);
                break;
            case WpdV3Press.TurnBoth:
                mismatch |= TurnBothAnswerDiffers(fields, sent.TurnBoth!);
                break;
        }

        if (mismatch)
        {
            // An acceptance that names a different press is not an acceptance of this one.
            throw Violation("InvalidPayload", "The Agent accepted a press other than the one that was sent.");
        }

        return WpdV3Reply<WpdV3PressResult>.Accepted(sent);
    }

    /// <summary>
    /// Reads the answer to a frame request. <paramref name="expectedAlias"/> is the camera that was asked for, and
    /// it is one of <paramref name="registeredAliases"/>, the list the Agent gave in <c>hello</c>; an alias that is
    /// empty or malformed, or a list that is, is a fault of the caller.
    /// </summary>
    public static WpdV3Reply<WpdFrameResult> DeserializeFrameResponse(
        string json,
        string expectedRequestId,
        string expectedAlias,
        IReadOnlyList<string> registeredAliases)
    {
        RequireRegisteredAliases(registeredAliases);
        if (!IsValidAlias(expectedAlias) || !registeredAliases.Contains(expectedAlias, StringComparer.Ordinal))
        {
            throw new ArgumentException("The camera that the frame is read against is not a registered camera.", nameof(expectedAlias));
        }

        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdFrameResult>.Refused(ReadRefusal(envelope, FrameRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.LiveFrame);
        var fields = ReadExactObject(
            envelope.Payload, "cameraAlias", "frameNumber", "width", "height", "frameBytes", "frameBase64");

        if (!string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The frame is not from the camera that was asked for.");
        }

        var jpeg = ReadPicture(
            fields,
            WpdCameraAgentProtocolV3.MaximumFrameBytes,
            WpdCameraAgentProtocolV3.MaximumFrameDimension,
            out var frameNumber,
            out var width,
            out var height);
        return WpdV3Reply<WpdFrameResult>.Accepted(new WpdFrameResult
        {
            CameraAlias = expectedAlias,
            FrameNumber = frameNumber,
            Width = width,
            Height = height,
            Jpeg = jpeg,
        });
    }

    public static WpdV3Reply<WpdV3CompositeFrameResult> DeserializeCompositeFrameResponse(
        string json,
        string expectedRequestId)
    {
        using var envelope = ParseEnvelope(json, expectedRequestId);
        if (!envelope.Success)
        {
            return WpdV3Reply<WpdV3CompositeFrameResult>.Refused(
                ReadRefusal(envelope, CompositeFrameRefusalCodes, null, null));
        }

        RequireResultCode(envelope, WpdCameraAgentProtocolV3.ResultCodes.CompositeFrame);
        var fields = ReadExactObject(
            envelope.Payload, "frameNumber", "placementSerial", "width", "height", "seamColumn", "frameBytes", "frameBase64");
        var placementSerial = ReadInt(fields["placementSerial"], "placementSerial");
        if (placementSerial < 0)
        {
            throw Violation("InvalidPayload", "The placement serial is negative.");
        }

        var jpeg = ReadPicture(
            fields,
            WpdCameraAgentProtocolV3.MaximumCompositeFrameBytes,
            WpdCameraAgentProtocolV3.MaximumCompositeFrameDimension,
            out var frameNumber,
            out var width,
            out var height);
        var seamColumn = ReadInt(fields["seamColumn"], "seamColumn");
        if (seamColumn < 0 || seamColumn >= width)
            throw Violation("InvalidPayload", "The seam column is outside the composite picture.");
        return WpdV3Reply<WpdV3CompositeFrameResult>.Accepted(new WpdV3CompositeFrameResult
        {
            FrameNumber = frameNumber,
            PlacementSerial = placementSerial,
            SeamColumn = seamColumn,
            Width = width,
            Height = height,
            Jpeg = jpeg,
        });
    }

    // What a press was sent as is checked as well: an acceptance is read against the fields that were sent, and an
    // empty or undefined one is a fault of the caller, not of the Agent.
    private static void RequireSentPress(WpdV3PressResult sent)
    {
        const string Fault = "What the press was sent as is not a press that the answer can be read against.";
        if (!IsValidPressId(sent.PressId) || !Enum.IsDefined(sent.Press))
        {
            throw new ArgumentException(Fault, nameof(sent));
        }

        var valid = sent.Press switch
        {
            WpdV3Press.StartLive or WpdV3Press.StopLive => true,
            WpdV3Press.AutoFocus or WpdV3Press.FocusNear or WpdV3Press.FocusFar => sent.CameraAlias is not null && IsValidAlias(sent.CameraAlias),
            WpdV3Press.PrepareRecordingDestination =>
                sent.CameraAlias is null && sent.Direction is null && sent.Size is null &&
                sent.SeenSerial is null && sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null && sent.CameraSettings is null &&
                sent.Recalibration is null && sent.AfArea is null,
            WpdV3Press.CameraSettings =>
                sent.CameraSettings is not null && sent.CameraAlias is null && sent.Direction is null && sent.Size is null &&
                sent.SeenSerial is null && sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null && sent.Recalibration is null &&
                sent.AfArea is null && CameraSettingsShapeIsValid(sent.CameraSettings),
            WpdV3Press.Recalibration =>
                sent.Recalibration is not null && sent.CameraSettings is null && sent.CameraAlias is null && sent.Direction is null &&
                sent.Size is null && sent.SeenSerial is null && sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null &&
                sent.AfArea is null && RecalibrationShapeIsValid(sent.Recalibration),
            WpdV3Press.MoveAfArea =>
                sent.AfArea is not null && sent.CameraSettings is null && sent.Recalibration is null && sent.CameraAlias is null &&
                sent.Direction is null && sent.Size is null && sent.SeenSerial is null && sent.SeenHoldSerial is null &&
                sent.SeenSettingsSerial is null && MoveAfAreaShapeIsValid(sent.AfArea),
            WpdV3Press.CaptureOne =>
                sent.CameraAlias is not null && sent.SeenSerial is not null && sent.Direction is null && sent.Size is null &&
                sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null && sent.CameraSettings is null &&
                sent.Recalibration is null && sent.AfArea is null && CaptureOneShapeIsValid(sent),
            WpdV3Press.MoveAfAreaJoined =>
                sent.AfAreaJoined is not null && sent.AfArea is null && sent.CameraSettings is null && sent.Recalibration is null &&
                sent.CameraAlias is null && sent.Direction is null && sent.Size is null && sent.SeenSerial is null &&
                sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null && MoveAfAreaJoinedShapeIsValid(sent.AfAreaJoined),
            WpdV3Press.AdjustResult =>
                sent.AdjustResult is not null && sent.AfAreaJoined is null && sent.AfArea is null && sent.CameraSettings is null &&
                sent.Recalibration is null && sent.CameraAlias is null && sent.Direction is null && sent.Size is null &&
                sent.SeenSerial is null && sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null &&
                AdjustResultShapeIsValid(sent.AdjustResult),
            WpdV3Press.DismissResult =>
                sent.DismissResult is not null && sent.AdjustResult is null && sent.AfAreaJoined is null && sent.AfArea is null &&
                sent.CameraSettings is null && sent.Recalibration is null && sent.CameraAlias is null && sent.Direction is null &&
                sent.Size is null && sent.SeenSerial is null && sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null &&
                DismissResultShapeIsValid(sent.DismissResult),
            WpdV3Press.SwapSides =>
                sent.SwapSides is not null && sent.TurnCamera is null && sent.TurnBoth is null && sent.DismissResult is null &&
                sent.AdjustResult is null && sent.AfAreaJoined is null && sent.AfArea is null && sent.CameraSettings is null &&
                sent.Recalibration is null && sent.CameraAlias is null && sent.Direction is null && sent.Size is null &&
                sent.SeenSerial is null && sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null &&
                SwapSidesShapeIsValid(sent.SwapSides),
            WpdV3Press.TurnCamera =>
                sent.TurnCamera is not null && sent.SwapSides is null && sent.TurnBoth is null && sent.DismissResult is null &&
                sent.AdjustResult is null && sent.AfAreaJoined is null && sent.AfArea is null && sent.CameraSettings is null &&
                sent.Recalibration is null && sent.CameraAlias is null && sent.Direction is null && sent.Size is null &&
                sent.SeenSerial is null && sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null &&
                TurnCameraShapeIsValid(sent.TurnCamera),
            WpdV3Press.TurnBoth =>
                sent.TurnBoth is not null && sent.SwapSides is null && sent.TurnCamera is null && sent.DismissResult is null &&
                sent.AdjustResult is null && sent.AfAreaJoined is null && sent.AfArea is null && sent.CameraSettings is null &&
                sent.Recalibration is null && sent.CameraAlias is null && sent.Direction is null && sent.Size is null &&
                sent.SeenSerial is null && sent.SeenHoldSerial is null && sent.SeenSettingsSerial is null &&
                TurnBothShapeIsValid(sent.TurnBoth),
            WpdV3Press.StepPosition =>
                sent.CameraAlias is not null && IsValidAlias(sent.CameraAlias) && sent.SeenSerial is >= 0 &&
                sent.Direction is { } sentDirection && Enum.IsDefined(sentDirection) &&
                sent.Size is { } sentSize && Enum.IsDefined(sentSize),
            WpdV3Press.CapturePair or WpdV3Press.ReturnToAutomatic or WpdV3Press.AutoAdjust => sent.SeenSerial is >= 0,
            WpdV3Press.ReleaseCameraHold => sent.SeenHoldSerial is >= 1,
            WpdV3Press.ApproveCaptureSettings => sent.SeenSettingsSerial is >= 1,
            _ => false,
        };
        if (!valid)
        {
            throw new ArgumentException(Fault, nameof(sent));
        }
    }

    // The acceptance of a settings press repeats the press: the action and every field the action has.
    private static bool CameraSettingsAnswerDiffers(Dictionary<string, JsonElement> fields, WpdV3CameraSettingsPress sent)
    {
        var differs = ReadChoice(fields["action"], "action", WpdCameraAgentProtocolV3.CameraSettingsActions) != (int)sent.Action;
        if (sent.CameraAlias is not null)
            differs |= !string.Equals(ReadString(fields["cameraAlias"], "cameraAlias"), sent.CameraAlias, StringComparison.Ordinal);
        if (sent.Item.HasValue)
            differs |= ReadChoice(fields["item"], "item", WpdCameraAgentProtocolV3.CameraSettingsItems) != (int)sent.Item.Value;
        if (sent.Entry.HasValue)
            differs |= ReadInt(fields["entry"], "entry") != sent.Entry.Value;
        if (sent.SeenPanelSerial.HasValue)
            differs |= ReadInt(fields["seenPanelSerial"], "seenPanelSerial") != sent.SeenPanelSerial.Value;
        if (sent.SeenViewSerial.HasValue)
            differs |= ReadInt(fields["seenViewSerial"], "seenViewSerial") != sent.SeenViewSerial.Value;
        return differs;
    }

    private static bool CameraSettingsShapeIsValid(WpdV3CameraSettingsPress press)
    {
        try
        {
            RequireCameraSettingsShape(press);
            return true;
        }
        catch (HardwareProtocolViolationException)
        {
            return false;
        }
    }

    // The fields of the payload of an acceptance: the ones of the request, in its order.
    private static string[] AcceptedFieldNames(WpdV3Press press) => press switch
    {
        WpdV3Press.StartLive or WpdV3Press.StopLive or WpdV3Press.PrepareRecordingDestination => ["press", "pressId"],
        WpdV3Press.AutoFocus or WpdV3Press.FocusNear or WpdV3Press.FocusFar => ["press", "pressId", "cameraAlias"],
        WpdV3Press.StepPosition => ["press", "pressId", "cameraAlias", "direction", "size", "seenSerial"],
        WpdV3Press.CapturePair or WpdV3Press.ReturnToAutomatic or WpdV3Press.AutoAdjust => ["press", "pressId", "seenSerial"],
        WpdV3Press.ReleaseCameraHold => ["press", "pressId", "seenHoldSerial"],
        WpdV3Press.ApproveCaptureSettings => ["press", "pressId", "seenSettingsSerial"],
        _ => throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress, "The press is not in the stage 3 table."),
    };

    // ---- pictures ---------------------------------------------------------------------------------

    // Everything cheap is checked first, so that a picture that breaks the agreement is not decoded and never
    // reaches an image decoder.
    private static byte[] ReadPicture(
        Dictionary<string, JsonElement> fields,
        int maximumBytes,
        int maximumDimension,
        out int frameNumber,
        out int width,
        out int height)
    {
        frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        width = ReadInt(fields["width"], "width");
        height = ReadInt(fields["height"], "height");
        var frameBytes = ReadInt(fields["frameBytes"], "frameBytes");
        if (frameNumber < 1 ||
            width < 1 || width > maximumDimension ||
            height < 1 || height > maximumDimension ||
            frameBytes < 4 || frameBytes > maximumBytes)
        {
            throw Violation("InvalidPayload", "The frame number, size or byte count is outside the agreed range.");
        }

        var base64 = ReadString(fields["frameBase64"], "frameBase64");
        if (base64.Length != EncodedLength(frameBytes) || !IsStandardBase64(base64))
        {
            throw Violation("InvalidPayload", "The frame is not standard base64 of the declared length.");
        }

        byte[] jpeg;
        try
        {
            jpeg = Convert.FromBase64String(base64);
        }
        catch (FormatException exception)
        {
            throw Violation("InvalidPayload", "The frame is not valid base64.", exception);
        }

        if (jpeg.Length != frameBytes ||
            jpeg[0] != 0xFF || jpeg[1] != 0xD8 ||
            jpeg[^2] != 0xFF || jpeg[^1] != 0xD9)
        {
            throw Violation("InvalidPayload", "The frame is not a JPEG of the declared length (SOI and EOI).");
        }

        return jpeg;
    }

    // ---- envelope ---------------------------------------------------------------------------------

    private sealed class ParsedEnvelope(JsonDocument document, bool success, string resultCode, JsonElement payload) : IDisposable
    {
        public bool Success { get; } = success;
        public string ResultCode { get; } = resultCode;
        public JsonElement Payload { get; } = payload;

        public void Dispose() => document.Dispose();
    }

    private static ParsedEnvelope ParseEnvelope(string json, string expectedRequestId)
    {
        RequireRequestIdShape(expectedRequestId);
        if (string.IsNullOrEmpty(json) ||
            Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocolV3.MaximumResponseBytes)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.MalformedEnvelope, "The response size is invalid.");
        }

        JsonDocument document;
        try
        {
            document = JsonDocument.Parse(json, new JsonDocumentOptions
            {
                AllowTrailingCommas = false,
                CommentHandling = JsonCommentHandling.Disallow,
                MaxDepth = WpdCameraAgentProtocolV3.MaximumJsonDepth,
            });
        }
        catch (JsonException exception)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.MalformedEnvelope, "The response is malformed.", exception);
        }

        try
        {
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
            {
                throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.MalformedEnvelope, "The response is not an object.");
            }

            var fields = ReadExactObject(root, EnvelopeFields);

            if (fields["simulation"].ValueKind is not (JsonValueKind.True or JsonValueKind.False) ||
                fields["success"].ValueKind is not (JsonValueKind.True or JsonValueKind.False))
            {
                throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "An envelope field has the wrong type.");
            }

            // An envelope of another version (a v2 Agent refusing a v3 request with its own refusal, a v1 Agent's
            // answer) is not a v3 answer: this is where a client learns that the versions do not match, and it stops.
            if (!string.Equals(ReadString(fields["schemaVersion"], "schemaVersion"), WpdCameraAgentProtocolV3.SchemaVersion, StringComparison.Ordinal) ||
                !string.Equals(ReadString(fields["marker"], "marker"), WpdCameraAgentProtocolV3.Marker, StringComparison.Ordinal) ||
                fields["simulation"].GetBoolean())
            {
                throw Violation(
                    WpdCameraAgentProtocolV3.RefusalCodes.ProtocolRequired,
                    "The response is not the WPD dual v3 protocol.");
            }

            var requestId = ReadString(fields["requestId"], "requestId");
            var success = fields["success"].GetBoolean();
            var resultCode = ReadString(fields["resultCode"], "resultCode");
            var payload = fields["payload"];
            if (payload.ValueKind != JsonValueKind.Object)
            {
                throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "The payload must be an object.");
            }

            var echoesRequest = string.Equals(requestId, expectedRequestId, StringComparison.Ordinal);
            var isRejectedAnswer = !success &&
                string.Equals(requestId, WpdCameraAgentProtocolV3.RejectedRequestId, StringComparison.Ordinal) &&
                RejectedAnswerCodes.Contains(resultCode, StringComparer.Ordinal);
            if (!echoesRequest && !isRejectedAnswer)
            {
                throw Violation("RequestIdMismatch", "The response does not match the request.");
            }

            return new ParsedEnvelope(document, success, resultCode, payload);
        }
        catch
        {
            document.Dispose();
            throw;
        }
    }

    private static void RequireResultCode(ParsedEnvelope envelope, string expected)
    {
        if (!string.Equals(envelope.ResultCode, expected, StringComparison.Ordinal))
        {
            throw Violation("UnexpectedResultCode", "A successful response has the wrong result code.");
        }
    }

    // Check 1: a PressNotAllowed answer has a code, and the code is one of the press that was sent. Every other
    // refusal has the sentence of its code and nothing else.
    private static WpdV3Refusal ReadRefusal(
        ParsedEnvelope envelope,
        string[] allowedCodes,
        WpdV3Press? sentPress,
        WpdV3HelloResult? hello)
    {
        if (!allowedCodes.Contains(envelope.ResultCode, StringComparer.Ordinal))
        {
            // A code this document does not define for this operation is not a refusal to interpret.
            throw Violation("UnexpectedResultCode", "The refusal code is not defined for this operation.");
        }

        var isPressNotAllowed = string.Equals(
            envelope.ResultCode, WpdCameraAgentProtocolV3.RefusalCodes.PressNotAllowed, StringComparison.Ordinal);
        var fields = isPressNotAllowed
            ? ReadExactObject(envelope.Payload, "detail", "code")
            : ReadExactObject(envelope.Payload, "detail");
        var detail = ReadText(fields["detail"], "detail", WpdCameraAgentProtocolV3.MaximumDetailBytes);
        if (!WpdCameraAgentProtocolV3.RefusalDetails.TryGetValue(envelope.ResultCode, out var fixedSentence) ||
            !string.Equals(detail, fixedSentence, StringComparison.Ordinal))
        {
            // The sentence is the one of the code. Anything else could repeat a value of the request.
            throw Violation("InvalidPayload", "The refusal sentence is not the fixed sentence of its code.");
        }

        if (!isPressNotAllowed)
        {
            return new WpdV3Refusal { ResultCode = envelope.ResultCode, Detail = detail };
        }

        if (sentPress is null || hello is null)
        {
            throw Violation("UnexpectedResultCode", "The refusal code is not defined for this operation.");
        }

        var code = ReadString(fields["code"], "code");
        IReadOnlyList<string> pressCodes = sentPress.Value switch
        {
            WpdV3Press.PrepareRecordingDestination => PreparationPressNotAllowedCodes,
            WpdV3Press.CameraSettings => WpdCameraAgentProtocolV3.CameraSettingsPressCodes,
            _ => WpdCameraAgentProtocolV3.PressCodes[PressName(sentPress.Value)],
        };
        if (!pressCodes.Contains(code, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The reason code is not one of the codes of the press that was sent.");
        }

        // The refusal of the recalibration has no sentence of the table of hello: its reason is a row of the calibration, which the screen
        // reads again after the answer. The code is checked against the codes of the press above and no sentence is looked up.
        if (sentPress.Value == WpdV3Press.Recalibration)
        {
            return new WpdV3Refusal { ResultCode = envelope.ResultCode, Detail = detail, Code = code, Text = null };
        }

        // The sentence is the Agent's own, from the table of hello. Nothing here makes a sentence from the code.
        var entry = hello.PressRefusals.FirstOrDefault(row => string.Equals(row.Code, code, StringComparison.Ordinal));
        if (entry is null)
        {
            throw Violation("InvalidPayload", "The Agent's table of refusal sentences has no sentence for the reason code.");
        }

        return new WpdV3Refusal
        {
            ResultCode = envelope.ResultCode,
            Detail = detail,
            Code = code,
            Text = entry.Text,
        };
    }

    private static WpdCameraStatus ReadCameraStatus(JsonElement element, string expectedAlias)
    {
        var fields = ReadExactObject(element, "alias", "state", "frameCount", "frameAgeMs", "failureText");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The state lists the cameras in a different order than hello.");
        }

        var state = ReadString(fields["state"], "state") switch
        {
            WpdCameraAgentProtocol.CameraStateNames.Stopped => WpdCameraState.Stopped,
            WpdCameraAgentProtocol.CameraStateNames.Starting => WpdCameraState.Starting,
            WpdCameraAgentProtocol.CameraStateNames.Live => WpdCameraState.Live,
            WpdCameraAgentProtocol.CameraStateNames.Stopping => WpdCameraState.Stopping,
            WpdCameraAgentProtocol.CameraStateNames.Failed => WpdCameraState.Failed,
            _ => throw Violation("InvalidPayload", "The camera state is not one of the agreed codes."),
        };

        var frameCount = ReadInt(fields["frameCount"], "frameCount");
        if (frameCount < 0)
        {
            throw Violation("InvalidPayload", "The frame count is negative.");
        }

        int? frameAgeMs;
        if (fields["frameAgeMs"].ValueKind == JsonValueKind.Null)
        {
            frameAgeMs = null;
        }
        else
        {
            frameAgeMs = ReadInt(fields["frameAgeMs"], "frameAgeMs");
            if (frameAgeMs < 0)
            {
                throw Violation("InvalidPayload", "The frame age is negative.");
            }
        }

        if ((frameCount == 0) != (frameAgeMs is null))
        {
            throw Violation("InvalidPayload", "The frame age is null exactly when no frame has been decoded.");
        }

        // The failure text is shown with the camera's own tab; it follows the text rules and may name the alias.
        var failureText = ReadText(fields["failureText"], "failureText", WpdCameraAgentProtocolV3.MaximumTextBytes);
        if ((state == WpdCameraState.Failed) != (failureText.Length > 0))
        {
            throw Violation("InvalidPayload", "The failure text is present exactly when the camera has failed.");
        }

        return new WpdCameraStatus
        {
            Alias = expectedAlias,
            State = state,
            FrameCount = frameCount,
            FrameAgeMs = frameAgeMs,
            FailureText = failureText,
        };
    }

    private static WpdV3PressStatus ReadPressStatus(JsonElement element, int index)
    {
        var fields = ReadExactObject(element, "press", "allowed", "reason");
        if (!string.Equals(ReadString(fields["press"], "press"), WpdCameraAgentProtocolV3.PressNames.Required[index], StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The state lists the presses in a different order than hello.");
        }

        var allowed = ReadBool(fields["allowed"], "allowed");
        var reason = ReadDisplayText(fields["reason"], "reason", allowEmpty: true);
        if (allowed == (reason.Length > 0))
        {
            throw Violation("InvalidPayload", "The reason is present exactly when the press is not allowed.");
        }

        return new WpdV3PressStatus
        {
            Press = (WpdV3Press)index,
            Allowed = allowed,
            Reason = reason,
        };
    }

    private static WpdV3Composite ReadComposite(JsonElement element)
    {
        var fields = ReadExactObject(element, "status", "unconfirmed", "frameNumber", "rows");
        var status = (WpdV3CompositeStatus)ReadChoice(fields["status"], "status", WpdCameraAgentProtocolV3.CompositeStatuses);

        if (!ReadBool(fields["unconfirmed"], "unconfirmed"))
        {
            throw Violation("InvalidPayload", "The composite is not marked unconfirmed.");
        }

        var frameNumber = ReadInt(fields["frameNumber"], "frameNumber");
        if (frameNumber < 0 || (frameNumber == 0) != (status == WpdV3CompositeStatus.Unavailable))
        {
            throw Violation("InvalidPayload", "The composite frame number and the composite status disagree.");
        }

        var rowElements = ReadArray(fields["rows"], "rows");
        if (rowElements.Count is < 1 or > WpdCameraAgentProtocolV3.MaximumCompositeRows)
        {
            throw Violation("InvalidPayload", "The number of composite rows is outside the allowed range.");
        }

        var rows = ReadRows(fields["rows"], "rows", allowAlias: false);
        if (rows.Select(row => row.Kind).Distinct(StringComparer.Ordinal).Count() != rows.Count)
        {
            throw Violation("InvalidPayload", "A composite row kind is listed twice.");
        }

        if (!string.Equals(rows[0].Kind, "unconfirmed", StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The first composite row is not the unconfirmed row.");
        }

        return new WpdV3Composite
        {
            Status = status,
            Unconfirmed = true,
            FrameNumber = frameNumber,
            Rows = rows,
        };
    }

    private static WpdV3Placement ReadPlacement(JsonElement element)
    {
        var fields = ReadExactObject(element, "source", "serial");
        var source = (WpdV3PlacementSource)ReadChoice(fields["source"], "source", WpdCameraAgentProtocolV3.PlacementSources);

        // Check 10 (first half): a placement that was never read has serial 0.
        var serial = ReadInt(fields["serial"], "serial");
        if (serial < 0 || (source == WpdV3PlacementSource.None && serial != 0))
        {
            throw Violation("InvalidPayload", "The placement serial is negative, or not 0 while the source is none.");
        }

        return new WpdV3Placement { Source = source, Serial = serial };
    }

    private static WpdV3LevelEntry ReadLevelEntry(JsonElement element, string expectedAlias)
    {
        var fields = ReadExactObject(element, "alias", "position", "mark", "text", "photoTilt");
        if (!string.Equals(ReadString(fields["alias"], "alias"), expectedAlias, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The level entries are not in the order of the cameras.");
        }

        return new WpdV3LevelEntry
        {
            Alias = expectedAlias,
            Position = ReadDisplayText(fields["position"], "position", allowEmpty: false),
            Mark = (WpdV3LevelMark)ReadChoice(fields["mark"], "mark", WpdCameraAgentProtocolV3.LevelMarks),
            Text = ReadDisplayText(fields["text"], "text", allowEmpty: false),
            PhotoTilt = ReadPhotoTilt(fields["photoTilt"]),
        };
    }

    // Check 12: no state means no figure and no text; an old mark is a mark of a state.
    private static WpdV3PhotoTilt ReadPhotoTilt(JsonElement element)
    {
        var fields = ReadExactObject(element, "state", "figure", "old", "text");
        var state = (WpdV3PhotoTiltState)ReadChoice(fields["state"], "state", WpdCameraAgentProtocolV3.PhotoTiltStates);
        var figure = (WpdV3PhotoTiltFigure)ReadChoice(fields["figure"], "figure", WpdCameraAgentProtocolV3.PhotoTiltFigures);
        var old = ReadBool(fields["old"], "old");
        var lines = ReadArray(fields["text"], "text")
            .Select(line => ReadDisplayText(line, "text", allowEmpty: false))
            .ToList();
        if (lines.Count > 2)
        {
            throw Violation("InvalidPayload", "A photo tilt mark has at most two lines.");
        }

        if (state == WpdV3PhotoTiltState.None)
        {
            if (figure != WpdV3PhotoTiltFigure.None || lines.Count != 0 || old)
            {
                throw Violation("InvalidPayload", "A photo tilt mark without a state has no figure, no text and is not old.");
            }
        }
        else if (lines.Count == 0)
        {
            throw Violation("InvalidPayload", "A photo tilt mark with a state has text.");
        }

        return new WpdV3PhotoTilt { State = state, Figure = figure, Old = old, Text = lines };
    }

    private static WpdV3Capture ReadCapture(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var fields = ReadExactObject(element, "status", "rows", "allowed", "result");
        var status = (WpdV3CaptureStatus)ReadChoice(fields["status"], "status", WpdCameraAgentProtocolV3.CaptureStatuses);
        var rows = ReadRows(fields["rows"], "rows", allowAlias: false);

        var allowedFields = ReadExactObject(fields["allowed"], "allowed", "code", "reason");
        var allowed = ReadBool(allowedFields["allowed"], "allowed");
        var code = ReadString(allowedFields["code"], "code");
        var reason = ReadDisplayText(allowedFields["reason"], "reason", allowEmpty: true);
        if (allowed != (code.Length == 0) ||
            allowed == (reason.Length > 0) ||
            (!allowed && !WpdCameraAgentProtocolV3.PressCodes[WpdCameraAgentProtocolV3.PressNames.CapturePair].Contains(code, StringComparer.Ordinal)))
        {
            throw Violation("InvalidPayload", "The capture permission has a code and a reason exactly when it is not allowed, and the code is one of the capture codes.");
        }

        // Check 9: the result is there exactly when the capture ended.
        WpdV3CaptureResult? result = null;
        if (fields["result"].ValueKind == JsonValueKind.Null)
        {
            if (status == WpdV3CaptureStatus.Ended)
            {
                throw Violation("InvalidPayload", "A capture that ended has a result.");
            }
        }
        else
        {
            if (status != WpdV3CaptureStatus.Ended)
            {
                throw Violation("InvalidPayload", "A capture that has not ended has no result.");
            }

            result = ReadResult(fields["result"], registeredAliases);
        }

        return new WpdV3Capture
        {
            Status = status,
            Rows = rows,
            Allowed = new WpdV3CaptureAllowed { Allowed = allowed, Code = code, Reason = reason },
            Result = result,
        };
    }

    private static WpdV3CaptureResult ReadResult(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        // The field oneCamera (#351) is there only in the result of a capture of one camera. A result without it has the nine fields it
        // always had, and is read as it always was.
        var hasOneCamera = element.ValueKind == JsonValueKind.Object && element.TryGetProperty("oneCamera", out _);

        // The field revision (#445) is there only in the result of a composite made again from the saved photos, as its last field. No
        // result has both oneCamera and revision: with both, the field that is not in the list below is an extra field.
        var hasRevision = element.ValueKind == JsonValueKind.Object && element.TryGetProperty("revision", out _);
        var names = new List<string>
        {
            "runId", "kind", "cameraSide", "rows", "choices", "warnings", "record", "images", "seamColumn",
        };
        if (hasOneCamera)
        {
            names.Add("oneCamera");
        }
        else if (hasRevision)
        {
            names.Add("revision");
        }

        var fields = ReadExactObject(element, [.. names]);

        // Check 14: the run ID has its form; it is a structural field and is read as it is.
        var runId = ReadString(fields["runId"], "runId");
        if (!IsValidRunId(runId))
        {
            throw Violation("InvalidPayload", "The run ID is not run-<digits>-<digits>.");
        }

        var kind = (WpdV3ResultKind)ReadChoice(fields["kind"], "kind", WpdCameraAgentProtocolV3.ResultKinds);
        var cameraSide = (WpdV3CameraSide)ReadChoice(fields["cameraSide"], "cameraSide", WpdCameraAgentProtocolV3.CameraSides);
        var rows = ReadRows(fields["rows"], "rows", allowAlias: false);

        var choiceElements = ReadArray(fields["choices"], "choices");
        var choices = new List<WpdV3Choice>(choiceElements.Count);
        foreach (var choiceElement in choiceElements)
        {
            var choice = (WpdV3Choice)ReadChoice(choiceElement, "choices", WpdCameraAgentProtocolV3.Choices);
            if (choices.Contains(choice))
            {
                throw Violation("InvalidPayload", "A choice is listed twice.");
            }

            choices.Add(choice);
        }

        var warnings = ReadWarnings(fields["warnings"]);
        var record = ReadRecord(fields["record"]);
        var images = ReadImages(fields["images"], registeredAliases);

        int? seamColumn = null;
        if (fields["seamColumn"].ValueKind != JsonValueKind.Null)
        {
            seamColumn = ReadInt(fields["seamColumn"], "seamColumn");
            if (seamColumn < 0)
            {
                throw Violation("InvalidPayload", "The seam column is negative.");
            }
        }

        var result = new WpdV3CaptureResult
        {
            RunId = runId,
            Kind = kind,
            CameraSide = cameraSide,
            Rows = rows,
            Choices = choices,
            Warnings = warnings,
            Record = record,
            Images = images,
            SeamColumn = seamColumn,
            OneCamera = hasOneCamera ? ReadOneCameraAlias(fields["oneCamera"]) : null,
            Revision = hasRevision ? ReadResultRevision(fields["revision"]) : null,
        };
        RequireResultAgrees(result);
        RequireOneCameraResult(result, registeredAliases);
        if (result.Revision is not null && result.Kind != WpdV3ResultKind.Composite)
        {
            throw Violation("InvalidPayload", "A version is there only for a composite.");
        }

        return result;
    }

    // The version of a composite made again from the saved photos (#445): a whole number from 2 to 999.
    private static int ReadResultRevision(JsonElement element)
    {
        var revision = ReadInt(element, "revision");
        if (revision is < 2 or > WpdCameraAgentProtocolV3.MaximumResultRevision)
        {
            throw Violation("InvalidPayload", "The version of a result is not a whole number from 2 to 999.");
        }

        return revision;
    }

    private static List<WpdV3Warning> ReadWarnings(JsonElement element)
    {
        var elements = ReadArray(element, "warnings");
        var warnings = new List<WpdV3Warning>(elements.Count);
        foreach (var warningElement in elements)
        {
            var fields = ReadExactObject(warningElement, "code", "text");
            var code = ReadString(fields["code"], "code");
            if (!WpdCameraAgentProtocolV3.WarningCodes.Contains(code, StringComparer.Ordinal) ||
                warnings.Any(existing => string.Equals(existing.Code, code, StringComparison.Ordinal)))
            {
                throw Violation("InvalidPayload", "A warning code is not one of the agreed codes, or is listed twice.");
            }

            warnings.Add(new WpdV3Warning
            {
                Code = code,
                Text = ReadDisplayText(fields["text"], "text", allowEmpty: false),
            });
        }

        return warnings;
    }

    private static WpdV3Record ReadRecord(JsonElement element)
    {
        var fields = ReadExactObject(
            element, "decision", "gate", "tolerance", "lastResort", "photoCorrection", "pastDeadline", "overLine");

        var decision = ReadString(fields["decision"], "decision");
        if (!WpdCameraAgentProtocolV3.Decisions.Contains(decision, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The decision is not one of the agreed codes.");
        }

        WpdV3Gate? gate = null;
        if (fields["gate"].ValueKind != JsonValueKind.Null)
        {
            var gateFields = ReadExactObject(fields["gate"], "maxPx", "linePx");
            gate = new WpdV3Gate
            {
                MaxPx = gateFields["maxPx"].ValueKind == JsonValueKind.Null ? null : ReadMeasure(gateFields["maxPx"], "maxPx"),
                LinePx = ReadMeasure(gateFields["linePx"], "linePx"),
            };
        }

        WpdV3Tolerance? tolerance = null;
        if (fields["tolerance"].ValueKind != JsonValueKind.Null)
        {
            var toleranceFields = ReadExactObject(fields["tolerance"], "px", "source");
            var source = ReadString(toleranceFields["source"], "source");
            if (!ToleranceSourcePattern().IsMatch(source))
            {
                throw Violation("InvalidPayload", "The tolerance source is not 1 to 32 letters and hyphens.");
            }

            tolerance = new WpdV3Tolerance { Px = ReadMeasure(toleranceFields["px"], "px"), Source = source };
        }

        var lastResort = ReadString(fields["lastResort"], "lastResort");
        if (!LastResortPattern().IsMatch(lastResort))
        {
            throw Violation("InvalidPayload", "The last resort is not empty and not a code.");
        }

        var photoCorrection = ReadString(fields["photoCorrection"], "photoCorrection");
        if (!WpdCameraAgentProtocolV3.PhotoCorrectionCodes.Contains(photoCorrection, StringComparer.Ordinal))
        {
            throw Violation("InvalidPayload", "The photo correction is not one of the agreed codes.");
        }

        return new WpdV3Record
        {
            Decision = decision,
            Gate = gate,
            Tolerance = tolerance,
            LastResort = lastResort,
            PhotoCorrection = photoCorrection,
            PastDeadline = ReadBool(fields["pastDeadline"], "pastDeadline"),
            OverLine = ReadBool(fields["overLine"], "overLine"),
        };
    }

    // Check 7 (first half) and check 14: the shape of each image. The composite has no camera, an original has a
    // registered one, the digest is 64 hex digits and is kept out of every sentence.
    private static List<WpdV3Image> ReadImages(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var elements = ReadArray(element, "images");
        if (elements.Count > WpdCameraAgentProtocolV3.MaximumImages)
        {
            throw Violation("InvalidPayload", "There are more images than the agreed limit.");
        }

        var images = new List<WpdV3Image>(elements.Count);
        foreach (var imageElement in elements)
        {
            var fields = ReadExactObject(imageElement, "role", "cameraAlias", "sha256", "bytes");
            var role = (WpdV3ImageRole)ReadChoice(fields["role"], "role", WpdCameraAgentProtocolV3.ImageRoles);

            string? alias = null;
            if (fields["cameraAlias"].ValueKind != JsonValueKind.Null)
            {
                alias = ReadString(fields["cameraAlias"], "cameraAlias");
            }

            if ((role == WpdV3ImageRole.Composite) != (alias is null) ||
                (alias is not null && !registeredAliases.Contains(alias, StringComparer.Ordinal)))
            {
                throw Violation("InvalidPayload", "An image has a camera exactly when it is an original, and the camera is a registered one.");
            }

            var digest = ReadString(fields["sha256"], "sha256");
            if (!IsValidSha256(digest))
            {
                throw Violation("InvalidPayload", "The digest of an image is not 64 hex digits.");
            }

            var bytes = ReadInt(fields["bytes"], "bytes");
            if (bytes < 1)
            {
                throw Violation("InvalidPayload", "The byte count of an image is not positive.");
            }

            images.Add(new WpdV3Image { Role = role, CameraAlias = alias, Sha256 = digest, Bytes = bytes });
        }

        return images;
    }

    private static List<WpdV3Hold> ReadHolds(JsonElement element, IReadOnlyList<string> registeredAliases)
    {
        var elements = ReadArray(element, "holds");
        if (elements.Count > WpdCameraAgentProtocolV3.MaximumHolds)
        {
            throw Violation("InvalidPayload", "There are more holds than the agreed limit.");
        }

        var holds = new List<WpdV3Hold>(elements.Count);
        foreach (var holdElement in elements)
        {
            var fields = ReadExactObject(
                holdElement, "alias", "kind", "cause", "holdSerial", "rows", "resultRows", "action", "confirm");

            string? alias = null;
            if (fields["alias"].ValueKind != JsonValueKind.Null)
            {
                alias = ReadString(fields["alias"], "alias");
                if (!registeredAliases.Contains(alias, StringComparer.Ordinal))
                {
                    throw Violation("InvalidPayload", "A hold names a camera that is not registered.");
                }
            }

            var kind = (WpdV3HoldKind)ReadChoice(fields["kind"], "kind", WpdCameraAgentProtocolV3.HoldKinds);
            WpdV3HoldCause? cause = null;
            if (fields["cause"].ValueKind != JsonValueKind.Null)
            {
                cause = (WpdV3HoldCause)ReadChoice(fields["cause"], "cause", WpdCameraAgentProtocolV3.HoldCauses);
            }

            var holdSerial = ReadInt(fields["holdSerial"], "holdSerial");
            if (holdSerial < 1)
            {
                throw Violation("InvalidPayload", "A hold serial is 1 to 2,147,483,647.");
            }

            // The text of a hold may name its camera, so the button and the dialog read the same word.
            holds.Add(new WpdV3Hold
            {
                Alias = alias,
                Kind = kind,
                Cause = cause,
                HoldSerial = holdSerial,
                Rows = ReadRows(fields["rows"], "rows", allowAlias: true),
                ResultRows = ReadRows(fields["resultRows"], "resultRows", allowAlias: true),
                Action = ReadHoldText(fields["action"], "action"),
                Confirm = ReadConfirm(fields["confirm"], allowAlias: true),
            });
        }

        return holds;
    }

    private static WpdV3Settings ReadSettings(JsonElement element)
    {
        var fields = ReadExactObject(element, "status", "settingsSerial", "rows", "action", "confirm");
        return new WpdV3Settings
        {
            Status = (WpdV3SettingsStatus)ReadChoice(fields["status"], "status", WpdCameraAgentProtocolV3.SettingsStatuses),
            SettingsSerial = ReadInt(fields["settingsSerial"], "settingsSerial"),
            Rows = ReadRows(fields["rows"], "rows", allowAlias: false),
            Action = ReadDisplayText(fields["action"], "action", allowEmpty: false),
            Confirm = ReadConfirm(fields["confirm"], allowAlias: false),
        };
    }

    private static WpdV3Confirm ReadConfirm(JsonElement element, bool allowAlias)
    {
        var fields = ReadExactObject(element, "text", "accept", "cancel");
        string Sentence(string name) => allowAlias
            ? ReadHoldText(fields[name], name)
            : ReadDisplayText(fields[name], name, allowEmpty: false);
        return new WpdV3Confirm { Text = Sentence("text"), Accept = Sentence("accept"), Cancel = Sentence("cancel") };
    }

    // ---- the checks that tie fields together (the numbers are those of the document's list) --------

    private static bool IsCaptureRunning(WpdV3CaptureStatus status) =>
        status is WpdV3CaptureStatus.StoppingLive or WpdV3CaptureStatus.Capturing or WpdV3CaptureStatus.Composing;

    private static void RequireStateAgrees(WpdV3StateResult state)
    {
        var capturePress = state.Presses[(int)WpdV3Press.CapturePair];
        var captureRunning = IsCaptureRunning(state.Capture.Status);
        foreach (var (row, camera) in state.Focus.Zip(state.Cameras))
        {
            if ((row.AutoFocus.Allowed || row.Near.Allowed || row.Far.Allowed) &&
                (camera.State != WpdCameraState.Live || captureRunning || row.Status is WpdV3FocusStatus.Running or WpdV3FocusStatus.Uncertain))
                throw Violation("InvalidPayload", "The focus permissions conflict with the camera state.");
        }
        if (state.Presses[(int)WpdV3Press.AutoFocus].Allowed != state.Focus.Any(row => row.AutoFocus.Allowed) ||
            state.Presses[(int)WpdV3Press.FocusNear].Allowed != state.Focus.Any(row => row.Near.Allowed) ||
            state.Presses[(int)WpdV3Press.FocusFar].Allowed != state.Focus.Any(row => row.Far.Allowed))
            throw Violation("InvalidPayload", "The focus permissions disagree with the press table.");

        // Check 3: the permission of the capture is the CapturePair row of the presses.
        if (state.Capture.Allowed.Allowed != capturePress.Allowed ||
            !string.Equals(state.Capture.Allowed.Reason, capturePress.Reason, StringComparison.Ordinal))
        {
            throw Violation("InvalidPayload", "The capture permission is not the CapturePair row of the presses.");
        }

        // Check 4: holds and the permission of the capture. While a capture runs it is the running capture that
        // refuses (the holds are not listed); otherwise an unreadable place of the holds, then any hold, refuses.
        if (captureRunning)
        {
            if (state.Holds.Count != 0 ||
                state.Capture.Allowed.Allowed ||
                !string.Equals(state.Capture.Allowed.Code, "captureRunning", StringComparison.Ordinal))
            {
                throw Violation("InvalidPayload", "While a capture runs no hold is listed and the capture is refused with captureRunning.");
            }
        }
        else if (!state.HoldsReadable)
        {
            if (state.Holds.Count != 0 ||
                state.Capture.Allowed.Allowed ||
                !string.Equals(state.Capture.Allowed.Code, "holdRecordUnreadable", StringComparison.Ordinal) ||
                state.Presses[(int)WpdV3Press.ReleaseCameraHold].Allowed)
            {
                throw Violation("InvalidPayload", "When the holds cannot be read none is listed, the capture is refused with holdRecordUnreadable and no hold can be released.");
            }
        }
        else if (state.Holds.Count > 0 &&
                 (state.Capture.Allowed.Allowed || !string.Equals(state.Capture.Allowed.Code, "cameraHold", StringComparison.Ordinal)))
        {
            throw Violation("InvalidPayload", "While a hold is listed the capture is refused with cameraHold.");
        }

        RequireHoldsAgree(state.Holds);

        // Check 13: while a capture runs, StopLive is the only press that can be taken.
        if (captureRunning)
        {
            foreach (var press in state.Presses)
            {
                if (press.Press != WpdV3Press.StopLive && press.Allowed)
                {
                    throw Violation("InvalidPayload", "While a capture runs every press but StopLive is refused.");
                }
            }
        }

        // Check 10 (second half): the return to the automatic position is for a hand-moved position, with all
        // cameras live, outside a capture.
        if (state.Presses[(int)WpdV3Press.ReturnToAutomatic].Allowed &&
            (state.Placement.Source != WpdV3PlacementSource.Manual ||
             captureRunning ||
             !state.Cameras.All(camera => camera.State == WpdCameraState.Live)))
        {
            throw Violation("InvalidPayload", "ReturnToAutomatic is allowed only for a hand-moved position, with all cameras live and no capture running.");
        }

        // Check 16: the estimate button is for a running live, outside a capture.
        if (state.Presses[(int)WpdV3Press.AutoAdjust].Allowed &&
            (captureRunning || !state.Cameras.All(camera => camera.State == WpdCameraState.Live)))
        {
            throw Violation("InvalidPayload", "AutoAdjust is allowed only with all cameras live and no capture running.");
        }

        // Check 11: the serial of the settings is 0 exactly when they were not read.
        var unread = state.Settings.Status == WpdV3SettingsStatus.Unread;
        if (unread != (state.Settings.SettingsSerial == 0) || state.Settings.SettingsSerial < 0)
        {
            throw Violation("InvalidPayload", "The settings serial is 0 exactly when the settings were not read.");
        }
    }

    // Check 5.
    private static void RequireHoldsAgree(IReadOnlyList<WpdV3Hold> holds)
    {
        if (holds.Select(hold => hold.HoldSerial).Distinct().Count() != holds.Count)
        {
            throw Violation("InvalidPayload", "Two holds have the same serial.");
        }

        var groupHolds = 0;
        var seen = new HashSet<(string?, WpdV3HoldKind)>();
        foreach (var hold in holds)
        {
            var kindName = WpdCameraAgentProtocolV3.HoldKinds[(int)hold.Kind];
            var isGroupKind = WpdCameraAgentProtocolV3.GroupHoldKinds.Contains(kindName, StringComparer.Ordinal);
            if (hold.Alias is null)
            {
                groupHolds++;
                if (!isGroupKind || hold.Cause is not null)
                {
                    throw Violation("InvalidPayload", "A hold of the group has a group kind and no cause.");
                }
            }
            else if (isGroupKind || hold.Cause is null)
            {
                throw Violation("InvalidPayload", "A hold of a camera has a camera kind and a cause.");
            }

            if (!seen.Add((hold.Alias, hold.Kind)))
            {
                throw Violation("InvalidPayload", "A camera has the same kind of hold twice.");
            }
        }

        if (groupHolds > 1 ||
            (holds.Count > 1 && holds.Any(hold => hold.Kind is WpdV3HoldKind.RecordsMissing or WpdV3HoldKind.RegistrationChanged)))
        {
            throw Violation("InvalidPayload", "At most one hold of the group is listed, and the two that move everything stand alone.");
        }
    }

    // Checks 6, 7, 8 and 14 of a result. The comparisons of the gate are made here and only here; the types carry
    // the numbers as they came and make no comparison of their own.
    private static void RequireResultAgrees(WpdV3CaptureResult result)
    {
        var isComposite = result.Kind == WpdV3ResultKind.Composite;

        // Check 6.
        if (isComposite != result.Choices.Contains(WpdV3Choice.Output) ||
            (result.Warnings.Count > 0 && !isComposite) ||
            (result.Choices.Contains(WpdV3Choice.Calibrate) && result.Kind != WpdV3ResultKind.OriginalsOnly) ||
            !result.Choices.Contains(WpdV3Choice.Retake))
        {
            throw Violation("InvalidPayload", "The choices and the warnings do not agree with the kind of the result.");
        }

        // Check 7 (second half).
        var composites = result.Images.Count(image => image.Role == WpdV3ImageRole.Composite);
        if (composites != (isComposite ? 1 : 0))
        {
            throw Violation("InvalidPayload", "A result has a composite image exactly when it is a composite.");
        }

        var originals = result.Images.Where(image => image.Role == WpdV3ImageRole.Original).Select(image => image.CameraAlias).ToList();
        if (originals.Distinct(StringComparer.Ordinal).Count() != originals.Count)
        {
            throw Violation("InvalidPayload", "Two originals are of the same camera.");
        }

        // Check 8.
        if (result.Record.PastDeadline != (result.CameraSide == WpdV3CameraSide.Deadline))
        {
            throw Violation("InvalidPayload", "The deadline of the record and the camera side disagree.");
        }

        var hasGate = result.Record.Gate is not null;
        if (isComposite != hasGate || isComposite != (result.Record.Tolerance is not null) || isComposite != (result.SeamColumn is not null))
        {
            throw Violation("InvalidPayload", "A composite has a gate, a tolerance and a seam column, and any other result has none.");
        }

        if (!isComposite)
        {
            return;
        }

        var gate = result.Record.Gate!;
        var tolerance = result.Record.Tolerance!;
        var hasUnmeasuredWarning = result.Warnings.Any(
            warning => warning.Code is "seam-unmeasurable" or "gate-not-run");
        var hasDisplacementWarning = result.Warnings.Any(warning => warning.Code == "seam-displacement");
        if (gate.MaxPx is null)
        {
            if (!hasUnmeasuredWarning || result.Record.OverLine || hasDisplacementWarning)
            {
                throw Violation("InvalidPayload", "A gate that measured nothing has a warning that says so, is not over the line and has no displacement warning.");
            }
        }
        else
        {
            if (hasUnmeasuredWarning ||
                result.Record.OverLine != (gate.MaxPx > gate.LinePx) ||
                hasDisplacementWarning != (gate.MaxPx > tolerance.Px))
            {
                throw Violation("InvalidPayload", "The over-the-line mark and the displacement warning do not follow the gate and the tolerance.");
            }
        }
    }

    // ---- reading helpers --------------------------------------------------------------------------

    /// <summary>The object must have exactly these fields: none missing, none extra, none repeated.</summary>
    private static Dictionary<string, JsonElement> ReadExactObject(JsonElement element, params string[] names)
    {
        if (element.ValueKind != JsonValueKind.Object)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, "An object was expected.");
        }

        var fields = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        foreach (var property in element.EnumerateObject())
        {
            if (!names.Contains(property.Name, StringComparer.Ordinal) || !fields.TryAdd(property.Name, property.Value))
            {
                throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "A field is not part of the agreement or is repeated.");
            }
        }

        if (fields.Count != names.Length)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnexpectedField, "A field of the agreement is missing.");
        }

        return fields;
    }

    private static string ReadString(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.String
            ? element.GetString() ?? string.Empty
            : throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, $"The field '{name}' is not a string.");

    private static int ReadInt(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.Number && element.TryGetInt32(out var value)
            ? value
            : throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an integer.");

    private static double ReadMeasure(JsonElement element, string name)
    {
        if (element.ValueKind != JsonValueKind.Number)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, $"The field '{name}' is not a number.");
        }

        if (!MeasurePattern().IsMatch(element.GetRawText()))
        {
            throw Violation("InvalidPayload", $"The field '{name}' is not a pixel measure of the allowed form.");
        }

        return element.GetDouble();
    }

    private static bool ReadBool(JsonElement element, string name) =>
        element.ValueKind is JsonValueKind.True or JsonValueKind.False
            ? element.GetBoolean()
            : throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, $"The field '{name}' is not a boolean.");

    /// <summary>The index of the word in the closed set; a word that is not in it is a violation. The enums keep the order of the set.</summary>
    private static int ReadChoice(JsonElement element, string name, IReadOnlyList<string> words)
    {
        var text = ReadString(element, name);
        for (var index = 0; index < words.Count; index++)
        {
            if (string.Equals(words[index], text, StringComparison.Ordinal))
            {
                return index;
            }
        }

        throw Violation("InvalidPayload", $"The field '{name}' is not one of the agreed codes.");
    }

    private static List<JsonElement> ReadArray(JsonElement element, string name)
    {
        if (element.ValueKind != JsonValueKind.Array)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidFieldType, $"The field '{name}' is not an array.");
        }

        return [.. element.EnumerateArray()];
    }

    private static List<string> ReadStringArray(JsonElement element, string name) =>
        [.. ReadArray(element, name).Select(item => ReadString(item, name))];

    /// <summary>Rows of <c>{kind, text}</c>: the kind is an open set of letters, the text follows the sentence rules.</summary>
    private static List<WpdV3Row> ReadRows(JsonElement element, string name, bool allowAlias)
    {
        var elements = ReadArray(element, name);
        var rows = new List<WpdV3Row>(elements.Count);
        foreach (var rowElement in elements)
        {
            var row = ReadExactObject(rowElement, "kind", "text");
            var kind = ReadString(row["kind"], "kind");
            if (!IsValidRowKind(kind))
            {
                throw Violation("InvalidPayload", "A row kind is not 1 to 32 letters.");
            }

            rows.Add(new WpdV3Row
            {
                Kind = kind,
                Text = allowAlias ? ReadHoldText(row["text"], "text") : ReadDisplayText(row["text"], "text", allowEmpty: false),
            });
        }

        return rows;
    }

    /// <summary>A text: bounded, no control characters, and no path, no identifier, no time and no run ID.</summary>
    private static string ReadText(JsonElement element, string name, int maximumBytes)
    {
        var text = ReadString(element, name);
        if (Encoding.UTF8.GetByteCount(text) > maximumBytes ||
            text.Any(character => character < 0x20 || character == 0x7F) ||
            TextCarriesForbiddenContent(text))
        {
            throw Violation("InvalidPayload", $"The text '{name}' is too long, has a control character, or carries a path or an identifier.");
        }

        return text;
    }

    /// <summary>A sentence of the display: no camera alias either.</summary>
    private static string ReadDisplayText(JsonElement element, string name, bool allowEmpty)
    {
        var text = ReadText(element, name, WpdCameraAgentProtocolV3.MaximumTextBytes);
        if ((text.Length == 0 && !allowEmpty) || CamAliasPattern().IsMatch(text))
        {
            throw Violation("InvalidPayload", $"The text '{name}' is empty where it may not be, or names a camera alias.");
        }

        return text;
    }

    /// <summary>A sentence of a hold: it may name its camera (the name of the button is the same word). It is never empty.</summary>
    private static string ReadHoldText(JsonElement element, string name)
    {
        var text = ReadText(element, name, WpdCameraAgentProtocolV3.MaximumTextBytes);
        if (text.Length == 0)
        {
            throw Violation("InvalidPayload", $"The text '{name}' is empty where it may not be.");
        }

        return text;
    }

    private static int EncodedLength(int byteCount) => (byteCount + 2) / 3 * 4;

    private static bool IsStandardBase64(string text)
    {
        var padding = 0;
        for (var index = 0; index < text.Length; index++)
        {
            var character = text[index];
            if (character == '=')
            {
                // Padding is the last one or two characters, and only there.
                if (index < text.Length - 2)
                {
                    return false;
                }

                padding++;
            }
            else if (padding > 0 ||
                !(char.IsAsciiLetterOrDigit(character) || character is '+' or '/'))
            {
                return false;
            }
        }

        return true;
    }

    // ---- writing helpers --------------------------------------------------------------------------

    private static void RequirePressId(string pressId)
    {
        if (!IsValidPressId(pressId))
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.InvalidPressId, "A press ID is 32 lower-case hex digits and not all zero.");
        }
    }

    private static string PressName(WpdV3Press press) => press switch
    {
        WpdV3Press.PrepareRecordingDestination => WpdCameraAgentProtocolV3.PressNames.PrepareRecordingDestination,
        WpdV3Press.CameraSettings => WpdCameraAgentProtocolV3.PressNames.CameraSettings,
        WpdV3Press.Recalibration => WpdCameraAgentProtocolV3.PressNames.Recalibration,
        WpdV3Press.MoveAfArea => WpdCameraAgentProtocolV3.PressNames.MoveAfArea,
        WpdV3Press.CaptureOne => WpdCameraAgentProtocolV3.PressNames.CaptureOne,
        WpdV3Press.MoveAfAreaJoined => WpdCameraAgentProtocolV3.PressNames.MoveAfAreaJoined,
        WpdV3Press.AdjustResult => WpdCameraAgentProtocolV3.PressNames.AdjustResult,
        WpdV3Press.DismissResult => WpdCameraAgentProtocolV3.PressNames.DismissResult,
        WpdV3Press.SwapSides => WpdCameraAgentProtocolV3.PressNames.SwapSides,
        WpdV3Press.TurnCamera => WpdCameraAgentProtocolV3.PressNames.TurnCamera,
        WpdV3Press.TurnBoth => WpdCameraAgentProtocolV3.PressNames.TurnBoth,
        _ when Enum.IsDefined(press) => WpdCameraAgentProtocolV3.PressNames.Required[(int)press],
        _ => throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownPress, "The press is not in the stage 3 table."),
    };

    private static string DirectionName(WpdV3StepDirection direction) =>
        Enum.IsDefined(direction)
            ? WpdCameraAgentProtocolV3.DirectionNames[(int)direction]
            : throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownDirection, "The direction is not in the direction table.");

    private static string SizeName(WpdV3StepSize size) =>
        Enum.IsDefined(size)
            ? WpdCameraAgentProtocolV3.StepSizeNames[(int)size]
            : throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.UnknownStepSize, "The step size is not in the size table.");

    private static string Serialize(string requestId, string operation, Action<Utf8JsonWriter> writePayload)
    {
        DualBindingCameraAgentProtocolCodec.ValidateRequestId(requestId);

        using var buffer = new MemoryStream();
        using (var writer = new Utf8JsonWriter(buffer))
        {
            writer.WriteStartObject();
            writer.WriteString("schemaVersion", WpdCameraAgentProtocolV3.SchemaVersion);
            writer.WriteBoolean("simulation", false);
            writer.WriteString("marker", WpdCameraAgentProtocolV3.Marker);
            writer.WriteString("requestId", requestId);
            writer.WriteString("operation", operation);
            writer.WritePropertyName("payload");
            writer.WriteStartObject();
            writePayload(writer);
            writer.WriteEndObject();
            writer.WriteEndObject();
        }

        var json = Encoding.UTF8.GetString(buffer.ToArray());
        if (Encoding.UTF8.GetByteCount(json) > WpdCameraAgentProtocolV3.MaximumRequestBytes)
        {
            throw Violation(WpdCameraAgentProtocolV3.RefusalCodes.RequestTooLarge, "The request is larger than the limit.");
        }

        return json;
    }

    private static HardwareProtocolViolationException Violation(
        string errorCode,
        string message,
        Exception? innerException = null) =>
        DualBindingCameraAgentProtocolCodec.Violation(errorCode, message, innerException);
}
