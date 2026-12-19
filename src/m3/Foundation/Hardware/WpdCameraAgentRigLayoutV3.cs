namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the optional read `rigLayout` of a0.camera-agent.wpd-dual.v3 (#463) and of its presses SwapSides, TurnCamera and TurnBoth:
// which body is on the left and which on the right of the two cameras on the screen, how each is turned, whether that placement was
// calibrated, and whether the placement may be changed now. They carry what the Agent said and nothing else: no path, no sentence of their
// own and no judgement of the picture. The checks that the answer decides alone are made by WpdCameraAgentProtocolV3Codec when the answer
// is read (the file WpdCameraAgentProtocolV3RigLayout.cs), with the same rules as the Agent's own codec (wpd_camera_agent_v3_rig_layout.hpp).

/// <summary>One side of the placement: the body that is shown there, the quarter turns it is shown with (0 to 3) and its heading.</summary>
public sealed record WpdV3RigLayoutSide
{
    /// <summary>The camera alias of the body (one of the cameras of <c>hello</c>).</summary>
    public required string Camera { get; init; }

    /// <summary>The number of clockwise quarter turns, 0 to 3.</summary>
    public required int QuarterTurns { get; init; }

    /// <summary>The words of the side and the alias, for example "left: CAM-B" in Japanese. The app shows it as it is.</summary>
    public required string Heading { get; init; }
}

/// <summary>Whether a change of the placement may be made now. <see cref="Reason"/> is empty exactly when it may.</summary>
public sealed record WpdV3RigLayoutChange
{
    public required bool Allowed { get; init; }

    /// <summary>The Agent's sentence that says why not; the app shows it as it is. Empty when <see cref="Allowed"/>.</summary>
    public required string Reason { get; init; }
}

/// <summary>
/// The answer to <c>rigLayout</c> (#463). The app orders the camera columns by <see cref="Left"/> and <see cref="Right"/>, shows the
/// headings, <see cref="Line"/> and <see cref="RecordNote"/> as they are, and sends the press with <see cref="RigLayoutSerial"/>.
/// </summary>
public sealed record WpdV3RigLayout
{
    /// <summary>1 or more. A press names the serial of the answer the person saw; the Agent refuses a press with an older one.</summary>
    public required int RigLayoutSerial { get; init; }

    public required WpdV3RigLayoutSide Left { get; init; }

    public required WpdV3RigLayoutSide Right { get; init; }

    /// <summary>Whether the placement is the one of the calibration in force.</summary>
    public required bool Calibrated { get; init; }

    /// <summary>The sentence under the pictures when the placement was not calibrated; empty exactly when <see cref="Calibrated"/>.</summary>
    public required string Line { get; init; }

    /// <summary>The sentence about an unreadable record of an earlier placement; empty when there is none.</summary>
    public required string RecordNote { get; init; }

    /// <summary>Whether the sides may be swapped now.</summary>
    public required WpdV3RigLayoutChange SwapSides { get; init; }

    /// <summary>Whether a body may be turned now; null when the Agent offers no turn (an Agent from before stage 2 of #463).</summary>
    public WpdV3RigLayoutChange? Turn { get; init; }
}

/// <summary>The direction of a quarter turn as seen on the screen.</summary>
public enum WpdV3TurnDirection
{
    Clockwise,
    Counterclockwise,
}

/// <summary>The SwapSides press: the <c>rigLayoutSerial</c> of the answer that was on the screen.</summary>
public sealed record WpdV3SwapSidesPress
{
    public required int SeenRigLayoutSerial { get; init; }
}

/// <summary>The TurnCamera press: the serial that was on the screen, the body (a camera alias of <c>hello</c>) and the direction.</summary>
public sealed record WpdV3TurnCameraPress
{
    public required int SeenRigLayoutSerial { get; init; }

    public required string CameraAlias { get; init; }

    public required WpdV3TurnDirection Direction { get; init; }
}

/// <summary>The TurnBoth press: the serial that was on the screen and the direction.</summary>
public sealed record WpdV3TurnBothPress
{
    public required int SeenRigLayoutSerial { get; init; }

    public required WpdV3TurnDirection Direction { get; init; }
}

/// <summary>
/// The placement of the two bodies (#463, optional). A refusal of <see cref="ReadRigLayoutAsync"/> with UnsupportedOperation means the
/// Agent has no such part, and the screen keeps the order of <c>hello</c>; a refusal of a press with UnknownPress means the Agent does not
/// offer that press (an Agent from before stage 2 offers no turn). Reading changes nothing in the Agent. The presses send nothing to a camera and
/// are sent only for a person's press; one call sends one request and nothing is sent again. A read whose answer comes in a sound envelope
/// but breaks the agreement in its content is returned as a refusal with RigLayoutNotUsed: that read is set aside and the Agent stays trusted,
/// because the placement is only shown (#464 M-11). The answer of a press that breaks the agreement is still a violation.
/// </summary>
public interface IWpdRigLayoutClient
{
    Task<WpdV3Reply<WpdV3RigLayout>> ReadRigLayoutAsync(CancellationToken cancellationToken = default);

    Task<WpdV3Reply<WpdV3PressResult>> SwapSidesAsync(WpdV3SwapSidesPress press, CancellationToken cancellationToken = default);

    /// <summary>Taken from stage 2 of #463; an older Agent without the turns refuses with UnknownPress, which is returned as a refusal ("not supported").</summary>
    Task<WpdV3Reply<WpdV3PressResult>> TurnCameraAsync(WpdV3TurnCameraPress press, CancellationToken cancellationToken = default);

    Task<WpdV3Reply<WpdV3PressResult>> TurnBothAsync(WpdV3TurnBothPress press, CancellationToken cancellationToken = default);
}
