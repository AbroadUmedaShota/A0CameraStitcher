namespace A0CameraStitcher.M3.Foundation.Hardware;

/// <summary>
/// The names, tables and limits of <c>a0.camera-agent.wpd-dual.v4</c> (Issues #351 and #434, stage 4): the pipe
/// agreement between the operator app and the WPD dual Live View Camera Agent, with the one-button calibration of the
/// mat route added to the stage 3 agreement (pair capture, holds, capture settings approval, photo tilt marks). The
/// wire format and the checks are described in <c>docs/HARDWARE_CAMERA_AGENT_WPD_DUAL_V4.md</c>; the samples under
/// <c>tests/fixtures/wpd-camera-agent-v4</c> are read by this codec's tests and by the C++ codec's tests.
/// </summary>
/// <remarks>
/// <para>
/// This agreement is not used by the app yet. It does not replace the codecs of the earlier versions, which are not
/// changed: the four refuse each other's bytes at the protocol identity check, except for the one answer that
/// <see cref="WpdV4AnswerVerdict.VersionMismatch"/> names.
/// </para>
/// <para>
/// A response with a field this document does not list, a missing field, a repeated field, a result code that does
/// not belong to the operation, a refusal sentence other than the fixed one of its code, or a text that carries a
/// path or an identifier is a protocol violation, not something to skip. The types carry what the Agent said and
/// nothing else: they hold no comparison of numbers and no judgment, and no sentence of their own. The checks that tie
/// one field to another are made in the codec, when the answer is read, and a state that fails one of them is never
/// handed on.
/// </para>
/// </remarks>
public static class WpdCameraAgentProtocolV4
{
    public const string SchemaVersion = "a0.camera-agent.wpd-dual.v4";

    public const string Marker = "WpdDual";

    /// <summary>The only value of <c>stage</c> this schema version reports.</summary>
    public const int Stage = 4;

    /// <summary>The schema of the previous version. Only the one answer that names it is read as a version mismatch.</summary>
    public const string PreviousSchemaVersion = "a0.camera-agent.wpd-dual.v3";

    /// <summary>The fixed sentence of the previous version's refusal of a request of another version.</summary>
    public const string PreviousProtocolRequiredDetail = "the request is not the WPD dual v3 protocol for this host";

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

    /// <summary>Every list of rows of a state has at most this many rows.</summary>
    public const int MaximumRows = 16;

    /// <summary>The number of presses of <c>hello</c> and of <c>state</c>.</summary>
    public const int MaximumPresses = 12;

    /// <summary>The number of codes of <c>pressRefusals</c>.</summary>
    public const int MaximumPressRefusals = 26;

    /// <summary>The most choices a calibration offers at one time.</summary>
    public const int MaximumCalibrationChoices = 4;

    /// <summary>The most images of the outcome of a calibration (the sample and its seam crops).</summary>
    public const int MaximumOutcomeImages = 2;

    /// <summary>The largest sequence of the condition revision that is in force.</summary>
    public const int MaximumInForceSequence = 999_999;

    /// <summary>Two holds per camera and one for the group of all cameras.</summary>
    public const int MaximumHolds = 2 * MaximumCameraCount + 1;

    /// <summary>One original per camera and the composite.</summary>
    public const int MaximumImages = MaximumCameraCount + 1;

    /// <summary>The largest value of a counter on the wire (serials, frame numbers).</summary>
    public const int MaximumCounter = int.MaxValue;

    /// <summary>The <c>requestId</c> an answer carries when the Agent could not read the request's own.</summary>
    public const string RejectedRequestId = "rejected";

