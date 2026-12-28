namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the hand adjustment of the result screen of a0.camera-agent.wpd-dual.v3 (#445): what a view model holds of the answer to
// `resultAdjust` (the result the answer belongs to, whether the adjustment is offered for it, what the Agent is doing, the number a press
// must send back, the amount entered so far as a sentence, the sentences and the buttons that may be pressed) and the press that
// changes it. They carry what the Agent said, in the order and with the sentences of the Agent, and nothing else: no amount, no
// conversion of a step into pixels and no sentence of their own. The checks that the answer decides alone are made by
// WpdCameraAgentProtocolV3Codec when the answer is read (the file WpdCameraAgentProtocolV3ResultAdjust.cs).

/// <summary>Keep (#471): the position that the amount entered gives becomes the calibration.</summary>
public enum WpdV3ResultAdjustAction { Step, Reset, Remake, Keep }

public enum WpdV3ResultAdjustStatus { Idle, Remaking, Failed }

public sealed record WpdV3ResultAdjustAllowed
{
    public required bool Step { get; init; }
    public required bool Reset { get; init; }
    public required bool Remake { get; init; }
    public required bool Keep { get; init; }
}

/// <summary>The answer to <c>resultAdjust</c> (#445). The app shows it as it is: it computes no amount and makes no sentence.</summary>
public sealed record WpdV3ResultAdjust
{
    /// <summary>The run of the result on the screen; null when the state has no ended result.</summary>
    public required string? RunId { get; init; }

    /// <summary>The version on the screen (1 is the capture's own composite); null exactly when <see cref="RunId"/> is null.</summary>
    public required int? Revision { get; init; }

    public required bool Available { get; init; }
    public required WpdV3ResultAdjustStatus Status { get; init; }
    public required int AdjustSerial { get; init; }
    public required string Entered { get; init; }
    public required IReadOnlyList<string> Rows { get; init; }
    public required WpdV3ResultAdjustAllowed Allowed { get; init; }
}

/// <summary>The AdjustResult press. Direction and Size are given for Step only.</summary>
public sealed record WpdV3AdjustResultPress
{
    public required WpdV3ResultAdjustAction Action { get; init; }
    public required string RunId { get; init; }
    public required int SeenAdjustSerial { get; init; }
    public WpdV3StepDirection? Direction { get; init; }
    public WpdV3StepSize? Size { get; init; }
}
