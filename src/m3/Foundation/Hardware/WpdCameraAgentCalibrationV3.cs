namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the one-button recalibration of a0.camera-agent.wpd-dual.v3 (#351, #439): what a view model holds of the flow (its
// phase, the choices that can be pressed, the outcome, and the mark of the calibration in force) and the press that answers a choice.
// They carry what the Agent said, in the order and with the sentences of the Agent, and nothing else: no comparison of numbers, no
// judgment of whether a calibration is usable, and no sentence of their own. The checks that the answer decides alone are made by
// WpdCameraAgentProtocolV3Codec when the answer is read (the file WpdCameraAgentProtocolV3Calibration.cs). The checks that tie the
// answer to a state (the capture, the cameras, the press table) are not made by the client: `calibration` and `state` are two reads,
// and the state may change between them.

/// <summary>The phase of the calibration flow. The names follow the order of the wire table.</summary>
public enum WpdV3CalibrationPhase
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

/// <summary>
/// The action of a calibration choice, and of the <c>Recalibration</c> press that answers it. The names follow the order of the
/// wire table; a choice's action is the action of the press, as it is.
/// </summary>
public enum WpdV3RecalibrationAction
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

public enum WpdV3OutcomeVerdict
{
    Usable,
    UsableUnverified,
    Unusable,
}

public enum WpdV3UnverifiedKind
{
    None,
    Unchecked,
    LineNotMet,
}

public enum WpdV3OutcomePart
{
    /// <summary>The sample composite.</summary>
    Sample,

    /// <summary>The crops around the seam.</summary>
    SeamCrops,
}

/// <summary>
/// The mark of the calibration in force. It is for the record and for tests: the screen shows
/// <see cref="WpdV3InForce.Chip"/> when that is not empty and decides nothing from the mark.
/// </summary>
public enum WpdV3InForceMark
{
    Checked,
    Unchecked,
    LineNotMet,
    Unknown,
    NotCalibrated,
}

/// <summary>One choice of the calibration that a person can press (or, when not enabled, the reason it cannot be).</summary>
public sealed record WpdV3CalibrationChoice
{
    public required WpdV3RecalibrationAction Action { get; init; }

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
public sealed record WpdV3SeamColumns
{
    public required int NewPx { get; init; }

    /// <summary>The column of the calibration before; null when there is none.</summary>
    public required int? PreviousPx { get; init; }
}

public sealed record WpdV3OutcomeImage
{
    public required WpdV3OutcomePart Part { get; init; }

    /// <summary>64 hex digits. Opened only after the file's digest and size were checked. Never written to a log.</summary>
    public required string Sha256 { get; init; }

    public required int Bytes { get; init; }
}

/// <summary>What the computation of a calibration came to, while a person looks at it and decides.</summary>
public sealed record WpdV3CalibrationOutcome
{
    /// <summary>1 to 2,147,483,647. A token without meaning; it is what a decision names.</summary>
    public required int OutcomeId { get; init; }

    public required WpdV3OutcomeVerdict Verdict { get; init; }

    /// <summary>Not None exactly when <see cref="Verdict"/> is UsableUnverified.</summary>
    public required WpdV3UnverifiedKind UnverifiedKind { get; init; }

    /// <summary><c>run-&lt;digits&gt;-&lt;digits&gt;</c>. Never written to a log or shown in a technical information window.</summary>
    public required string RunId { get; init; }

    /// <summary>0 to 2 images, no part twice.</summary>
    public required IReadOnlyList<WpdV3OutcomeImage> Images { get; init; }

    /// <summary>Not null exactly when <see cref="Images"/> holds the sample.</summary>
    public required WpdV3SeamColumns? SeamColumns { get; init; }
}

/// <summary>The calibration that is in force, as the Agent says it. The screen shows <see cref="Chip"/> and its rows.</summary>
public sealed record WpdV3InForce
{
    /// <summary>The revision number of the condition in force (1 to 999,999); null when no revision is in force.</summary>
    public required int? Sequence { get; init; }

    public required WpdV3InForceMark Mark { get; init; }

    /// <summary>Empty unless the mark is Unchecked, LineNotMet or Unknown. The title-bar mark, shown as it is.</summary>
    public required string Chip { get; init; }

    /// <summary>One row exactly when <see cref="Chip"/> is not empty, otherwise none.</summary>
    public required IReadOnlyList<WpdV3Row> Rows { get; init; }
}

/// <summary>A recommendation to calibrate. Only the idle phase can carry one.</summary>
public sealed record WpdV3CalibrationSuggest
{
    /// <summary>1 to 16 rows.</summary>
    public required IReadOnlyList<WpdV3Row> Rows { get; init; }
}

/// <summary>The answer to the operation <c>calibration</c>: the state of the one-button recalibration flow, as the Agent reported it.</summary>
public sealed record WpdV3Calibration
{
    public required WpdV3CalibrationPhase Phase { get; init; }

    /// <summary>1 to 2,147,483,647. A token without meaning; it is what a press of the flow names.</summary>
    public required int FlowSerial { get; init; }

    /// <summary>The explanation of the setup and calibration page. 1 to 16 rows, in every phase.</summary>
    public required IReadOnlyList<WpdV3Row> EntryRows { get; init; }

    /// <summary>The rows of the action zone. 0 to 16 rows in idle, 1 to 16 in every other phase.</summary>
    public required IReadOnlyList<WpdV3Row> Rows { get; init; }

    /// <summary>True when the screen shows a progress band without a ratio.</summary>
    public required bool Busy { get; init; }

    /// <summary>0 to 4 choices, in the order of the phase's table.</summary>
    public required IReadOnlyList<WpdV3CalibrationChoice> Choices { get; init; }

    /// <summary>Not null exactly in Result and Committing.</summary>
    public required WpdV3CalibrationOutcome? Outcome { get; init; }

    public required WpdV3InForce InForce { get; init; }

    /// <summary>Not null only in Idle.</summary>
    public required WpdV3CalibrationSuggest? Suggest { get; init; }
}

/// <summary>
/// A press of the recalibration: the action of a choice and, for that action only, the serials of the answer that was on the screen.
/// There is nothing a value could be written into. Made by <see cref="WpdRecalibrationPresses"/>; the codec refuses one whose fields
/// are not exactly those of its action: Open carries none, ShootMat, ShootDrawing, Abort and Leave carry the serial of the flow, and
/// Use, UseUnchecked, Retake and Quit carry the serial of the flow and the id of the outcome.
/// </summary>
public sealed record WpdV3RecalibrationPress
{
    public required WpdV3RecalibrationAction Action { get; init; }

    /// <summary>Every action but Open: the <c>flowSerial</c> of the answer that was on the screen.</summary>
    public int? SeenFlowSerial { get; init; }

    /// <summary>Use, UseUnchecked, Retake and Quit: the <c>outcomeId</c> of the outcome that was on the screen.</summary>
    public int? SeenOutcomeId { get; init; }
}

/// <summary>The presses of the recalibration, one call per action, each with exactly the fields of its action.</summary>
public static class WpdRecalibrationPresses
{
    public static WpdV3RecalibrationPress Open() => new() { Action = WpdV3RecalibrationAction.Open };

    public static WpdV3RecalibrationPress ShootMat(int seenFlowSerial) =>
        new() { Action = WpdV3RecalibrationAction.ShootMat, SeenFlowSerial = seenFlowSerial };

    public static WpdV3RecalibrationPress ShootDrawing(int seenFlowSerial) =>
        new() { Action = WpdV3RecalibrationAction.ShootDrawing, SeenFlowSerial = seenFlowSerial };

    public static WpdV3RecalibrationPress Abort(int seenFlowSerial) =>
        new() { Action = WpdV3RecalibrationAction.Abort, SeenFlowSerial = seenFlowSerial };

    public static WpdV3RecalibrationPress Leave(int seenFlowSerial) =>
        new() { Action = WpdV3RecalibrationAction.Leave, SeenFlowSerial = seenFlowSerial };

    public static WpdV3RecalibrationPress Use(int seenFlowSerial, int seenOutcomeId) =>
        Decide(WpdV3RecalibrationAction.Use, seenFlowSerial, seenOutcomeId);

    public static WpdV3RecalibrationPress UseUnchecked(int seenFlowSerial, int seenOutcomeId) =>
        Decide(WpdV3RecalibrationAction.UseUnchecked, seenFlowSerial, seenOutcomeId);

    public static WpdV3RecalibrationPress Retake(int seenFlowSerial, int seenOutcomeId) =>
        Decide(WpdV3RecalibrationAction.Retake, seenFlowSerial, seenOutcomeId);

    public static WpdV3RecalibrationPress Quit(int seenFlowSerial, int seenOutcomeId) =>
        Decide(WpdV3RecalibrationAction.Quit, seenFlowSerial, seenOutcomeId);

    /// <summary>
    /// The press of one choice of an answer: the action of the choice, with the serial of the flow and, for a decision, the id of the
    /// outcome of that same answer. A decision of an answer that has no outcome has no id to name and is refused here.
    /// </summary>
    public static WpdV3RecalibrationPress Of(WpdV3RecalibrationAction action, WpdV3Calibration calibration)
    {
        ArgumentNullException.ThrowIfNull(calibration);
        return action switch
        {
            WpdV3RecalibrationAction.Open => Open(),
            WpdV3RecalibrationAction.ShootMat => ShootMat(calibration.FlowSerial),
            WpdV3RecalibrationAction.ShootDrawing => ShootDrawing(calibration.FlowSerial),
            WpdV3RecalibrationAction.Abort => Abort(calibration.FlowSerial),
            WpdV3RecalibrationAction.Leave => Leave(calibration.FlowSerial),
            WpdV3RecalibrationAction.Use or WpdV3RecalibrationAction.UseUnchecked or WpdV3RecalibrationAction.Retake or
                WpdV3RecalibrationAction.Quit => Decide(
                    action,
                    calibration.FlowSerial,
                    calibration.Outcome?.OutcomeId ?? throw new InvalidOperationException("The answer has no outcome to decide on.")),
            _ => throw new ArgumentOutOfRangeException(nameof(action)),
        };
    }

    private static WpdV3RecalibrationPress Decide(WpdV3RecalibrationAction action, int seenFlowSerial, int seenOutcomeId) =>
        new() { Action = action, SeenFlowSerial = seenFlowSerial, SeenOutcomeId = seenOutcomeId };
}