    public static class Operations
    {
        public const string Hello = "hello";
        public const string State = "state";
        public const string Press = "press";
        public const string Frame = "frame";
        public const string CompositeFrame = "compositeFrame";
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
        public const string RecalibrationOpen = "RecalibrationOpen";
        public const string RecalibrationShoot = "RecalibrationShoot";
        public const string RecalibrationAbort = "RecalibrationAbort";
        public const string RecalibrationDecide = "RecalibrationDecide";
        public const string RecalibrationLeave = "RecalibrationLeave";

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
            RecalibrationOpen,
            RecalibrationShoot,
            RecalibrationAbort,
            RecalibrationDecide,
            RecalibrationLeave,
        ]);
    }

    /// <summary>The <c>shot</c> of a <c>RecalibrationShoot</c>, in the order of <see cref="WpdV4Shot"/>. Case matters.</summary>
    public static IReadOnlyList<string> ShotNames { get; } = Array.AsReadOnly(["mat", "drawing"]);

    /// <summary>The <c>decision</c> of a <c>RecalibrationDecide</c>, in the order of <see cref="WpdV4Decision"/>. Case matters.</summary>
    public static IReadOnlyList<string> DecisionNames { get; } =
        Array.AsReadOnly(["use", "useUnchecked", "retake", "quit"]);

    /// <summary>The direction table of <c>hello</c>, in its fixed order. Case matters.</summary>
    public static IReadOnlyList<string> DirectionNames { get; } =
        Array.AsReadOnly(["left", "right", "up", "down", "rotateCcw", "rotateCw"]);

    /// <summary>The size table of <c>hello</c>, in its fixed order. Case matters.</summary>
    public static IReadOnlyList<string> StepSizeNames { get; } = Array.AsReadOnly(["fine", "coarse"]);

    public static class ResultCodes
    {
        public const string Hello = "AgentHello";
        public const string State = "AgentState";
        public const string PressAccepted = "PressAccepted";
        public const string LiveFrame = "LiveFrame";
        public const string CompositeFrame = "CompositeFrame";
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
            [RefusalCodes.ProtocolRequired] = "the request is not the WPD dual v4 protocol for this host",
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
    /// The codes a <c>PressNotAllowed</c> answer may carry, in the order of <c>hello</c>'s <c>pressRefusals</c>:
    /// the 15 codes of the previous version, then the 11 that the calibration presses add.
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
        "calibrating",
        "busy",
        "flowChanged",
        "shotNotOffered",
        "outcomeChanged",
        "decisionNotOffered",
        "notComputing",
        "noCondition",
        "conditionChanged",
        "registrationChanged",
        "lifetimeShort",
    ]);

    /// <summary>
    /// The codes each press may be refused with, in the order the Agent decides them. A code that is not in its
    /// press's row is a violation. The reader does not check the order: only that the code is in the row.
    /// </summary>
    public static IReadOnlyDictionary<string, IReadOnlyList<string>> PressCodes { get; } =
        new Dictionary<string, IReadOnlyList<string>>(StringComparer.Ordinal)
        {
            [PressNames.StartLive] = Array.AsReadOnly(["captureRunning", "calibrating", "liveRunning"]),
            [PressNames.StopLive] = Array.AsReadOnly(["liveNotRunning"]),
            [PressNames.StepPosition] = Array.AsReadOnly(["captureRunning", "calibrating", "liveNotRunning"]),
            [PressNames.CapturePair] = Array.AsReadOnly(
            [
                "captureRunning",
                "calibrating",
                "holdRecordUnreadable",
                "cameraHold",
                "liveNotRunning",
                "compositeNotReady",
                "settingsWriteHold",
                "seenSerialChanged",
            ]),
            [PressNames.ReturnToAutomatic] = Array.AsReadOnly(
                ["captureRunning", "calibrating", "liveNotRunning", "noManualPosition"]),
            [PressNames.ReleaseCameraHold] = Array.AsReadOnly(
            [
                "captureRunning",
                "calibrating",
                "liveRunning",
                "holdRecordUnreadable",
                "holdNotFound",
                "holdChanged",
                "holdMoveFailed",
            ]),
            [PressNames.ApproveCaptureSettings] = Array.AsReadOnly(
            [
                "captureRunning",
                "calibrating",
                "settingsSerialChanged",
                "noSettingsToApprove",
                "settingsMismatch",
            ]),
            [PressNames.RecalibrationOpen] = Array.AsReadOnly(
                ["captureRunning", "busy", "liveNotRunning", "compositeNotReady", "lifetimeShort"]),
            [PressNames.RecalibrationShoot] = Array.AsReadOnly(
            [
                "captureRunning",
                "flowChanged",
                "shotNotOffered",
                "holdRecordUnreadable",
                "cameraHold",
                "liveNotRunning",
                "noCondition",
                "compositeNotReady",
                "settingsWriteHold",
                "lifetimeShort",
                "conditionChanged",
                "registrationChanged",
            ]),
            [PressNames.RecalibrationAbort] = Array.AsReadOnly(["captureRunning", "flowChanged", "notComputing"]),
            [PressNames.RecalibrationDecide] = Array.AsReadOnly(
                ["captureRunning", "flowChanged", "outcomeChanged", "decisionNotOffered"]),
            [PressNames.RecalibrationLeave] = Array.AsReadOnly(["captureRunning", "flowChanged"]),
        };

    // ---- wire names of the closed sets. The order is the order of the matching enum. ----

    public static IReadOnlyList<string> CompositeStatuses { get; } = Array.AsReadOnly(["unavailable", "drawn", "notBuilt"]);

    public static IReadOnlyList<string> PlacementSources { get; } =
        Array.AsReadOnly(["none", "fixed-condition", "manual", "after-capture"]);

    public static IReadOnlyList<string> LevelMarks { get; } = Array.AsReadOnly(["none", "collecting", "bodyUnverified"]);

    public static IReadOnlyList<string> PhotoTiltStates { get; } =
        Array.AsReadOnly(["parallel", "tilted", "beyond", "none", "refused"]);

    /// <summary>
    /// The figure of a photo tilt mark. The arrow names go round clockwise from up. A state of <c>parallel</c> has
    /// the figure <c>dot</c>, <c>tilted</c> and <c>beyond</c> have one of the eight arrows, <c>none</c> and
    /// <c>refused</c> have <c>none</c>.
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

    public static IReadOnlyList<string> CapturePurposes { get; } =
        Array.AsReadOnly(["none", "pair", "calibrationMat", "calibrationDrawing", "calibrationDecided"]);

    public static IReadOnlyList<string> CalibrationPhases { get; } = Array.AsReadOnly(
    [
        "idle",
        "guide",
        "capturingMat",
        "awaitingDrawing",
        "capturingDrawing",
        "computing",
        "result",
        "committing",
        "composing",
    ]);

    /// <summary>The <c>action</c> of a calibration choice, in the order of <see cref="WpdV4CalibrationAction"/>.</summary>
    public static IReadOnlyList<string> CalibrationActions { get; } = Array.AsReadOnly(
        ["open", "shootMat", "shootDrawing", "abort", "use", "useUnchecked", "retake", "quit", "leave"]);

    public static IReadOnlyList<string> OutcomeVerdicts { get; } =
        Array.AsReadOnly(["usable", "usableUnverified", "unusable"]);

    public static IReadOnlyList<string> UnverifiedKinds { get; } = Array.AsReadOnly(["none", "unchecked", "lineNotMet"]);

    public static IReadOnlyList<string> OutcomeImageParts { get; } = Array.AsReadOnly(["sample", "seamCrops"]);

    public static IReadOnlyList<string> InForceMarks { get; } =
        Array.AsReadOnly(["checked", "unchecked", "lineNotMet", "unknown", "notCalibrated"]);

    /// <summary>
    /// The kinds of a calibration row that the document names. The kind of a row is an open set: a kind that is not in
    /// this list is read and shown as a row of any kind.
    /// </summary>
    public static IReadOnlyList<string> CalibrationRowKinds { get; } = Array.AsReadOnly(
        ["head", "text", "warning", "refusal", "number", "progress", "handReset", "notice", "mark"]);
}

