namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the one-button calibration of a0.camera-agent.wpd-dual.v4: what a view model holds of the flow (its
// phase, the choices that can be pressed, the outcome, and the mark of the calibration in force). They carry what the
// Agent said, in the order and with the sentences of the Agent, and nothing else: no comparison of numbers, no
// judgment of whether a calibration is usable, and no sentence of their own. The checks that tie the fields together
// are made by WpdCameraAgentProtocolV4Codec when the answer is read.

/// <summary>What a capture shown in <c>state</c> is for. The names follow the order of the wire table.</summary>
public enum WpdV4CapturePurpose
{
    /// <summary>No capture. Exactly when the capture status is None.</summary>
    None,

    /// <summary>A pair capture that a person started with the capture press.</summary>
    Pair,

    /// <summary>The first shot of a calibration: the mat alone.</summary>
    CalibrationMat,

    /// <summary>The second shot of a calibration: the drawing on the mat.</summary>
    CalibrationDrawing,

    /// <summary>The drawing shot composed with the condition in force after a person decided.</summary>
    CalibrationDecided,
}

/// <summary>The phase of the calibration flow. The names follow the order of the wire table.</summary>
public enum WpdV4CalibrationPhase
{
    Idle,
    Guide,
    CapturingMat,
    AwaitingDrawing,
    CapturingDrawing,
    Computing,
    Result,
    Committing,
    Composing,
}

/// <summary>The action of a calibration choice. The names follow the order of the wire table.</summary>
public enum WpdV4CalibrationAction
{
    Open,
    ShootMat,
    ShootDrawing,
    Abort,
    Use,
    UseUnchecked,
    Retake,
    Quit,
    Leave,
}

/// <summary>The shot of a <c>RecalibrationShoot</c>. The names follow the order of the wire table.</summary>
public enum WpdV4Shot
{
    /// <summary>The mat alone (1 of 2).</summary>
    Mat,

    /// <summary>The drawing placed on the mat (2 of 2).</summary>
    Drawing,
}

/// <summary>The decision of a <c>RecalibrationDecide</c>. The names follow the order of the wire table.</summary>
public enum WpdV4Decision
{
    /// <summary>Use this calibration.</summary>
    Use,

    /// <summary>Use this calibration although it could not be verified.</summary>
    UseUnchecked,

    /// <summary>Take the shots again.</summary>
    Retake,

    /// <summary>Leave without a change; the calibration before stays.</summary>
    Quit,
}

public enum WpdV4OutcomeVerdict
{
    Usable,
    UsableUnverified,
    Unusable,
}

public enum WpdV4UnverifiedKind
{
    None,
    Unchecked,
    LineNotMet,
}

public enum WpdV4OutcomePart
{
    /// <summary>The sample composite.</summary>
    Sample,

    /// <summary>The crops around the seam.</summary>
    SeamCrops,
}

/// <summary>
/// The mark of the calibration in force. It is for the record and for tests: the screen shows
/// <see cref="WpdV4InForce.Chip"/> when that is not empty and decides nothing from the mark.
/// </summary>
public enum WpdV4InForceMark
{
    Checked,
    Unchecked,
    LineNotMet,
    Unknown,
    NotCalibrated,
}

/// <summary>The verdict of the reader of an answer to a first <c>hello</c>.</summary>
public enum WpdV4AnswerVerdict
{
    /// <summary>The answer passed every check of the document.</summary>
    Valid,

    /// <summary>The answer broke a check. The Agent is not trusted from then on.</summary>
    Invalid,

    /// <summary>The Agent is not an Agent of this version. It is not called untrusted, and nothing more is sent to it.</summary>
    VersionMismatch,
}

/// <summary>One choice of the calibration that a person can press (or, when not enabled, the reason it cannot be).</summary>
public sealed record WpdV4CalibrationChoice
{
    public required WpdV4CalibrationAction Action { get; init; }

    /// <summary>The words of the Agent for the button. Shown as they are.</summary>
    public required string Label { get; init; }

    /// <summary>False only for open, shootMat, shootDrawing and abort.</summary>
    public required bool Enabled { get; init; }

    /// <summary>Non-empty exactly when <see cref="Enabled"/> is false. The words of the Agent, shown as they are.</summary>
    public required string Reason { get; init; }

    /// <summary>True only for the choice that leaves the calibration as it was. The screen puts the first focus on it.</summary>
    public required bool Safe { get; init; }
}

/// <summary>The columns of the sample in which the seam lies. The screen draws a line there and compares nothing.</summary>
public sealed record WpdV4SeamColumns
{
    public required int NewPx { get; init; }

    /// <summary>The column of the calibration before; null when there is none.</summary>
    public required int? PreviousPx { get; init; }
}

public sealed record WpdV4OutcomeImage
{
    public required WpdV4OutcomePart Part { get; init; }

    /// <summary>64 hex digits. Opened only after the file's digest and size were checked. Never written to a log.</summary>
    public required string Sha256 { get; init; }

    public required int Bytes { get; init; }
}

/// <summary>What the computation of a calibration came to, while a person looks at it and decides.</summary>
public sealed record WpdV4CalibrationOutcome
{
    /// <summary>1 to 2,147,483,647. A token without meaning; it is what a decision names.</summary>
    public required int OutcomeId { get; init; }

    public required WpdV4OutcomeVerdict Verdict { get; init; }

    /// <summary>Not None exactly when <see cref="Verdict"/> is UsableUnverified.</summary>
    public required WpdV4UnverifiedKind UnverifiedKind { get; init; }

    /// <summary><c>run-&lt;digits&gt;-&lt;digits&gt;</c>. Never written to a log or shown in a technical information window.</summary>
    public required string RunId { get; init; }

    /// <summary>0 to 2 images, no part twice.</summary>
    public required IReadOnlyList<WpdV4OutcomeImage> Images { get; init; }

    /// <summary>Not null exactly when <see cref="Images"/> holds the sample.</summary>
    public required WpdV4SeamColumns? SeamColumns { get; init; }
}

/// <summary>The calibration that is in force, as the Agent says it. The screen shows <see cref="Chip"/> and its rows.</summary>
public sealed record WpdV4InForce
{
    /// <summary>The revision number of the condition in force (1 to 999,999); null when no revision is in force.</summary>
    public required int? Sequence { get; init; }

    public required WpdV4InForceMark Mark { get; init; }

    /// <summary>Empty unless the mark is Unchecked, LineNotMet or Unknown. The title-bar mark, shown as it is.</summary>
    public required string Chip { get; init; }

    /// <summary>One row exactly when <see cref="Chip"/> is not empty, otherwise none.</summary>
    public required IReadOnlyList<WpdV4Row> Rows { get; init; }
}

/// <summary>A recommendation to calibrate. Only the idle phase can carry one.</summary>
public sealed record WpdV4CalibrationSuggest
{
    /// <summary>1 to 16 rows.</summary>
    public required IReadOnlyList<WpdV4Row> Rows { get; init; }
}

/// <summary>The state of the one-button calibration flow, as the Agent reported it.</summary>
public sealed record WpdV4Calibration
{
    public required WpdV4CalibrationPhase Phase { get; init; }

    /// <summary>1 to 2,147,483,647. A token without meaning; it is what a press of the flow names.</summary>
    public required int FlowSerial { get; init; }

    /// <summary>The explanation of the setup and calibration page. 1 to 16 rows, in every phase.</summary>
    public required IReadOnlyList<WpdV4Row> EntryRows { get; init; }

    /// <summary>The rows of the action zone. 0 to 16 rows in idle, 1 to 16 in every other phase.</summary>
    public required IReadOnlyList<WpdV4Row> Rows { get; init; }

    /// <summary>True when the screen shows a progress band without a ratio.</summary>
    public required bool Busy { get; init; }

    /// <summary>0 to 4 choices, in the order of the phase's table.</summary>
    public required IReadOnlyList<WpdV4CalibrationChoice> Choices { get; init; }

    /// <summary>Not null exactly in Result and Committing.</summary>
    public required WpdV4CalibrationOutcome? Outcome { get; init; }

    public required WpdV4InForce InForce { get; init; }

    /// <summary>Not null only in Idle.</summary>
    public required WpdV4CalibrationSuggest? Suggest { get; init; }
}
