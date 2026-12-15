namespace A0CameraStitcher.M3.Foundation.Hardware;

// The types of the AF frame move of both cameras from the joined picture of a0.camera-agent.wpd-dual.v3 (#442): what a view model holds
// of the joined picture (the picture each click belongs to, whether the first click and the second click of a double click may be sent
// and why not, the sentences, the place that was asked for and the frame each camera reported) and the press that moves the frames.
// They carry what the Agent said, in the order and with the sentences of the Agent, and nothing else: no computation of a place of a
// camera, no conversion between the picture on the screen and the picture of the Agent, and no sentence of their own. The checks that
// the answer decides alone are made by WpdCameraAgentProtocolV3Codec when the answer is read (the file
// WpdCameraAgentProtocolV3AfAreaJoined.cs). The rectangle is <see cref="WpdV3AfRect"/> of the per-camera AF area, here in pixels of the
// joined picture.

/// <summary>Whether a press may be sent, and the reason when it may not.</summary>
public sealed record WpdV3AfClick
{
    public required bool Allowed { get; init; }

    /// <summary>Not empty exactly when <see cref="Allowed"/> is false: the reason the screen shows.</summary>
    public required string Reason { get; init; }
}

/// <summary>One camera of the answer to <c>afAreaJoined</c>.</summary>
public sealed record WpdV3AfAreaJoinedCamera
{
    public required string Alias { get; init; }

    /// <summary>
    /// The frame the camera reported, in pixels of the joined picture and inside it. Null when there is none. The screen draws it in green
    /// when <see cref="FocusMark"/> is true, in red when it is false and in grey when it is null.
    /// </summary>
    public required WpdV3AfRect? Reported { get; init; }

    /// <summary>
    /// The mark of the camera's own focus report (the focus mark of the Live View header, not a measure of optical focus): true when the
    /// frame is marked as in focus, false when it is not, null when the header cannot be used. Always null when <see cref="Reported"/> is null.
    /// </summary>
    public required bool? FocusMark { get; init; }

    /// <summary>The sentence of this camera while the frame moves. May be empty.</summary>
    public required string Line { get; init; }

    /// <summary>The reason this camera has no frame on the picture. May be empty.</summary>
    public required string Reason { get; init; }
}

/// <summary>The answer to the operation <c>afAreaJoined</c>: one entry for each camera of <c>hello</c>, in its order.</summary>
public sealed record WpdV3AfAreaJoined
{
    /// <summary>The number of the joined picture the rest belongs to: 1 to 2,147,483,647, or 0 when the Agent has no picture yet.</summary>
    public required int FrameNumber { get; init; }

    /// <summary>The placement serial the picture was drawn against (0 to 9,007,199,254,740,991), or 0 without a picture.</summary>
    public required long PlacementSerial { get; init; }

    /// <summary>The size of the picture (1 to 1024), or 0 without a picture.</summary>
    public required int FrameWidth { get; init; }

    /// <summary>The size of the picture (1 to 1024), or 0 without a picture.</summary>
    public required int FrameHeight { get; init; }

    /// <summary>Whether the first click (<c>MoveAfAreaJoined</c>) may be sent. Never allowed without a picture.</summary>
    public required WpdV3AfClick Click { get; init; }

    /// <summary>Whether the second click of a double click may be sent. The Agent never allows it (the AF after the move was withdrawn in #444); the field stays so that the answer keeps its shape.</summary>
    public required WpdV3AfClick Focus { get; init; }

    /// <summary>The sentence of the focus line while the frames move. May be empty.</summary>
    public required string Line { get; init; }

    /// <summary>The place that was asked for (the screen draws it as a white dotted line), in pixels of the joined picture and inside it. Null when there is none.</summary>
    public required WpdV3AfRect? Requested { get; init; }

    public required IReadOnlyList<WpdV3AfAreaJoinedCamera> Cameras { get; init; }
}

/// <summary>
/// A press that moves the AF frames of both cameras: the number, the placement serial and the size of the joined picture that was on the
/// screen, and the clicked pixel of that picture (0 to width - 1, 0 to height - 1). It names no camera and carries no place: the Agent
/// computes the place of each camera from these. The codec refuses one whose numbers are out of range.
/// </summary>
public sealed record WpdV3AfAreaJoinedPress
{
    /// <summary>The <c>frameNumber</c> of the answer that was on the screen (1 to 2,147,483,647).</summary>
    public required int SeenFrame { get; init; }

    /// <summary>The placement serial of the picture that was on the screen (0 to 9,007,199,254,740,991).</summary>
    public required long SeenSerial { get; init; }

    public required int FrameWidth { get; init; }

    public required int FrameHeight { get; init; }

    public required int X { get; init; }

    public required int Y { get; init; }
}