/// <summary>The presses of stage 4, in the order of <c>hello</c>'s press table.</summary>
public enum WpdV4Press
{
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
}

/// <summary>The direction table of <c>hello</c>, in its order.</summary>
public enum WpdV4StepDirection
{
    Left,
    Right,
    Up,
    Down,
    RotateCcw,
    RotateCw,
}

/// <summary>The size table of <c>hello</c>, in its order. The client never sends an amount.</summary>
public enum WpdV4StepSize
{
    Fine,
    Coarse,
}

public enum WpdV4CompositeStatus
{
    /// <summary>No composite picture can be shown.</summary>
    Unavailable,

    /// <summary>The picture of the current placement exists (it may still be waiting to be redrawn).</summary>
    Drawn,

    /// <summary>The current placement could not be drawn; the picture before it is still the newest.</summary>
    NotBuilt,
}

public enum WpdV4PlacementSource
{
    None,
    FixedCondition,
    Manual,
    AfterCapture,
}

public enum WpdV4LevelMark
{
    None,
    Collecting,
    BodyUnverified,
}

public enum WpdV4PhotoTiltState
{
    Parallel,
    Tilted,
    Beyond,
    None,
    Refused,
}

public enum WpdV4PhotoTiltFigure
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

public enum WpdV4CaptureStatus
{
    None,
    StoppingLive,
    Capturing,
    Composing,
    Ended,
}

public enum WpdV4ResultKind
{
    Composite,
    OriginalsOnly,
    None,
}

/// <summary>How the camera side of a capture ended. It is not the result of the composite and has no word for success of the whole.</summary>
public enum WpdV4CameraSide
{
    NotSent,
    Complete,
    Deadline,
    Failed,
    Uncertain,
}

public enum WpdV4Choice
{
    Retake,
    Output,
    Calibrate,
}

public enum WpdV4ImageRole
{
    Composite,
    Original,
}

public enum WpdV4HoldKind
{
    PowerCycle,
    CardCheck,
    RecordsMissing,
    RegistrationChanged,
    UnknownRecord,
}

public enum WpdV4HoldCause
{
    InFlight,
    ImportIncomplete,
    ShutterUncertain,
    ObjectAfterFailure,
    ObjectAtPreflight,
    CardImage,
    RecordUnreadable,
}

public enum WpdV4SettingsStatus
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
public sealed record WpdV4Refusal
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
public sealed record WpdV4Reply<T> where T : class
{
    private WpdV4Reply(T? value, WpdV4Refusal? refusal)
    {
        Value = value;
        Refusal = refusal;
    }

    public T? Value { get; }

    public WpdV4Refusal? Refusal { get; }

    public bool Succeeded => Value is not null;

    public static WpdV4Reply<T> Accepted(T value) => new(value, null);

    public static WpdV4Reply<T> Refused(WpdV4Refusal refusal) => new(null, refusal);
}

/// <summary>
/// How the answer to a first <c>hello</c> was read. <see cref="Reply"/> is set exactly when the verdict is Valid;
/// <see cref="ErrorCode"/> is the code of the violation when it is not.
/// </summary>
public sealed record WpdV4HelloReading
{
    public required WpdV4AnswerVerdict Verdict { get; init; }

    public WpdV4Reply<WpdV4HelloResult>? Reply { get; init; }

    public string? ErrorCode { get; init; }
}

/// <summary>
/// A camera that may be moved: its alias (what is sent) and the position word the screen shows. It is carried by
/// <c>state</c>, not by <c>hello</c>, because the word follows the condition.
/// </summary>
public sealed record WpdV4StepCamera
{
    public required string Alias { get; init; }

    /// <summary>The Agent's own words ("the video on the right"). Never names an alias. Shown as it is.</summary>
    public required string Text { get; init; }
}

public sealed record WpdV4StepSizeText
{
    public required WpdV4StepSize Size { get; init; }

    /// <summary>The amount of the step as a sentence. The client never sends an amount.</summary>
    public required string Text { get; init; }
}

/// <summary>One row of the table that gives the sentence of each refusal code.</summary>
public sealed record WpdV4PressRefusalText
{
    public required string Code { get; init; }

    /// <summary>Written by the Agent, shown as it is, never changed or made from the code by the client.</summary>
    public required string Text { get; init; }
}

public sealed record WpdV4HelloResult
{
    public required int Stage { get; init; }

    /// <summary>Registered camera aliases, 1 to 8, no duplicates. The first is the reference camera.</summary>
    public required IReadOnlyList<string> Cameras { get; init; }

    public required IReadOnlyList<string> Presses { get; init; }

    /// <summary>The aliases of the cameras that may be moved: <see cref="Cameras"/> without its first alias, in the same order.</summary>
    public required IReadOnlyList<string> MovableCameras { get; init; }

    public required IReadOnlyList<WpdV4StepSizeText> Sizes { get; init; }

    /// <summary>One sentence for each code of <see cref="WpdCameraAgentProtocolV4.PressNotAllowedCodes"/>, in the same order.</summary>
    public required IReadOnlyList<WpdV4PressRefusalText> PressRefusals { get; init; }
}

public sealed record WpdV4PressStatus
{
    public required WpdV4Press Press { get; init; }
    public required bool Allowed { get; init; }

    /// <summary>Non-empty exactly when <see cref="Allowed"/> is false.</summary>
    public required string Reason { get; init; }
}

public sealed record WpdV4Row
{
    /// <summary>1 to 32 ASCII letters. An open set: a kind this client does not know is shown as it is.</summary>
    public required string Kind { get; init; }

    public required string Text { get; init; }
}

public sealed record WpdV4Composite
{
    public required WpdV4CompositeStatus Status { get; init; }

    /// <summary>Always true. There is no way to take the "unconfirmed" mark off.</summary>
    public required bool Unconfirmed { get; init; }

    /// <summary>0 exactly when <see cref="Status"/> is Unavailable.</summary>
    public required int FrameNumber { get; init; }

    /// <summary>1 to 16 rows; the first is the "unconfirmed" row; no kind twice. Shown in this order, as they are.</summary>
    public required IReadOnlyList<WpdV4Row> Rows { get; init; }
}

public sealed record WpdV4Placement
{
    public required WpdV4PlacementSource Source { get; init; }

    /// <summary>0 while the source is None.</summary>
    public required int Serial { get; init; }
}

public sealed record WpdV4PhotoTilt
{
    public required WpdV4PhotoTiltState State { get; init; }
    public required WpdV4PhotoTiltFigure Figure { get; init; }

    /// <summary>Set after a photo was taken, when the body said it is near level. Not set by the passing of time.</summary>
    public required bool Old { get; init; }

    /// <summary>0 to 2 sentences. Empty exactly when <see cref="State"/> is None. Shown as they are.</summary>
    public required IReadOnlyList<string> Text { get; init; }
}

public sealed record WpdV4LevelEntry
{
    public required string Alias { get; init; }

    /// <summary>
    /// The Agent's own words for where the camera is ("the camera on the left"), made from the condition's camera
    /// order. Never empty, never names an alias, and not part of <see cref="Text"/>. Shown as the heading of the row.
    /// </summary>
    public required string Position { get; init; }

    public required WpdV4LevelMark Mark { get; init; }
    public required string Text { get; init; }
    public required WpdV4PhotoTilt PhotoTilt { get; init; }
}

/// <summary>The Agent's answer to whether a pair capture is allowed now. The same as the <c>CapturePair</c> row of the presses.</summary>
public sealed record WpdV4CaptureAllowed
{
    public required bool Allowed { get; init; }

    /// <summary>Empty exactly when <see cref="Allowed"/> is true; otherwise a code of the <c>CapturePair</c> row of the code table.</summary>
    public required string Code { get; init; }

    public required string Reason { get; init; }
}

public sealed record WpdV4Warning
{
    public required string Code { get; init; }
    public required string Text { get; init; }
}

public sealed record WpdV4Gate
{
    /// <summary>Null when the gate could not measure a largest value. A decimal, as it was written.</summary>
    public required decimal? MaxPx { get; init; }

    public required decimal LinePx { get; init; }
}

public sealed record WpdV4Tolerance
{
    public required decimal Px { get; init; }

    /// <summary>1 to 32 letters and hyphens. Shown to the person as the source of the tolerance; this client does not map it.</summary>
    public required string Source { get; init; }
}

/// <summary>The source of the confirmation record. The names of its fields are not final in the document.</summary>
public sealed record WpdV4Record
{
    public required string Decision { get; init; }

    /// <summary>Null unless the result is a composite.</summary>
    public required WpdV4Gate? Gate { get; init; }

    /// <summary>Null unless the result is a composite.</summary>
    public required WpdV4Tolerance? Tolerance { get; init; }

    /// <summary>A code or empty.</summary>
    public required string LastResort { get; init; }

    public required string PhotoCorrection { get; init; }
    public required bool PastDeadline { get; init; }
    public required bool OverLine { get; init; }
}

public sealed record WpdV4Image
{
    public required WpdV4ImageRole Role { get; init; }

    /// <summary>Null for the composite, the camera for an original.</summary>
    public required string? CameraAlias { get; init; }

    /// <summary>64 hex digits. Never written to a log or shown in a technical information window.</summary>
    public required string Sha256 { get; init; }

    public required int Bytes { get; init; }
}

public sealed record WpdV4CaptureResult
{
    /// <summary><c>run-&lt;digits&gt;-&lt;digits&gt;</c>. Never written to a log or shown in a technical information window.</summary>
    public required string RunId { get; init; }

    public required WpdV4ResultKind Kind { get; init; }
    public required WpdV4CameraSide CameraSide { get; init; }
    public required IReadOnlyList<WpdV4Row> Rows { get; init; }
    public required IReadOnlyList<WpdV4Choice> Choices { get; init; }
    public required IReadOnlyList<WpdV4Warning> Warnings { get; init; }
    public required WpdV4Record Record { get; init; }
    public required IReadOnlyList<WpdV4Image> Images { get; init; }

    /// <summary>The seam column of a composite; null for any other result.</summary>
    public required int? SeamColumn { get; init; }
}

public sealed record WpdV4Capture
{
    public required WpdV4CaptureStatus Status { get; init; }

    /// <summary>What the capture is for. None exactly when <see cref="Status"/> is None.</summary>
    public required WpdV4CapturePurpose Purpose { get; init; }
    public required IReadOnlyList<WpdV4Row> Rows { get; init; }
    public required WpdV4CaptureAllowed Allowed { get; init; }

    /// <summary>Not null exactly when <see cref="Status"/> is Ended.</summary>
    public required WpdV4CaptureResult? Result { get; init; }
}

public sealed record WpdV4Confirm
{
    public required string Text { get; init; }
    public required string Accept { get; init; }
    public required string Cancel { get; init; }
}

/// <summary>A record that stops the capture. The Agent holds it; the app shows it and never sets or clears one itself.</summary>
public sealed record WpdV4Hold
{
    /// <summary>The camera the hold belongs to; null for a hold of the group of all cameras.</summary>
    public required string? Alias { get; init; }

    public required WpdV4HoldKind Kind { get; init; }

    /// <summary>Null exactly when <see cref="Alias"/> is null.</summary>
    public required WpdV4HoldCause? Cause { get; init; }

    /// <summary>1 to 2,147,483,647. A token without meaning; it is what a release names.</summary>
    public required int HoldSerial { get; init; }

    /// <summary>The rows of the setup screen.</summary>
    public required IReadOnlyList<WpdV4Row> Rows { get; init; }

    /// <summary>The rows of the result screen.</summary>
    public required IReadOnlyList<WpdV4Row> ResultRows { get; init; }

    public required string Action { get; init; }
    public required WpdV4Confirm Confirm { get; init; }
}

public sealed record WpdV4Settings
{
    public required WpdV4SettingsStatus Status { get; init; }

    /// <summary>0 exactly when <see cref="Status"/> is Unread; otherwise 1 to 2,147,483,647.</summary>
    public required int SettingsSerial { get; init; }

    public required IReadOnlyList<WpdV4Row> Rows { get; init; }
    public required string Action { get; init; }
    public required WpdV4Confirm Confirm { get; init; }
}

public sealed record WpdV4StateResult
{
    public required IReadOnlyList<WpdCameraStatus> Cameras { get; init; }
    public required IReadOnlyList<WpdV4PressStatus> Presses { get; init; }
    public required WpdV4Composite Composite { get; init; }
    public required WpdV4Placement Placement { get; init; }
    public required IReadOnlyList<WpdV4LevelEntry> Level { get; init; }

    /// <summary>
    /// The movable cameras with the words for them: the cameras of the accepted <c>hello</c> without the first, in
    /// the same order.
    /// </summary>
    public required IReadOnlyList<WpdV4StepCamera> StepCameras { get; init; }

    public required WpdV4Capture Capture { get; init; }
    public required IReadOnlyList<WpdV4Hold> Holds { get; init; }

    /// <summary>False when the place of the holds could not be read; then <see cref="Holds"/> is empty.</summary>
    public required bool HoldsReadable { get; init; }

    public required WpdV4Settings Settings { get; init; }

    /// <summary>The state of the one-button calibration flow and the mark of the calibration in force.</summary>
    public required WpdV4Calibration Calibration { get; init; }
}

/// <summary>
/// The Agent took the press and entered its procedure (or, as the expected value of a read, the press that was
/// sent). This does not say that anything changed; the next <c>state</c> does.
/// </summary>
public sealed record WpdV4PressResult
{
    public required WpdV4Press Press { get; init; }
    public required string PressId { get; init; }

    /// <summary>StepPosition only.</summary>
    public string? CameraAlias { get; init; }

    /// <summary>StepPosition only.</summary>
    public WpdV4StepDirection? Direction { get; init; }

    /// <summary>StepPosition only.</summary>
    public WpdV4StepSize? Size { get; init; }

    /// <summary>StepPosition, CapturePair and ReturnToAutomatic: the placement serial of the picture that was on the screen.</summary>
    public int? SeenSerial { get; init; }

    /// <summary>ReleaseCameraHold only: the <c>holdSerial</c> of the hold that was on the screen.</summary>
    public int? SeenHoldSerial { get; init; }

    /// <summary>ApproveCaptureSettings only: the <c>settingsSerial</c> of the settings that were on the screen.</summary>
    public int? SeenSettingsSerial { get; init; }

    /// <summary>RecalibrationShoot only: which of the two shots of the flow was pressed.</summary>
    public WpdV4Shot? Shot { get; init; }

    /// <summary>RecalibrationDecide only: the decision of the person.</summary>
    public WpdV4Decision? Decision { get; init; }

    /// <summary>The four calibration presses that follow a flow: the <c>flowSerial</c> of the flow that was on the screen.</summary>
    public int? SeenFlowSerial { get; init; }

    /// <summary>RecalibrationDecide only: the <c>outcomeId</c> of the outcome that was on the screen.</summary>
    public int? SeenOutcomeId { get; init; }
}

public sealed record WpdV4CompositeFrameResult
{
    public required int FrameNumber { get; init; }

    /// <summary>The serial of the placement this picture was drawn from. Smaller than the state's serial while the picture is old.</summary>
    public required int PlacementSerial { get; init; }

    public required int Width { get; init; }
    public required int Height { get; init; }

    /// <summary>Held only long enough to display. Never written anywhere. Starts with FF D8 and ends with FF D9.</summary>
    public required byte[] Jpeg { get; init; }
}
